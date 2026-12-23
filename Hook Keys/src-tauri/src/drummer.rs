// Bronze Drummer no Windows e no macOS antigo: o mesmo motor C++ (DrummerBus) do Mac e do iPad.
// - Comandos do motor: os mesmos do HookKeysNativeEngine.mm.
// - Caminho rápido do MIDI (Router): igual ao BronzeDrummerRealtime do Swift. A nota toca o motor
//   direto na thread do MIDI; a tela recebe depois só o que acende e o estado do pedal.
// - Pacote adicional: SF2 e WAV da pasta "22-Bronze Drummer/" do R2, em <dados do app>/BronzeDrummer/Pack.
// - Imagens das peças e fotos da bateria: recursos do instalador (pasta BronzeDrummer).

use super::AppState;
use serde::{Deserialize, Serialize};
use std::{
    collections::HashMap,
    ffi::{c_char, c_void, CString},
    fs::{self, File},
    io::{Read, Write},
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        Mutex,
    },
    time::{Duration, Instant},
};
use tauri::{AppHandle, Emitter, Manager, State};

unsafe extern "C" {
    fn hk_drummer_enable(handle: *mut c_void, module: i32) -> i32;
    fn hk_drummer_disable(handle: *mut c_void, module: i32);
    fn hk_drummer_load_soundfont(handle: *mut c_void, module: i32, channel: i32, path: *const c_char) -> i32;
    fn hk_drummer_load_sample(handle: *mut c_void, module: i32, channel: i32, path: *const c_char) -> i32;
    fn hk_drummer_clear_channel(handle: *mut c_void, module: i32, channel: i32);
    fn hk_drummer_configure_mix(handle: *mut c_void, module: i32, channel: i32, gain: f32, pan: f32, tuning: f32) -> i32;
    fn hk_drummer_configure_envelope(
        handle: *mut c_void, module: i32, channel: i32, enabled: i32, attack_ms: f32, decay_ms: f32,
        sustain_db: f32, sustain_ms: f32, release_ms: f32) -> i32;
    fn hk_drummer_configure_strike_mode(handle: *mut c_void, module: i32, channel: i32, mode: i32) -> i32;
    fn hk_drummer_configure_velocity_depth(handle: *mut c_void, module: i32, depth: f32) -> i32;
    fn hk_drummer_configure_effects(
        handle: *mut c_void, module: i32, channel: i32, eq_enabled: i32, types: *const i32,
        frequencies: *const f32, gains: *const f32, qualities: *const f32, cut_stages: *const i32,
        compressor_enabled: i32, compressor: *const f32, reverb_enabled: i32, impulse: i32,
        reverb_mix: f32, reverb_decay: f32, reverb_low_cut: f32, reverb_mod: f32, delay_enabled: i32,
        delay_sync: i32, delay_ms: f32, beat_multiplier: f32, feedback: f32, delay_mix: f32) -> i32;
    fn hk_drummer_trigger(handle: *mut c_void, module: i32, channel: i32, key: i32, velocity: i32) -> i32;
    fn hk_drummer_choke(handle: *mut c_void, module: i32, channel: i32, key: i32) -> i32;
    fn hk_drummer_peaks(handle: *mut c_void, module: i32, output: *mut f32, capacity: usize) -> usize;
    fn hk_drummer_eq_spectrum(handle: *mut c_void, module: i32, channel: i32, output: *mut f32, capacity: usize) -> usize;
}

const CATALOG_HOST: &str = "pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev";
const PACK_PREFIX: &str = "22-Bronze Drummer/";
const MODULE_LIMIT: i32 = 10;
const CHANNELS: i32 = 13;
const MASTER: i32 = CHANNELS;
const HIHAT_SEMI_OPEN: i32 = 44;
const HIHAT_OPEN: i32 = 46;

// ---- Caminho rápido do MIDI ---------------------------------------------------

/// Abertura do hihat: 0 normal, 1 aberto, 2 semi-open, 3 fechado (mesma ordem do enum do Swift).
type Articulation = u8;
const NORMAL: Articulation = 0;
const OPEN: Articulation = 1;
const SEMI_OPEN: Articulation = 2;
const CLOSED: Articulation = 3;

/// Pedal: 0 fechado, 1 semi-open, 2 aberto (sem entrada = aberto).
type Stage = u8;
const STAGE_CLOSED: Stage = 0;
const STAGE_SEMI: Stage = 1;
const STAGE_OPEN: Stage = 2;

