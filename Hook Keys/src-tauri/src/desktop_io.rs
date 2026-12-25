// Armazenamento do desktop: catálogo de timbres, músicas da Playlist, gravações
// do Rec e exportação de backup. É o equivalente em Rust do que o plugin Java
// faz no Android; os nomes dos comandos e os formatos de resposta seguem o plugin.

use super::{soundfont_directory, AppState};
use base64::{engine::general_purpose::STANDARD as BASE64, Engine as _};
use serde::Serialize;
use sha2::{Digest, Sha256};
use std::{
    collections::HashMap,
    ffi::{c_char, c_void, CString},
    fs::{self, File},
    io::{Read, Seek, SeekFrom, Write},
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc, Mutex,
    },
    time::{Duration, Instant},
};
use tauri::{AppHandle, Emitter, Manager, State};

unsafe extern "C" {
    fn hk_runtime_load_soundfont(handle: *mut c_void, module_index: usize, path: *const c_char) -> i32;
    fn hk_runtime_set_preset_bank_sounds(
        handle: *mut c_void, paths: *const *const c_char, count: usize, uses_organ: i32);
    fn hk_runtime_load_track(handle: *mut c_void, id: i32, path: *const c_char) -> f64;
    fn hk_runtime_control_track(
        handle: *mut c_void, id: i32, action: *const c_char, seconds: f64, flag: i32, rate: f32, sync: i32) -> i32;
    fn hk_runtime_track_status(handle: *mut c_void, output: *mut f64);
    fn hk_runtime_set_track_output(handle: *mut c_void, start: i32, count: i32, db: f32, enabled: i32);
    fn hk_runtime_start_recording(handle: *mut c_void, path: *const c_char, sources: u32) -> i32;
    fn hk_runtime_stop_recording(handle: *mut c_void) -> f64;
    fn hk_runtime_is_recording(handle: *mut c_void) -> i32;
    fn hk_encode_mp3(wav_path: *const c_char, mp3_path: *const c_char) -> i32;
}

const CATALOG_HOST: &str = "pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev";
const MAX_SOUND_BYTES: u64 = 1024 * 1024 * 1024;

struct PendingTrack {
    file: File,
    partial: PathBuf,
    destination: PathBuf,
    expected: u64,
    written: u64,
}

pub struct DesktopIo {
    downloads: Mutex<HashMap<String, Arc<AtomicBool>>>,
    tracks: Mutex<HashMap<String, PendingTrack>>,
    recording: Mutex<Option<String>>,
    backups: Mutex<HashMap<String, File>>,
    video: Mutex<Option<(PathBuf, File)>>,
}

impl Default for DesktopIo {
    fn default() -> Self {
        Self {
            downloads: Mutex::new(HashMap::new()),
            tracks: Mutex::new(HashMap::new()),
            recording: Mutex::new(None),
            backups: Mutex::new(HashMap::new()),
            video: Mutex::new(None),
        }
    }
}

fn c_path(path: &Path) -> Result<CString, String> {
    CString::new(path.to_string_lossy().as_bytes()).map_err(|_| "Caminho de arquivo inválido.".to_string())
}

fn lock_failed<T>(_: T) -> String {
    "Armazenamento indisponível.".to_string()
}

// ---- Catálogo de timbres ------------------------------------------------------

fn valid_key(key: &str) -> bool {
    key.len() == 64 && key.bytes().all(|byte| matches!(byte, b'0'..=b'9' | b'a'..=b'f'))
}

fn catalog_file(app: &AppHandle, key: &str) -> Result<PathBuf, String> {
    if !valid_key(key) {
        return Err("sound_asset_key_invalid".into());
    }
    Ok(soundfont_directory(app)?.join(format!("asset-{key}.sf2")))
}

// Só o bucket público do catálogo, por HTTPS, sem credenciais embutidas.
fn catalog_url_allowed(url: &str) -> bool {
    let Some(rest) = url.strip_prefix("https://") else {
        return false;
    };
    let authority = rest.split(['/', '?', '#']).next().unwrap_or("");
    if authority.contains('@') {
        return false;
    }
    match authority.split_once(':') {
        Some((host, port)) => host == CATALOG_HOST && port == "443",
        None => authority == CATALOG_HOST,
    }
}

fn storage_error(error: &std::io::Error) -> String {
    if error.kind() == std::io::ErrorKind::StorageFull {
        "sound_storage_full".into()
    } else {
        "sound_download_io_failed".into()
    }
}