#[derive(Deserialize, Clone)]
#[serde(rename_all = "camelCase")]
pub struct RealtimeMap {
    /// true = CC, false = nota.
    cc: bool,
    number: u8,
    /// Canal MIDI de 1 a 16; 0 = qualquer canal.
    channel: u8,
    /// Curva de velocity já calculada na tela: velocity de entrada (0-127) → velocity da peça.
    curve: Vec<u8>,
    /// Só no Hihat: abertura fixa deste mapeamento (0 = segue o pedal).
    #[serde(default)]
    articulation: Articulation,
    #[serde(default)]
    inverted: bool,
}

impl RealtimeMap {
    fn matches(&self, cc: bool, number: u8, channel: u8) -> bool {
        self.cc == cc && self.number == number && (self.channel == 0 || self.channel == channel)
    }
    fn apply(&self, value: u8) -> i32 {
        self.curve.get(value.min(127) as usize).copied().map(i32::from).unwrap_or(value as i32)
    }
}

#[derive(Deserialize, Clone)]
#[serde(rename_all = "camelCase")]
pub struct RealtimePiece {
    channel: i32,
    map: RealtimeMap,
    hihat: bool,
    /// Tecla de cada abertura [normal, aberto, semi-open, fechado]; -1 = sem peça carregada (só acende).
    keys: [i32; 4],
}

#[derive(Deserialize, Clone)]
#[serde(rename_all = "camelCase")]
pub struct RealtimeModule {
    module: i32,
    receives: bool,
    pieces: Vec<RealtimePiece>,
    pedal: Vec<RealtimeMap>,
    hihat_channels: Vec<i32>,
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
pub struct RealtimeHit {
    module: i32,
    channel: i32,
    velocity: i32,
    articulation: Articulation,
}

#[derive(Serialize, Clone, Default)]
#[serde(rename_all = "camelCase")]
pub struct RealtimeResult {
    hits: Vec<RealtimeHit>,
    /// [módulo, estágio] de cada pedal que mudou.
    stages: Vec<[i32; 2]>,
}

#[derive(Default)]
struct RouterState {
    modules: Vec<RealtimeModule>,
    stages: HashMap<i32, Stage>,
    control_values: HashMap<u16, u8>,
}

#[derive(Default)]
pub struct Router(Mutex<RouterState>);

impl Router {
    fn update(&self, modules: Vec<RealtimeModule>) {
        if let Ok(mut state) = self.0.lock() {
            state.stages.retain(|module, _| modules.iter().any(|item| item.module == *module));
            state.modules = modules;
        }
    }

    /// Nota do controlador (velocity 0 = solta): pedal por nota e peças mapeadas.
    pub fn note(&self, engine: *mut c_void, channel: u8, note: u8, velocity: u8) -> RealtimeResult {
        let mut result = RealtimeResult::default();
        let Ok(mut state) = self.0.lock() else { return result };
        if state.modules.is_empty() { return result; }
        pedal(&mut state, engine, false, note, channel, velocity, &mut result);
        if velocity > 0 { trigger(&state, engine, false, note, channel, velocity, &mut result); }
        result
    }

    /// CC: pedal de expressão e peças mapeadas (toca quando o valor sai do zero, com o valor como velocity).
    pub fn control(&self, engine: *mut c_void, channel: u8, cc: u8, value: u8) -> RealtimeResult {
        let mut result = RealtimeResult::default();
        let Ok(mut state) = self.0.lock() else { return result };
        if state.modules.is_empty() { return result; }
        let key = u16::from(channel) * 128 + u16::from(cc);
        let previous = state.control_values.insert(key, value).unwrap_or(0);
        pedal(&mut state, engine, true, cc, channel, value, &mut result);
        if value > 0 && previous == 0 { trigger(&state, engine, true, cc, channel, value, &mut result); }
        result
    }
}

fn stage_for_control(value: i32) -> Stage {
    if value >= 85 { STAGE_CLOSED } else if value >= 43 { STAGE_SEMI } else { STAGE_OPEN }
}

fn choke(engine: *mut c_void, module: i32, channel: i32, keep_semi_open: bool) {
    if engine.is_null() { return; }
    unsafe {
        hk_drummer_choke(engine, module, channel, HIHAT_OPEN);
        if !keep_semi_open { hk_drummer_choke(engine, module, channel, HIHAT_SEMI_OPEN); }
    }
}

fn pedal(state: &mut RouterState, engine: *mut c_void, cc: bool, number: u8, channel: u8, value: u8,
         result: &mut RealtimeResult) {
    let mut changes = Vec::new();
    for info in &state.modules {
        let Some(map) = info.pedal.iter().find(|map| map.matches(cc, number, channel)) else { continue };
        // Inverter: nota apertada abre e solta fecha; no CC o valor (depois da curva) vira 127 − valor.
        let curved = if value > 0 { map.apply(value) } else { 0 };
        let stage = if !cc {
            if (value > 0) != map.inverted { STAGE_CLOSED } else { STAGE_OPEN }
        } else {
            stage_for_control(if map.inverted { 127 - curved } else { curved })
        };
        changes.push((info.module, stage, info.hihat_channels.clone()));
    }
    for (module, stage, hihats) in changes {
        let previous = state.stages.insert(module, stage).unwrap_or(STAGE_OPEN);
        result.stages.push([module, i32::from(stage)]);
        // Pedal fechando corta o hihat aberto (e o semiaberto) que ainda soa.
        if stage != previous && stage != STAGE_OPEN {
            for channel in hihats { choke(engine, module, channel, stage == STAGE_SEMI); }
        }
    }
}

fn trigger(state: &RouterState, engine: *mut c_void, cc: bool, number: u8, channel: u8, velocity: u8,
           result: &mut RealtimeResult) {
    for info in state.modules.iter().filter(|info| info.receives) {
        for piece in info.pieces.iter().filter(|piece| piece.map.matches(cc, number, channel)) {
            let level = piece.map.apply(velocity).clamp(1, 127);
            let mut articulation = NORMAL;
            if piece.hihat {
                // Sem pedal mapeado o hihat toca fechado.
                let by_pedal = if info.pedal.is_empty() { CLOSED } else {
                    match state.stages.get(&info.module).copied().unwrap_or(STAGE_OPEN) {
                        STAGE_CLOSED => CLOSED,
                        STAGE_SEMI => SEMI_OPEN,
                        _ => OPEN,
                    }
                };
                articulation = if piece.map.articulation != NORMAL { piece.map.articulation } else { by_pedal };
                // Hihat fechado corta o aberto e o semiaberto; o semiaberto corta o aberto.
                if articulation == CLOSED { choke(engine, info.module, piece.channel, false); }
                else if articulation == SEMI_OPEN { choke(engine, info.module, piece.channel, true); }
            }
            result.hits.push(RealtimeHit { module: info.module, channel: piece.channel, velocity: level, articulation });
            let key = piece.keys[articulation as usize];
            if key >= 0 && !engine.is_null() {
                unsafe { hk_drummer_trigger(engine, info.module, piece.channel, key, level); }
            }
        }
    }
}

/// Chamado pela thread do MIDI (main.rs) depois de mandar a mensagem ao motor.
pub fn route_midi(router: &Router, app: &AppHandle, engine: *mut c_void, status: u8, data1: u8, data2: u8) {
    let kind = status & 0xf0;
    let channel = (status & 0x0f) + 1;
    let result = match kind {
        0x90 => router.note(engine, channel, data1, data2),
        0x80 => router.note(engine, channel, data1, 0),
        0xb0 => router.control(engine, channel, data1, data2),
        _ => return,
    };
    if !result.hits.is_empty() || !result.stages.is_empty() {
        let _ = app.emit("drummerHits", result);
    }
}

#[tauri::command]
pub fn drummer_realtime(modules: Vec<RealtimeModule>, state: State<'_, AppState>) {
    state.drummer.update(modules);
}

// ---- Motor --------------------------------------------------------------------

fn valid_module(module: i32) -> Result<(), String> {
    if (0..MODULE_LIMIT).contains(&module) { Ok(()) } else { Err("Módulo inválido.".into()) }
}

fn pack_directory(app: &AppHandle) -> Result<PathBuf, String> {
    Ok(app.path().app_data_dir().map_err(|error| error.to_string())?.join("BronzeDrummer").join("Pack"))
}

/// Arquivo local de uma chave do R2 (só da pasta do Bronze Drummer, sem sair dela).
fn pack_file(app: &AppHandle, key: &str) -> Result<PathBuf, String> {
    let relative = key.strip_prefix(PACK_PREFIX).ok_or("Peça inválida.")?;
    if relative.is_empty() || relative.contains("..") || relative.contains('\\') || relative.contains(':')
        || relative.starts_with('/') {
        return Err("Peça inválida.".into());
    }
    let mut path = pack_directory(app)?;
    for part in relative.split('/') { path.push(part); }
    Ok(path)
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", tag = "op")]
pub enum DrummerOp {
    Enable { module: i32 },
    Disable { module: i32 },
    /// Peça do canal: a chave do R2; sem o arquivo no aparelho, o canal fica vazio.
    Piece { module: i32, channel: i32, key: Option<String>, wave: bool },
    Envelope { module: i32, channel: i32, enabled: bool, attack_ms: f32, decay_ms: f32, sustain_db: f32,
               sustain_ms: f32, release_ms: f32 },
    /// Batidas da mesma peça: 0 livre (pratos e hihat), 1 duas por nota (FX Percussion), 2 mono.
    Mono { module: i32, channel: i32, mode: i32 },
    VelocityDepth { module: i32, depth: f32 },
    Effects {
        module: i32, channel: i32, eq_enabled: bool, types: [i32; 5], frequencies: [f32; 5], gains: [f32; 5],
        qualities: [f32; 5], cut_stages: [i32; 5], compressor_enabled: bool, compressor: [f32; 6],
        reverb_enabled: bool, impulse: i32, reverb_mix: f32, reverb_decay: f32, reverb_low_cut: f32,
        reverb_mod: f32, delay_enabled: bool, delay_sync: bool, delay_ms: f32, beat_multiplier: f32,
        feedback: f32, delay_mix: f32,
    },
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct PieceResult {
    module: i32,
    channel: i32,
    loaded: bool,
}

/// Uma fila só, como a audioQueue do Mac: as mudanças chegam ao motor na ordem em que foram feitas.
static SYNC_QUEUE: Mutex<()> = Mutex::new(());

#[tauri::command]
pub async fn drummer_sync(ops: Vec<DrummerOp>, app: AppHandle, state: State<'_, AppState>) -> Result<Vec<PieceResult>, String> {
    let engine = state.engine.current()?;
    tauri::async_runtime::spawn_blocking(move || {
        let _queue = SYNC_QUEUE.lock().map_err(|_| "Motor do Bronze Drummer indisponível.".to_string())?;
        let handle = engine.pointer();
        let mut pieces = Vec::new();
        for op in ops {
            match op {
                DrummerOp::Enable { module } => {
                    valid_module(module)?;
                    unsafe { hk_drummer_enable(handle, module) };
                }
                DrummerOp::Disable { module } => {
                    valid_module(module)?;
                    unsafe { hk_drummer_disable(handle, module) };
                }
                DrummerOp::Piece { module, channel, key, wave } => {
                    valid_module(module)?;
                    if !(0..CHANNELS).contains(&channel) { return Err("Canal inválido.".into()); }
                    let path = key.as_deref().map(|key| pack_file(&app, key)).transpose()?.filter(|path| path.is_file());
                    let loaded = match path {
                        Some(path) => {
                            let native = CString::new(path.to_string_lossy().as_bytes()).map_err(|_| "Caminho inválido.".to_string())?;
                            let ok = unsafe {
                                if wave { hk_drummer_load_sample(handle, module, channel, native.as_ptr()) }
                                else { hk_drummer_load_soundfont(handle, module, channel, native.as_ptr()) }
                            } != 0;
                            if !ok { eprintln!("[BronzeDrummer] falha ao carregar {}", path.display()); }
                            ok
                        }
                        None => {
                            unsafe { hk_drummer_clear_channel(handle, module, channel) };
                            false
                        }
                    };
                    pieces.push(PieceResult { module, channel, loaded });
                }
                DrummerOp::Envelope { module, channel, enabled, attack_ms, decay_ms, sustain_db, sustain_ms, release_ms } => {
                    valid_module(module)?;
                    unsafe {
                        hk_drummer_configure_envelope(handle, module, channel, i32::from(enabled), attack_ms, decay_ms,
                            sustain_db, sustain_ms, release_ms)
                    };
                }
                DrummerOp::Mono { module, channel, mode } => {
                    valid_module(module)?;
                    unsafe { hk_drummer_configure_strike_mode(handle, module, channel, mode) };
                }
                DrummerOp::VelocityDepth { module, depth } => {
                    valid_module(module)?;
                    unsafe { hk_drummer_configure_velocity_depth(handle, module, depth.clamp(0.0, 1.0)) };
                }
                DrummerOp::Effects {
                    module, channel, eq_enabled, types, frequencies, gains, qualities, cut_stages, compressor_enabled,
                    compressor, reverb_enabled, impulse, reverb_mix, reverb_decay, reverb_low_cut, reverb_mod,
                    delay_enabled, delay_sync, delay_ms, beat_multiplier, feedback, delay_mix,
                } => {
                    valid_module(module)?;
                    if !(0..=MASTER).contains(&channel) { return Err("Canal inválido.".into()); }
                    unsafe {
                        hk_drummer_configure_effects(handle, module, channel, i32::from(eq_enabled), types.as_ptr(),
                            frequencies.as_ptr(), gains.as_ptr(), qualities.as_ptr(), cut_stages.as_ptr(),
                            i32::from(compressor_enabled), compressor.as_ptr(), i32::from(reverb_enabled), impulse,
                            reverb_mix, reverb_decay, reverb_low_cut, reverb_mod, i32::from(delay_enabled),
                            i32::from(delay_sync), delay_ms, beat_multiplier, feedback, delay_mix)
                    };
                }
            }
        }
        Ok(pieces)
    })
    .await
    .map_err(|error| error.to_string())?
}

/// Volume, Pan e Tuner vão direto (sem fila): o fader responde na hora.
#[tauri::command]
pub fn drummer_mix(module: i32, channel: i32, gain: f32, pan: f32, tuning: f32, state: State<'_, AppState>) -> Result<(), String> {
    valid_module(module)?;
    if !(0..=MASTER).contains(&channel) { return Err("Canal inválido.".into()); }
    let engine = state.engine.current()?;
    unsafe { hk_drummer_configure_mix(engine.pointer(), module, channel, gain, pan, tuning) };
    Ok(())
}

/// Toque da tela (peça, Kit, pad): hihat fechado corta o aberto, semiaberto corta o aberto.
#[tauri::command]
pub fn drummer_trigger(module: i32, channel: i32, key: i32, velocity: i32, choke_open: bool, choke_semi_open: bool,
                       state: State<'_, AppState>) -> Result<bool, String> {
    valid_module(module)?;
    let engine = state.engine.current()?;
    let handle = engine.pointer();
    unsafe {
        if choke_open { hk_drummer_choke(handle, module, channel, HIHAT_OPEN); }
        if choke_semi_open { hk_drummer_choke(handle, module, channel, HIHAT_SEMI_OPEN); }
        Ok(hk_drummer_trigger(handle, module, channel, key, velocity.clamp(1, 127)) != 0)
    }
}

#[tauri::command]
pub fn drummer_peaks(module: i32, state: State<'_, AppState>) -> Result<Vec<f32>, String> {
    valid_module(module)?;
    let engine = state.engine.current()?;
    let mut values = vec![0.0_f32; 64];
    let count = unsafe { hk_drummer_peaks(engine.pointer(), module, values.as_mut_ptr(), values.len()) };
    values.truncate(count);
    Ok(values)
}

#[tauri::command]
pub fn drummer_eq_spectrum(module: i32, channel: i32, state: State<'_, AppState>) -> Result<Vec<f32>, String> {
    valid_module(module)?;
    let engine = state.engine.current()?;
    let mut levels = vec![0.0_f32; 512];
    let count = unsafe { hk_drummer_eq_spectrum(engine.pointer(), module, channel, levels.as_mut_ptr(), levels.len()) };
    levels.truncate(count);
    Ok(levels)
}

// ---- Pacote adicional ---------------------------------------------------------

#[derive(Deserialize, Clone)]
pub struct PackFile {
    key: String,
    size: u64,
}

fn file_ready(path: &Path, size: u64) -> bool {
    fs::metadata(path).map(|meta| meta.is_file() && meta.len() == size).unwrap_or(false)
}

/// Bytes que faltam no aparelho (arquivos novos ou com tamanho errado).
#[tauri::command]
pub async fn drummer_pack_missing(files: Vec<PackFile>, app: AppHandle) -> Result<u64, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let mut missing = 0;
        for file in &files {
            if !file_ready(&pack_file(&app, &file.key)?, file.size) { missing += file.size; }
        }
        Ok(missing)
    })
    .await
    .map_err(|error| error.to_string())?
}