fn download_sound(
    partial: &Path,
    cancel: &AtomicBool,
    url: &str,
    destination: &Path,
    mut progress: impl FnMut(u64, u64),
) -> Result<(u64, String), String> {
    let check = || if cancel.load(Ordering::SeqCst) { Err("sound_download_cancelled".to_string()) } else { Ok(()) };
    check()?;
    let agent = ureq::AgentBuilder::new()
        .redirects(0)
        .timeout_connect(Duration::from_secs(15))
        .timeout_read(Duration::from_secs(15))
        .build();
    let response = agent.get(url).set("Accept-Encoding", "identity").call().map_err(|error| match error {
        ureq::Error::Status(code, _) => format!("sound_download_failed:{code}"),
        _ => "sound_download_io_failed".to_string(),
    })?;
    check()?;
    let total: u64 = response.header("Content-Length").and_then(|value| value.parse().ok()).unwrap_or(0);
    if total > MAX_SOUND_BYTES {
        return Err("sound_too_large".into());
    }
    let mut reader = response.into_reader();
    let mut output = File::create(partial).map_err(|error| storage_error(&error))?;
    let mut header = [0u8; 12];
    reader.read_exact(&mut header).map_err(|_| "sound_download_incomplete".to_string())?;
    if &header[0..4] != b"RIFF" || &header[8..12] != b"sfbk" {
        return Err("sound_integrity_failed".into());
    }
    let riff_size = u32::from_le_bytes([header[4], header[5], header[6], header[7]]) as u64 + 8;
    if riff_size > MAX_SOUND_BYTES {
        return Err("sound_too_large".into());
    }
    if total > 0 && riff_size > total {
        return Err("sound_download_incomplete".into());
    }
    let mut digest = Sha256::new();
    digest.update(header);
    output.write_all(&header).map_err(|error| storage_error(&error))?;
    let mut received = header.len() as u64;
    let mut last_progress = Instant::now() - Duration::from_secs(1);
    let mut buffer = vec![0u8; 128 * 1024];
    loop {
        check()?;
        let count = match reader.read(&mut buffer) {
            Ok(0) => break,
            Ok(count) => count,
            Err(error) if error.kind() == std::io::ErrorKind::Interrupted => continue,
            Err(_) => return Err("sound_download_io_failed".into()),
        };
        received += count as u64;
        if received > MAX_SOUND_BYTES {
            return Err("sound_too_large".into());
        }
        if total > 0 && received > total {
            return Err("sound_download_incomplete".into());
        }
        output.write_all(&buffer[..count]).map_err(|error| storage_error(&error))?;
        digest.update(&buffer[..count]);
        if last_progress.elapsed() >= Duration::from_millis(150) {
            last_progress = Instant::now();
            progress(received, total);
        }
    }
    if (total > 0 && received != total) || received < riff_size {
        return Err("sound_download_incomplete".into());
    }
    output.sync_all().map_err(|error| storage_error(&error))?;
    drop(output);
    check()?;
    let sha256: String = digest.finalize().iter().map(|byte| format!("{byte:02x}")).collect();
    fs::rename(partial, destination).map_err(|error| storage_error(&error))?;
    Ok((received, sha256))
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct CatalogDownload {
    byte_size: u64,
    sha256: String,
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
struct CatalogProgress {
    transfer_id: String,
    received: u64,
    total: u64,
}

fn valid_transfer_id(id: &str) -> bool {
    id.len() == 36 && id.bytes().all(|byte| byte.is_ascii_hexdigit() || byte == b'-')
}

#[tauri::command]
pub async fn download_catalog_sound(
    transfer_id: String,
    key: String,
    url: String,
    app: AppHandle,
    io: State<'_, DesktopIo>,
) -> Result<CatalogDownload, String> {
    if !valid_transfer_id(&transfer_id) {
        return Err("sound_transfer_id_invalid".into());
    }
    let destination = catalog_file(&app, &key)?;
    if !catalog_url_allowed(&url) {
        return Err("sound_catalog_url_invalid".into());
    }
    let cancel = Arc::new(AtomicBool::new(false));
    {
        let mut downloads = io.downloads.lock().map_err(lock_failed)?;
        if downloads.contains_key(&transfer_id) {
            return Err("sound_download_in_progress".into());
        }
        downloads.insert(transfer_id.clone(), cancel.clone());
    }
    let partial = soundfont_directory(&app)?.join(format!("catalog-{transfer_id}.part"));
    let event_app = app.clone();
    let event_id = transfer_id.clone();
    let worker_partial = partial.clone();
    let result = tauri::async_runtime::spawn_blocking(move || {
        let outcome = download_sound(&worker_partial, &cancel, &url, &destination, |received, total| {
            let _ = event_app.emit(
                "catalogDownloadProgress",
                CatalogProgress { transfer_id: event_id.clone(), received, total },
            );
        });
        let _ = fs::remove_file(&worker_partial);
        match outcome {
            Err(code) if cancel.load(Ordering::SeqCst) && code != "sound_download_cancelled" => {
                Err("sound_download_cancelled".to_string())
            }
            other => other,
        }
    })
    .await
    .map_err(|error| error.to_string());
    if let Ok(mut downloads) = io.downloads.lock() {
        downloads.remove(&transfer_id);
    }
    let (byte_size, sha256) = result??;
    Ok(CatalogDownload { byte_size, sha256 })
}

/// Loop da playlist Loops (pasta 23-Loops do R2). O R2 não manda CORS, então o download passa por aqui
/// e os bytes do WAV voltam direto para a interface, que guarda o loop com as outras músicas.
#[tauri::command]
pub async fn fetch_catalog_loop(url: String) -> Result<tauri::ipc::Response, String> {
    const MAX_LOOP_BYTES: u64 = 64 * 1024 * 1024;
    if !catalog_url_allowed(&url) || !url.contains("/23-Loops/") {
        return Err("loop_url_invalid".into());
    }
    let bytes = tauri::async_runtime::spawn_blocking(move || -> Result<Vec<u8>, String> {
        let agent = ureq::AgentBuilder::new()
            .redirects(0)
            .timeout_connect(Duration::from_secs(15))
            .timeout_read(Duration::from_secs(30))
            .build();
        let response = agent.get(&url).set("Accept-Encoding", "identity").call().map_err(|error| match error {
            ureq::Error::Status(code, _) => format!("loop_download_failed:{code}"),
            _ => "loop_download_io_failed".to_string(),
        })?;
        let mut data = Vec::new();
        response.into_reader().take(MAX_LOOP_BYTES + 1).read_to_end(&mut data)
            .map_err(|_| "loop_download_io_failed".to_string())?;
        if data.len() as u64 > MAX_LOOP_BYTES {
            return Err("loop_too_large".into());
        }
        if data.len() < 12 || &data[0..4] != b"RIFF" || &data[8..12] != b"WAVE" {
            return Err("loop_not_wave".into());
        }
        Ok(data)
    })
    .await
    .map_err(|error| error.to_string())??;
    Ok(tauri::ipc::Response::new(bytes))
}

#[tauri::command]
pub fn cancel_catalog_download(transfer_id: String, io: State<'_, DesktopIo>) -> Result<(), String> {
    if let Some(flag) = io.downloads.lock().map_err(lock_failed)?.get(&transfer_id) {
        flag.store(true, Ordering::SeqCst);
    }
    Ok(())
}

#[derive(Serialize)]
pub struct KeyList {
    keys: Vec<String>,
}

#[tauri::command]
pub fn existing_catalog_sounds(keys: Vec<String>, app: AppHandle) -> Result<KeyList, String> {
    let mut existing = Vec::new();
    for key in keys {
        if catalog_file(&app, &key)?.is_file() {
            existing.push(key);
        }
    }
    Ok(KeyList { keys: existing })
}

#[tauri::command]
pub fn remove_catalog_sound(key: String, app: AppHandle) -> Result<(), String> {
    let file = catalog_file(&app, &key)?;
    if file.is_file() {
        fs::remove_file(&file).map_err(|_| "sound_storage_unavailable".to_string())?;
    }
    Ok(())
}

#[tauri::command]
pub async fn load_catalog_sound(
    module_index: usize,
    key: String,
    app: AppHandle,
    state: State<'_, AppState>,
) -> Result<(), String> {
    if module_index >= 10 {
        return Err("invalid_module".into());
    }
    let file = catalog_file(&app, &key)?;
    let engine = state.engine.current()?;
    tauri::async_runtime::spawn_blocking(move || {
        if !file.is_file() {
            return Err("sound_storage_unavailable".to_string());
        }
        let path = c_path(&file)?;
        if unsafe { hk_runtime_load_soundfont(engine.pointer(), module_index, path.as_ptr()) } != 0 {
            Ok(())
        } else {
            Err("sound_storage_unavailable".to_string())
        }
    })
    .await
    .map_err(|error| error.to_string())?
}

#[derive(Serialize)]
pub struct MissingKeys {
    missing: Vec<String>,
}

#[tauri::command]
pub fn set_preset_bank_assets(
    keys: Vec<String>,
    uses_organ: bool,
    app: AppHandle,
    state: State<'_, AppState>,
) -> Result<MissingKeys, String> {
    let directory = soundfont_directory(&app)?;
    let mut paths: Vec<CString> = Vec::new();
    let mut missing = Vec::new();
    for key in keys {
        if !valid_key(&key) {
            return Err("Identificador de timbre inválido.".into());
        }
        let file = directory.join(format!("asset-{key}.sf2"));
        if file.is_file() {
            paths.push(c_path(&file)?);
        } else {
            missing.push(key);
        }
    }
    let pointers: Vec<*const c_char> = paths.iter().map(|path| path.as_ptr()).collect();
    let engine = state.engine.current()?;
    unsafe {
        hk_runtime_set_preset_bank_sounds(engine.pointer(), pointers.as_ptr(), pointers.len(), uses_organ as i32)
    };
    Ok(MissingKeys { missing })
}

// ---- Músicas da Playlist ------------------------------------------------------

fn playlist_directory(app: &AppHandle) -> Result<PathBuf, String> {
    Ok(app.path().app_cache_dir().map_err(|error| error.to_string())?.join("bronze-playlist"))
}

fn recordings_directory(app: &AppHandle) -> Result<PathBuf, String> {
    Ok(app.path().app_data_dir().map_err(|error| error.to_string())?.join("bronze-recordings"))
}

fn track_file(app: &AppHandle, key: &str, extension: &str) -> Result<PathBuf, String> {
    if key.is_empty()
        || key.len() > 1024
        || extension.is_empty()
        || extension.len() > 10
        || !extension.bytes().all(|byte| byte.is_ascii_alphanumeric())
    {
        return Err("Arquivo de música inválido.".into());
    }
    let digest: String = Sha256::digest(key.as_bytes()).iter().take(16).map(|byte| format!("{byte:02x}")).collect();
    Ok(playlist_directory(app)?.join(format!("{digest}.{}", extension.to_ascii_lowercase())))
}

fn recording_id_valid(id: &str) -> bool {
    id.len() == 40
        && id.starts_with("rec-")
        && id[4..].bytes().all(|byte| matches!(byte, b'0'..=b'9' | b'a'..=b'f' | b'-'))
}

fn recording_file(app: &AppHandle, id: &str) -> Result<PathBuf, String> {
    if !recording_id_valid(id) {
        return Err("Gravação inválida.".into());
    }
    Ok(recordings_directory(app)?.join(format!("{id}.wav")))
}

fn discard_upload(tracks: &mut HashMap<String, PendingTrack>, key: &str) {
    if let Some(upload) = tracks.remove(key) {
        drop(upload.file);
        let _ = fs::remove_file(upload.partial);
    }
}

#[derive(Serialize)]
pub struct Cached {
    cached: bool,
}

#[tauri::command]
pub fn begin_track_upload(
    key: String,
    extension: String,
    size: i64,
    app: AppHandle,
    io: State<'_, DesktopIo>,
) -> Result<Cached, String> {
    if size <= 0 {
        return Err("Arquivo de música vazio.".into());
    }
    let destination = track_file(&app, &key, &extension)?;
    let mut tracks = io.tracks.lock().map_err(lock_failed)?;
    discard_upload(&mut tracks, &key);
    if fs::metadata(&destination).is_ok_and(|meta| meta.is_file() && meta.len() == size as u64) {
        return Ok(Cached { cached: true });
    }
    fs::create_dir_all(destination.parent().unwrap_or(Path::new("."))).map_err(|_| "Falha ao abrir o cache da playlist.".to_string())?;
    let partial = destination.with_extension(format!(
        "{}.part", destination.extension().and_then(|value| value.to_str()).unwrap_or("")));
    let file = File::create(&partial).map_err(|error| error.to_string())?;
    tracks.insert(key, PendingTrack { file, partial, destination, expected: size as u64, written: 0 });
    Ok(Cached { cached: false })
}

#[tauri::command]
pub fn append_track_chunk(key: String, base64: String, io: State<'_, DesktopIo>) -> Result<(), String> {
    let bytes = BASE64.decode(base64).map_err(|error| error.to_string())?;
    let mut tracks = io.tracks.lock().map_err(lock_failed)?;
    let Some(upload) = tracks.get_mut(&key) else {
        return Err("Transferência da música não iniciada.".into());
    };
    if bytes.len() as u64 > upload.expected - upload.written {
        discard_upload(&mut tracks, &key);
        return Err("Tamanho da música inválido.".into());
    }
    if let Err(error) = upload.file.write_all(&bytes) {
        discard_upload(&mut tracks, &key);
        return Err(error.to_string());
    }
    upload.written += bytes.len() as u64;
    Ok(())
}

#[tauri::command]
pub fn finish_track_upload(key: String, io: State<'_, DesktopIo>) -> Result<(), String> {
    let mut tracks = io.tracks.lock().map_err(lock_failed)?;
    let Some(upload) = tracks.remove(&key) else {
        return Err("Transferência da música não iniciada.".into());
    };
    drop(upload.file);
    if upload.written != upload.expected {
        let _ = fs::remove_file(&upload.partial);
        return Err("A música chegou incompleta.".into());
    }
    fs::rename(&upload.partial, &upload.destination).map_err(|error| {
        let _ = fs::remove_file(&upload.partial);
        error.to_string()
    })
}

#[tauri::command]
pub fn delete_track_file(key: String, extension: String, app: AppHandle, io: State<'_, DesktopIo>) -> Result<(), String> {
    let destination = track_file(&app, &key, &extension)?;
    discard_upload(&mut *io.tracks.lock().map_err(lock_failed)?, &key);
    match fs::remove_file(destination) {
        Err(error) if error.kind() != std::io::ErrorKind::NotFound => Err(error.to_string()),
        _ => Ok(()),
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct LoadedTrack {
    duration_seconds: f64,
}

#[tauri::command]
pub async fn load_track(
    source_id: i32,
    key: String,
    extension: String,
    app: AppHandle,
    state: State<'_, AppState>,
) -> Result<LoadedTrack, String> {
    let file = if key.starts_with("rec-") { recording_file(&app, &key)? } else { track_file(&app, &key, &extension)? };
    let engine = state.engine.current()?;
    tauri::async_runtime::spawn_blocking(move || {
        let path = c_path(&file)?;
        let seconds = unsafe { hk_runtime_load_track(engine.pointer(), source_id, path.as_ptr()) };
        if seconds > 0.0 {
            Ok(LoadedTrack { duration_seconds: seconds })
        } else {
            Err("Não foi possível ler a música.".to_string())
        }
    })
    .await
    .map_err(|error| error.to_string())?
}

#[tauri::command]
pub fn control_track(
    source_id: i32,
    action: String,
    seconds: Option<f64>,
    looping: Option<bool>,
    playback_rate: Option<f32>,
    sync_metronome: Option<bool>,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    let action = CString::new(action).map_err(|_| "track_not_loaded".to_string())?;
    let flag = looping.unwrap_or(false);
    let ok = unsafe {
        hk_runtime_control_track(
            engine.pointer(), source_id, action.as_ptr(), seconds.unwrap_or(0.0),
            flag as i32, playback_rate.unwrap_or(1.0), sync_metronome.unwrap_or(false) as i32)
    };
    if ok != 0 { Ok(()) } else { Err("track_not_loaded".into()) }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct TrackStatus {
    active_id: i32,
    playing: bool,
    ended: bool,
    position_seconds: f64,
}

#[tauri::command]
pub fn track_status(state: State<'_, AppState>) -> Result<TrackStatus, String> {
    let engine = state.engine.current()?;
    let mut values = [0.0f64; 4];
    unsafe { hk_runtime_track_status(engine.pointer(), values.as_mut_ptr()) };
    Ok(TrackStatus {
        active_id: values[0] as i32,
        playing: values[1] != 0.0,
        ended: values[2] != 0.0,
        position_seconds: values[3],
    })
}

#[tauri::command]
pub fn configure_track_output(
    channel_start: i32,
    channel_count: i32,
    db: f32,
    enabled: bool,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe { hk_runtime_set_track_output(engine.pointer(), channel_start, channel_count, db, enabled as i32) };
    Ok(())
}

// ---- Rec: WAV 24-bit L/R em bronze-recordings/rec-<uuid>.wav -------------------

#[derive(Serialize)]
pub struct RecordingId {
    id: String,
}

#[tauri::command]
pub fn start_recording(
    sources: Option<u32>,
    app: AppHandle,
    state: State<'_, AppState>,
    io: State<'_, DesktopIo>,
) -> Result<RecordingId, String> {
    let engine = state.engine.current()?;
    let mut active = io.recording.lock().map_err(lock_failed)?;
    if active.is_some() && unsafe { hk_runtime_is_recording(engine.pointer()) } != 0 {
        return Err("Já existe uma gravação ativa.".into());
    }
    let directory = recordings_directory(&app)?;
    fs::create_dir_all(&directory).map_err(|_| "Pasta das gravações indisponível.".to_string())?;
    let id = format!("rec-{}", uuid::Uuid::new_v4());
    let path = c_path(&recording_file(&app, &id)?)?;
    if unsafe { hk_runtime_start_recording(engine.pointer(), path.as_ptr(), sources.unwrap_or(31)) } == 0 {
        return Err("Não foi possível iniciar a gravação.".into());
    }
    *active = Some(id.clone());
    Ok(RecordingId { id })
}

#[derive(Serialize)]
pub struct StoppedRecording {
    id: Option<String>,
    seconds: f64,
    size: u64,
}

#[tauri::command]
pub fn stop_recording(
    app: AppHandle,
    state: State<'_, AppState>,
    io: State<'_, DesktopIo>,
) -> Result<StoppedRecording, String> {
    let engine = state.engine.current()?;
    let id = io.recording.lock().map_err(lock_failed)?.take();
    let seconds = unsafe { hk_runtime_stop_recording(engine.pointer()) };
    let mut size = 0;
    if let Some(id) = &id {
        let file = recording_file(&app, id)?;
        size = fs::metadata(&file).map(|meta| meta.len()).unwrap_or(0);
        if seconds < 0.0 || size <= 44 {
            let _ = fs::remove_file(&file);
            size = 0;
        }
    }
    Ok(StoppedRecording { id, seconds, size })
}

#[derive(Serialize)]
pub struct RecordingState {
    recording: bool,
}

#[tauri::command]
pub fn recording_status(state: State<'_, AppState>) -> Result<RecordingState, String> {
    let engine = state.engine.current()?;
    Ok(RecordingState { recording: unsafe { hk_runtime_is_recording(engine.pointer()) } != 0 })
}

#[tauri::command]
pub fn delete_recording(id: String, app: AppHandle) -> Result<(), String> {
    match fs::remove_file(recording_file(&app, &id)?) {
        Err(error) if error.kind() != std::io::ErrorKind::NotFound => Err(error.to_string()),
        _ => Ok(()),
    }
}

fn safe_export_name(value: &str, fallback: &str) -> String {
    let cleaned: String = value
        .chars()
        .map(|character| if character.is_control() || "\\/:*?\"<>|".contains(character) { ' ' } else { character })
        .collect();
    let joined = cleaned.split_whitespace().collect::<Vec<_>>().join(" ");
    if joined.is_empty() { fallback.to_string() } else { joined }
}

#[derive(Serialize)]
pub struct Saved {
    saved: bool,
}

#[tauri::command]
pub async fn export_recording(
    id: String,
    format: String,
    file_name: String,
    app: AppHandle,
) -> Result<Saved, String> {
    let source = recording_file(&app, &id)?;
    let mp3 = format == "mp3";
    let name = format!("{}.{}", safe_export_name(&file_name, "Rec"), if mp3 { "mp3" } else { "wav" });
    tauri::async_runtime::spawn_blocking(move || {
        if !source.is_file() {
            return Err("Gravação inválida.".to_string());
        }
        let dialog = rfd::FileDialog::new()
            .add_filter(if mp3 { "MP3" } else { "WAV" }, &[if mp3 { "mp3" } else { "wav" }])
            .set_file_name(&name);
        let Some(destination) = dialog.save_file() else {
            return Ok(Saved { saved: false });
        };
        if mp3 {
            let (wav, out) = (c_path(&source)?, c_path(&destination)?);
            if unsafe { hk_encode_mp3(wav.as_ptr(), out.as_ptr()) } == 0 {
                return Err("Não foi possível gerar o MP3.".into());
            }
        } else {
            fs::copy(&source, &destination).map_err(|error| error.to_string())?;
        }
        Ok(Saved { saved: true })
    })
    .await
    .map_err(|error| error.to_string())?
}

// ---- CAM: o TS monta o MP4 (vídeo da câmera + WAV do motor) e o host grava -----

#[derive(Serialize)]
pub struct RecordingChunk {
    base64: String,
    size: u64,
}

/// Lê um pedaço do WAV gravado para o CAM juntar ao vídeo.
#[tauri::command]
pub fn read_recording_chunk(id: String, offset: u64, length: u64, app: AppHandle) -> Result<RecordingChunk, String> {
    let mut file = File::open(recording_file(&app, &id)?).map_err(|error| error.to_string())?;
    let size = file.metadata().map_err(|error| error.to_string())?.len();
    let start = offset.min(size);
    let mut buffer = vec![0u8; length.min(8 * 1024 * 1024).min(size - start) as usize];
    file.seek(SeekFrom::Start(start)).map_err(|error| error.to_string())?;
    file.read_exact(&mut buffer).map_err(|error| error.to_string())?;
    Ok(RecordingChunk { base64: BASE64.encode(buffer), size })
}

fn video_temp_file(app: &AppHandle) -> Result<PathBuf, String> {
    let directory = app.path().app_cache_dir().map_err(|error| error.to_string())?;
    fs::create_dir_all(&directory).map_err(|error| error.to_string())?;
    Ok(directory.join("bronze-cam.mp4"))
}

#[tauri::command]
pub fn begin_video_save(app: AppHandle, io: State<'_, DesktopIo>) -> Result<(), String> {
    let path = video_temp_file(&app)?;
    let file = File::create(&path).map_err(|error| error.to_string())?;
    *io.video.lock().map_err(lock_failed)? = Some((path, file));
    Ok(())
}

/// O MP4 chega em pedaços com a posição de cada um (o cabeçalho é corrigido no fim).
#[tauri::command]
pub fn write_video_chunk(base64: String, position: u64, io: State<'_, DesktopIo>) -> Result<(), String> {
    let bytes = BASE64.decode(base64).map_err(|error| error.to_string())?;
    let mut video = io.video.lock().map_err(lock_failed)?;
    let (_, file) = video.as_mut().ok_or("Nenhum vídeo sendo gravado.")?;
    file.seek(SeekFrom::Start(position)).map_err(|error| error.to_string())?;
    file.write_all(&bytes).map_err(|error| error.to_string())
}

#[tauri::command]
pub async fn finish_video_save(file_name: String, io: State<'_, DesktopIo>) -> Result<Saved, String> {
    let (path, file) = io.video.lock().map_err(lock_failed)?.take().ok_or("Nenhum vídeo sendo gravado.")?;
    file.sync_all().map_err(|error| error.to_string())?;
    drop(file);
    let stem = file_name.trim().strip_suffix(".mp4").unwrap_or(file_name.trim());
    let name = format!("{}.mp4", safe_export_name(stem, "Bronze Keys"));
    tauri::async_runtime::spawn_blocking(move || {
        let destination = rfd::FileDialog::new().add_filter("MP4", &["mp4"]).set_file_name(&name).save_file();
        let result = match destination {
            None => Ok(Saved { saved: false }),
            Some(destination) => fs::copy(&path, &destination).map(|_| Saved { saved: true }).map_err(|error| error.to_string()),
        };
        let _ = fs::remove_file(&path);
        result
    })
    .await
    .map_err(|error| error.to_string())?
}

#[tauri::command]
pub fn discard_video_save(io: State<'_, DesktopIo>) -> Result<(), String> {
    if let Some((path, file)) = io.video.lock().map_err(lock_failed)?.take() {
        drop(file);
        let _ = fs::remove_file(path);
    }
    Ok(())
}

// ---- Backup em ZIP: o TS monta o ZIP e o host só grava onde o usuário escolher -

#[derive(Serialize)]
pub struct BackupToken {
    token: Option<String>,
}

#[tauri::command]
pub async fn begin_backup_zip(file_name: String, io: State<'_, DesktopIo>) -> Result<BackupToken, String> {
    if !io.backups.lock().map_err(lock_failed)?.is_empty() {
        return Err("Uma exportação já está em andamento.".into());
    }
    let stem = file_name.trim().strip_suffix(".zip").unwrap_or(file_name.trim());
    let name = format!("{}.zip", safe_export_name(stem, "Bronze Keys"));
    let destination = tauri::async_runtime::spawn_blocking(move || {
        rfd::FileDialog::new().add_filter("ZIP", &["zip"]).set_file_name(&name).save_file()
    })
    .await
    .map_err(|error| error.to_string())?;
    let Some(destination) = destination else {
        return Ok(BackupToken { token: None });
    };
    let file = File::create(destination).map_err(|_| "Não foi possível abrir o destino do backup.".to_string())?;
    let token = uuid::Uuid::new_v4().to_string();
    io.backups.lock().map_err(lock_failed)?.insert(token.clone(), file);
    Ok(BackupToken { token: Some(token) })
}

#[tauri::command]
pub fn append_backup_zip(token: String, base64: String, io: State<'_, DesktopIo>) -> Result<(), String> {
    if base64.len() > 400_000 {
        return Err("Bloco de backup inválido.".into());
    }
    let bytes = BASE64.decode(base64).map_err(|error| error.to_string())?;
    let mut backups = io.backups.lock().map_err(lock_failed)?;
    let Some(file) = backups.get_mut(&token) else {
        return Err("Exportação encerrada.".into());
    };
    if file.write_all(&bytes).is_err() {
        backups.remove(&token);
        return Err("Falha na gravação do ZIP.".into());
    }
    Ok(())
}

#[tauri::command]
pub fn finish_backup_zip(token: String, io: State<'_, DesktopIo>) -> Result<(), String> {
    let Some(file) = io.backups.lock().map_err(lock_failed)?.remove(&token) else {
        return Err("Exportação encerrada.".into());
    };
    file.sync_all().map_err(|_| "Não foi possível concluir o backup.".to_string())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn catalog_url_must_be_the_public_https_bucket() {
        let good = format!("https://{CATALOG_HOST}/sounds/a.sf2");
        assert!(catalog_url_allowed(&good));
        assert!(catalog_url_allowed(&format!("https://{CATALOG_HOST}:443/a.sf2")));
        assert!(!catalog_url_allowed(&format!("http://{CATALOG_HOST}/a.sf2")));
        assert!(!catalog_url_allowed(&format!("https://{CATALOG_HOST}.evil.com/a.sf2")));
        assert!(!catalog_url_allowed(&format!("https://user@{CATALOG_HOST}/a.sf2")));
        assert!(!catalog_url_allowed(&format!("https://evil.com@{CATALOG_HOST}/a.sf2")));
        assert!(!catalog_url_allowed(&format!("https://{CATALOG_HOST}:8443/a.sf2")));
        assert!(!catalog_url_allowed("https://example.com/a.sf2"));
    }

    #[test]
    fn keys_and_recording_ids_are_validated() {
        assert!(valid_key(&"a".repeat(64)));
        assert!(!valid_key(&"A".repeat(64)));
        assert!(!valid_key(&"a".repeat(63)));
        assert!(recording_id_valid(&format!("rec-{}", uuid::Uuid::new_v4())));
        assert!(!recording_id_valid("rec-../../etc/passwd"));
        assert!(!recording_id_valid("x"));
    }

    #[test]
    fn export_names_cannot_contain_path_characters() {
        assert_eq!(safe_export_name("../a:b*c", "Rec"), ".. a b c");
        assert_eq!(safe_export_name("   ", "Rec"), "Rec");
    }

    fn write_test_wav(path: &Path, rate: u32, seconds: f32) {
        let frames = (rate as f32 * seconds) as usize;
        let mut data = Vec::with_capacity(frames * 6);
        for frame in 0..frames {
            let value = ((frame as f32 * 440.0 * std::f32::consts::TAU / rate as f32).sin() * 0.5 * 8388607.0) as i32;
            for _ in 0..2 {
                data.extend_from_slice(&value.to_le_bytes()[0..3]);
            }
        }
        let mut file = Vec::new();
        file.extend_from_slice(b"RIFF");
        file.extend_from_slice(&(36 + data.len() as u32).to_le_bytes());
        file.extend_from_slice(b"WAVEfmt ");
        file.extend_from_slice(&16u32.to_le_bytes());
        file.extend_from_slice(&1u16.to_le_bytes());
        file.extend_from_slice(&2u16.to_le_bytes());
        file.extend_from_slice(&rate.to_le_bytes());
        file.extend_from_slice(&(rate * 6).to_le_bytes());
        file.extend_from_slice(&6u16.to_le_bytes());
        file.extend_from_slice(&24u16.to_le_bytes());
        file.extend_from_slice(b"data");
        file.extend_from_slice(&(data.len() as u32).to_le_bytes());
        file.extend_from_slice(&data);
        fs::write(path, file).unwrap();
    }

    #[test]
    fn playlist_track_plays_records_and_exports_mp3() {
        let directory = std::env::temp_dir().join(format!("bronze-io-test-{}", uuid::Uuid::new_v4()));
        fs::create_dir_all(&directory).unwrap();
        // A música está em 44,1 kHz e o motor em 48 kHz: o decodificador reamostra.
        let song = directory.join("song.wav");
        write_test_wav(&song, 44100, 2.0);
        let runtime = crate::NativeRuntime::new(48000.0, 512).expect("engine");
        let handle = runtime.pointer();
        let recording = directory.join("rec.wav");
        let recording_path = c_path(&recording).unwrap();
        assert_eq!(unsafe { hk_runtime_start_recording(handle, recording_path.as_ptr(), 31) }, 1);
        assert_eq!(unsafe { hk_runtime_is_recording(handle) }, 1);
        let song_path = c_path(&song).unwrap();
        let duration = unsafe { hk_runtime_load_track(handle, 1, song_path.as_ptr()) };
        assert!((duration - 2.0).abs() < 0.01, "duration {duration}");
        let play = CString::new("play").unwrap();
        assert_eq!(unsafe { hk_runtime_control_track(handle, 1, play.as_ptr(), 0.0, 0, 1.0, 0) }, 1);
        let mut output = vec![0.0f32; 512 * 2];
        let mut peak = 0.0f32;
        for _ in 0..40 {
            unsafe { crate::hk_runtime_render(handle, output.as_mut_ptr(), 512, 2) };
            peak = output.iter().fold(peak, |highest, value| highest.max(value.abs()));
            std::thread::sleep(Duration::from_millis(10));
        }
        let mut status = [0.0f64; 4];
        unsafe { hk_runtime_track_status(handle, status.as_mut_ptr()) };
        assert_eq!(status[0] as i32, 1);
        assert_eq!(status[1], 1.0, "a música deveria estar tocando");
        assert!(status[3] > 0.1, "posição {}", status[3]);
        assert!(peak > 0.1, "a música deveria soar na saída, pico {peak}");
        let pause = CString::new("pause").unwrap();
        assert_eq!(unsafe { hk_runtime_control_track(handle, 1, pause.as_ptr(), 0.0, 0, 1.0, 0) }, 1);
        assert_eq!(unsafe { hk_runtime_control_track(handle, 9, pause.as_ptr(), 0.0, 0, 1.0, 0) }, 0);
        let seconds = unsafe { hk_runtime_stop_recording(handle) };
        assert!(seconds > 0.0, "gravou {seconds}");
        assert!(fs::metadata(&recording).unwrap().len() > 44 * 4);
        let mp3 = directory.join("rec.mp3");
        let mp3_path = c_path(&mp3).unwrap();
        assert_eq!(unsafe { hk_encode_mp3(recording_path.as_ptr(), mp3_path.as_ptr()) }, 1);
        assert!(fs::metadata(&mp3).unwrap().len() > 1000);
        // A gravação também volta como música da Playlist.
        let reloaded = unsafe { hk_runtime_load_track(handle, 2, recording_path.as_ptr()) };
        assert!(reloaded > 0.0);
        // Windows (Media Foundation) e macOS (AudioToolbox) também abrem o MP3 exportado.
        #[cfg(any(windows, target_os = "macos"))]
        {
            let decoded = unsafe { hk_runtime_load_track(handle, 3, mp3_path.as_ptr()) };
            assert!((decoded - reloaded).abs() < 0.2, "mp3 {decoded}s contra wav {reloaded}s");
        }
        drop(runtime);
        let _ = fs::remove_dir_all(&directory);
    }
}