fn encode_segment(segment: &str) -> String {
    let mut output = String::new();
    for byte in segment.bytes() {
        if byte.is_ascii_alphanumeric() || matches!(byte, b'-' | b'.' | b'_' | b'~') { output.push(byte as char); }
        else { output.push_str(&format!("%{byte:02X}")); }
    }
    output
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
struct PackProgress {
    done: u64,
    total: u64,
}

static PACK_CANCEL: AtomicBool = AtomicBool::new(false);
static PACK_RUNNING: AtomicBool = AtomicBool::new(false);

fn fetch_pack_file(app: &AppHandle, file: &PackFile, destination: &Path, done: u64, total: u64) -> Result<(), String> {
    let url = format!("https://{CATALOG_HOST}/{}", file.key.split('/').map(encode_segment).collect::<Vec<_>>().join("/"));
    let agent = ureq::AgentBuilder::new()
        .redirects(0)
        .timeout_connect(Duration::from_secs(15))
        .timeout_read(Duration::from_secs(30))
        .build();
    let response = agent.get(&url).set("Accept-Encoding", "identity").call().map_err(|error| match error {
        ureq::Error::Status(code, _) => format!("O servidor respondeu {code} em {}.", file.key),
        _ => "Sem conexão com o servidor.".to_string(),
    })?;
    let folder = destination.parent().ok_or("Pasta inválida.")?;
    fs::create_dir_all(folder).map_err(|error| error.to_string())?;
    let partial = destination.with_extension("part");
    let outcome = (|| -> Result<(), String> {
        let mut reader = response.into_reader().take(file.size + 1);
        let mut output = File::create(&partial).map_err(|error| error.to_string())?;
        let mut buffer = vec![0u8; 256 * 1024];
        let mut received = 0u64;
        let mut header: Vec<u8> = Vec::with_capacity(12);
        let mut last = Instant::now();
        loop {
            if PACK_CANCEL.load(Ordering::SeqCst) { return Err("cancelled".into()); }
            let count = match reader.read(&mut buffer) {
                Ok(0) => break,
                Ok(count) => count,
                Err(error) if error.kind() == std::io::ErrorKind::Interrupted => continue,
                Err(_) => return Err("A conexão caiu durante o download.".into()),
            };
            if header.len() < 12 { header.extend(buffer[..count].iter().take(12 - header.len())); }
            output.write_all(&buffer[..count]).map_err(|error| error.to_string())?;
            received += count as u64;
            if last.elapsed() >= Duration::from_millis(150) {
                last = Instant::now();
                let _ = app.emit("drummerPackProgress", PackProgress { done: done + received.min(file.size), total });
            }
        }
        if received != file.size { return Err(format!("{} veio incompleto.", file.key)); }
        // SF2 = RIFF…sfbk, WAV = RIFF…WAVE.
        if header.len() < 12 || &header[0..4] != b"RIFF" || (&header[8..12] != b"sfbk" && &header[8..12] != b"WAVE") {
            return Err(format!("{} não é um SF2 ou WAV válido.", file.key));
        }
        output.sync_all().map_err(|error| error.to_string())?;
        drop(output);
        let _ = fs::remove_file(destination);
        fs::rename(&partial, destination).map_err(|error| error.to_string())
    })();
    if outcome.is_err() { let _ = fs::remove_file(&partial); }
    outcome
}

/// Baixa o que falta do pacote, um arquivo por vez. Arquivo já baixado com o tamanho certo é pulado.
#[tauri::command]
pub async fn drummer_pack_download(files: Vec<PackFile>, app: AppHandle) -> Result<bool, String> {
    if PACK_RUNNING.swap(true, Ordering::SeqCst) { return Err("O pacote já está sendo baixado.".into()); }
    PACK_CANCEL.store(false, Ordering::SeqCst);
    let result = tauri::async_runtime::spawn_blocking(move || -> Result<bool, String> {
        let total: u64 = files.iter().map(|file| file.size).sum();
        let mut done = 0u64;
        for file in &files {
            if PACK_CANCEL.load(Ordering::SeqCst) { return Ok(false); }
            let destination = pack_file(&app, &file.key)?;
            if !file_ready(&destination, file.size) {
                match fetch_pack_file(&app, file, &destination, done, total) {
                    Err(code) if code == "cancelled" => return Ok(false),
                    other => other?,
                }
            }
            done += file.size;
            let _ = app.emit("drummerPackProgress", PackProgress { done, total });
        }
        Ok(true)
    })
    .await
    .map_err(|error| error.to_string());
    PACK_RUNNING.store(false, Ordering::SeqCst);
    result?
}

#[tauri::command]
pub fn drummer_pack_cancel() {
    PACK_CANCEL.store(true, Ordering::SeqCst);
}

// ---- Imagens ------------------------------------------------------------------

/// Imagem das peças (PNG) ou foto da bateria (JPG), dos recursos do instalador.
#[tauri::command]
pub async fn drummer_image(name: String, app: AppHandle) -> Result<tauri::ipc::Response, String> {
    if name.is_empty() || name.len() > 40 || !name.bytes().all(|byte| byte.is_ascii_alphanumeric() || byte == b'-') {
        return Err("Imagem inválida.".into());
    }
    let bundled = app.path().resource_dir().map_err(|error| error.to_string())?.join("BronzeDrummer");
    let development = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../ios/App/App/BronzeDrummer");
    tauri::async_runtime::spawn_blocking(move || {
        for folder in [bundled, development] {
            for extension in ["png", "jpg"] {
                let path = folder.join(format!("{name}.{extension}"));
                if path.is_file() {
                    return fs::read(&path).map(tauri::ipc::Response::new).map_err(|error| error.to_string());
                }
            }
        }
        Err("Imagem não encontrada.".to_string())
    })
    .await
    .map_err(|error| error.to_string())?
}

#[cfg(test)]
mod tests {
    use super::*;

    fn map(cc: bool, number: u8) -> RealtimeMap {
        RealtimeMap { cc, number, channel: 0, curve: (0..=127).collect(), articulation: NORMAL, inverted: false }
    }

    #[test]
    fn hihat_follows_pedal_and_kick_plays() {
        let router = Router::default();
        router.update(vec![RealtimeModule {
            module: 0,
            receives: true,
            pieces: vec![
                RealtimePiece { channel: 0, map: map(false, 36), hihat: false, keys: [36, -1, -1, -1] },
                RealtimePiece { channel: 2, map: map(false, 42), hihat: true, keys: [-1, 46, 44, 42] },
            ],
            pedal: vec![map(true, 4)],
            hihat_channels: vec![2],
        }]);
        let engine = std::ptr::null_mut();
        let kick = router.note(engine, 10, 36, 100);
        assert_eq!(kick.hits.len(), 1);
        assert_eq!(kick.hits[0].channel, 0);
        // Pedal solto: hihat aberto.
        assert_eq!(router.note(engine, 1, 42, 90).hits[0].articulation, OPEN);
        // Pedal de expressão: 64 = semi-open, 127 = fechado.
        assert_eq!(router.control(engine, 1, 4, 64).stages, vec![[0, i32::from(STAGE_SEMI)]]);
        assert_eq!(router.note(engine, 1, 42, 90).hits[0].articulation, SEMI_OPEN);
        router.control(engine, 1, 4, 127);
        assert_eq!(router.note(engine, 1, 42, 90).hits[0].articulation, CLOSED);
        // Nota solta não toca.
        assert!(router.note(engine, 1, 36, 0).hits.is_empty());
    }

    #[test]
    fn module_that_does_not_receive_stays_silent() {
        let router = Router::default();
        router.update(vec![RealtimeModule {
            module: 1, receives: false,
            pieces: vec![RealtimePiece { channel: 0, map: map(false, 36), hihat: false, keys: [36, -1, -1, -1] }],
            pedal: vec![], hihat_channels: vec![],
        }]);
        assert!(router.note(std::ptr::null_mut(), 1, 36, 100).hits.is_empty());
    }

    #[test]
    fn segments_are_percent_encoded() {
        assert_eq!(encode_segment("China Peiste 18.sf2"), "China%20Peiste%2018.sf2");
        assert_eq!(encode_segment("FX- Percussion"), "FX-%20Percussion");
    }
}
