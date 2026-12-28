//! Vocoder: os ajustes de cada módulo e a entrada de voz num stream próprio, em outro aparelho
//! se for o caso. A saída nunca é reaberta por causa dela: o LiveVoiceInput acerta os dois
//! relógios, como no Android, no iPad e no Mac.

use super::{audio_callback_gate::CallbackGate, device_name, AppState, NativeRuntime};
use cpal::{
    traits::{DeviceTrait, HostTrait, StreamTrait},
    BufferSize, BuildStreamError, Device, FromSample, Sample, SampleFormat, SizedSample, Stream, StreamConfig,
    SupportedBufferSize,
};
use serde::{Deserialize, Serialize};
use std::{
    collections::HashMap,
    ffi::c_void,
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc, Mutex,
    },
    time::Duration,
};
use tauri::{AppHandle, Manager, State};

unsafe extern "C" {
    fn hk_runtime_set_vocoder(
        handle: *mut c_void, module_index: usize, bands: i32, carrier: i32, patch: *const f32,
        patch_length: usize, hold_ms: f32, options: i32, values: *const f32,
    ) -> i32;
    fn hk_runtime_remove_vocoder(handle: *mut c_void, module_index: usize);
    fn hk_runtime_vocoder_levels(handle: *mut c_void, module_index: usize, output: *mut f32) -> usize;
    fn hk_voice_feed_create() -> *mut c_void;
    fn hk_voice_feed_destroy(feed: *mut c_void);
    fn hk_voice_feed_open(
        feed: *mut c_void, handle: *mut c_void, capture_rate: f64, capture_period: u32,
        render_rate: f64, render_period: u32,
    ) -> i32;
    fn hk_voice_feed_close(feed: *mut c_void);
    fn hk_voice_feed_set_channel(feed: *mut c_void, channel: i32);
    fn hk_voice_feed_set_isolation(feed: *mut c_void, enabled: i32);
    fn hk_voice_feed_deliver(feed: *mut c_void, interleaved: *const f32, frames: usize, channels: u32);
    #[cfg(target_os = "macos")]
    fn bronze_microphone_permission(prompt: i32) -> i32;
}

struct VoiceFeed(*mut c_void);
// `deliver` só na thread da captura; `open` e `close` só com ela parada; o resto é atômico.
unsafe impl Send for VoiceFeed {}
unsafe impl Sync for VoiceFeed {}

impl Drop for VoiceFeed {
    fn drop(&mut self) {
        unsafe { hk_voice_feed_destroy(self.0) }
    }
}

/// Captura no ar e o que ela atende. Mudou qualquer um destes, ela é reaberta.
struct OpenCapture {
    stream: Option<Stream>,
    gate: Arc<CallbackGate>,
    failed: Arc<AtomicBool>,
    device_id: String,
    engine: Arc<NativeRuntime>,
    render: (u32, u32),
}

struct VoiceState {
    feed: Arc<VoiceFeed>,
    enabled: bool,
    /// Vazio = entrada padrão do sistema.
    device_id: String,
    open: Option<OpenCapture>,
    watching: bool,
}

pub struct VoiceInput {
    // Fora da trava: canal e isolador mudam sem esperar a placa abrir.
    feed: Arc<VoiceFeed>,
    state: Mutex<VoiceState>,
}

impl Default for VoiceInput {
    fn default() -> Self {
        let feed = Arc::new(VoiceFeed(unsafe { hk_voice_feed_create() }));
        let state = VoiceState {
            feed: Arc::clone(&feed), enabled: false, device_id: String::new(), open: None, watching: false,
        };
        Self { feed, state: Mutex::new(state) }
    }
}

impl VoiceInput {
    /// Deixa a entrada aberta no motor atual, ou fechada se ninguém a usa.
    pub fn ensure(&self, state: &AppState) {
        if let Ok(mut voice) = self.state.lock() {
            voice.ensure(state);
        }
    }
}

impl VoiceState {
    fn close(&mut self) {
        if let Some(mut open) = self.open.take() {
            open.gate.suspend_and_wait();
            open.stream.take();
            unsafe { hk_voice_feed_close(self.feed.0) };
        }
    }

    fn ensure(&mut self, state: &AppState) {
        if !self.enabled {
            self.close();
            return;
        }
        let Ok(engine) = state.engine.current() else {
            self.close();
            return;
        };
        let render = match state.audio.lock() {
            Ok(audio) => match audio.as_ref() {
                Some(audio) => (audio.sample_rate, audio.buffer_frames),
                None => return,
            },
            Err(_) => return,
        };
        // Placa escolhida fora do ar: usa a entrada padrão até ela voltar.
        let wanted = find_input(&self.device_id).or_else(|| find_input(""));
        let Some((device, device_id)) = wanted else {
            self.close();
            return;
        };
        if self.open.as_ref().is_some_and(|open| {
            !open.failed.load(Ordering::Acquire)
                && open.device_id == device_id
                && open.render == render
                && Arc::ptr_eq(&open.engine, &engine)
        }) {
            return;
        }
        self.close();
        match self.start(&device, device_id, engine, render) {
            Ok(open) => self.open = Some(open),
            Err(error) => {
                unsafe { hk_voice_feed_close(self.feed.0) };
                eprintln!("Bronze Keys voice input: {error}");
            }
        }
    }

    fn start(
        &self, device: &Device, device_id: String, engine: Arc<NativeRuntime>, render: (u32, u32),
    ) -> Result<OpenCapture, String> {
        // A taxa em que a placa já está: pedir outra mudaria o relógio dela para todo mundo.
        let selected = device.default_input_config().map_err(|error| error.to_string())?;
        let format = selected.sample_format();
        let supported = *selected.buffer_size();
        let mut config: StreamConfig = selected.into();
        // No WASAPI compartilhado os blocos chegam a cada 10 ms, qualquer que seja o pedido.
        let floor = |rate: u32| if cfg!(windows) { rate.div_ceil(100) } else { 0 };
        let mut period = config.sample_rate.div_ceil(100).max(512);
        if let SupportedBufferSize::Range { min, max } = supported {
            if max >= min && max > 0 {
                let frames = render.1.clamp(min.max(1), max);
                config.buffer_size = BufferSize::Fixed(frames);
                period = frames.max(floor(config.sample_rate));
            }
        }
        let render_period = render.1.max(floor(render.0));
        let failed = Arc::new(AtomicBool::new(false));
        let gate = Arc::new(CallbackGate::default());
        let opened = unsafe {
            hk_voice_feed_open(
                self.feed.0, engine.pointer(), config.sample_rate as f64, period, render.0 as f64, render_period,
            )
        };
        if opened == 0 {
            return Err("o motor não aceitou a entrada".into());
        }
        let build = |config: &StreamConfig| build_input(device, config, format, &self.feed, &gate, &failed);
        let stream = build(&config)
            .or_else(|_| {
                config.buffer_size = BufferSize::Default;
                build(&config)
            })
            .map_err(|error| error.to_string())?;
        stream.play().map_err(|error| error.to_string())?;
        Ok(OpenCapture { stream: Some(stream), gate, failed, device_id, engine, render })
    }
}

impl Drop for VoiceState {
    fn drop(&mut self) {
        self.close();
    }
}

fn build_input(
    device: &Device, config: &StreamConfig, format: SampleFormat, feed: &Arc<VoiceFeed>,
    gate: &Arc<CallbackGate>, failed: &Arc<AtomicBool>,
) -> Result<Stream, BuildStreamError> {
    match format {
        SampleFormat::F32 => input_stream::<f32>(device, config, feed, gate, failed),
        SampleFormat::F64 => input_stream::<f64>(device, config, feed, gate, failed),
        SampleFormat::I16 => input_stream::<i16>(device, config, feed, gate, failed),
        SampleFormat::I24 => input_stream::<cpal::I24>(device, config, feed, gate, failed),
        SampleFormat::I32 => input_stream::<i32>(device, config, feed, gate, failed),
        SampleFormat::U16 => input_stream::<u16>(device, config, feed, gate, failed),
        _ => Err(BuildStreamError::StreamConfigNotSupported),
    }
}

fn input_stream<T>(
    device: &Device, config: &StreamConfig, feed: &Arc<VoiceFeed>, gate: &Arc<CallbackGate>, failed: &Arc<AtomicBool>,
) -> Result<Stream, BuildStreamError>
where
    T: SizedSample,
    f32: FromSample<T>,
{
    let channels = config.channels.max(1) as usize;
    let (feed, gate, failed) = (Arc::clone(feed), Arc::clone(gate), Arc::clone(failed));
    // Convertido em pedaços: nada é alocado na thread da captura.
    let mut scratch = vec![0.0_f32; 1024 * channels];
    device.build_input_stream(
        config,
        move |input: &[T], _| {
            let Some(_active) = gate.enter() else { return };
            for block in input.chunks(scratch.len()) {
                for (target, source) in scratch.iter_mut().zip(block) {
                    *target = f32::from_sample(*source);
                }
                unsafe { hk_voice_feed_deliver(feed.0, scratch.as_ptr(), block.len() / channels, channels as u32) };
            }
        },
        // Placa desligada: o vigia reabre em até 2 s.
        move |error| {
            if !matches!(error, cpal::StreamError::BufferUnderrun) {
                failed.store(true, Ordering::Release);
            }
            eprintln!("Bronze Keys voice input: {error}");
        },
        None,
    )
}

fn input_id(device: &Device) -> Option<String> {
    device.id().ok().map(|id| id.to_string())
}

/// Vazio = a entrada padrão do sistema.
fn find_input(device_id: &str) -> Option<(Device, String)> {
    let host = cpal::default_host();
    if device_id.is_empty() {
        let device = host.default_input_device()?;
        let id = input_id(&device).unwrap_or_default();
        return Some((device, id));
    }
    host.input_devices().ok()?.find_map(|device| {
        let id = input_id(&device)?;
        (id == device_id).then_some((device, id))
    })
}

#[derive(Serialize)]
pub struct InputDevice {
    id: String,
    name: String,
    channels: u16,
}

#[tauri::command]
pub async fn list_audio_input_devices() -> Vec<InputDevice> {
    let Ok(devices) = cpal::default_host().input_devices() else { return Vec::new() };
    devices
        .enumerate()
        .filter_map(|(index, device)| {
            // A escolha é salva: sem um id estável ela apontaria para outra placa depois.
            let id = input_id(&device)?;
            let name = device_name(&device).unwrap_or_else(|| format!("Entrada de áudio {}", index + 1));
            let channels = device.default_input_config().map_or(1, |config| config.channels()).clamp(1, 32);
            Some(InputDevice { id, name, channels })
        })
        .collect()
}

#[cfg(target_os = "macos")]
fn microphone_allowed(prompt: bool) -> bool {
    unsafe { bronze_microphone_permission(prompt as i32) != 0 }
}

/// O Windows não pergunta: com o microfone bloqueado em Privacidade, abrir a entrada dá acesso negado.
#[cfg(windows)]
fn microphone_allowed(_prompt: bool) -> bool {
    let Some((device, _)) = find_input("") else { return true };
    let Ok(selected) = device.default_input_config() else { return true };
    let format = selected.sample_format();
    let config: StreamConfig = selected.into();
    match device.build_input_stream_raw(&config, format, |_, _| {}, |_| {}, None) {
        Ok(_) => true,
        Err(error) => !error.to_string().to_uppercase().contains("80070005"),
    }
}

#[cfg(not(any(windows, target_os = "macos")))]
fn microphone_allowed(_prompt: bool) -> bool {
    true
}

#[tauri::command]
pub async fn request_voice_input(prompt: bool) -> HashMap<&'static str, bool> {
    // Fora da thread da tela: no Mac espera a pessoa responder à pergunta do sistema.
    let granted = tauri::async_runtime::spawn_blocking(move || microphone_allowed(prompt)).await.unwrap_or(false);
    HashMap::from([("granted", granted)])
}

#[tauri::command]
pub fn open_voice_input_settings() -> Result<(), String> {
    #[cfg(windows)]
    let (program, target) = ("explorer.exe", "ms-settings:privacy-microphone");
    #[cfg(not(windows))]
    let (program, target) = ("open", "x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone");
    std::process::Command::new(program).arg(target).spawn().map(|_| ()).map_err(|error| error.to_string())
}

#[tauri::command]
pub async fn set_voice_capture(enabled: bool, device_id: String, channel: i32, app: AppHandle) -> Result<(), String> {
    // Abrir a placa pode levar um tempo: nunca na thread da tela.
    tauri::async_runtime::spawn_blocking(move || {
        let state = app.state::<AppState>();
        unsafe { hk_voice_feed_set_channel(state.voice.feed.0, channel) };
        let mut voice = state.voice.state.lock().map_err(|_| "Entrada de voz indisponível.".to_string())?;
        voice.enabled = enabled;
        voice.device_id = device_id;
        voice.ensure(&state);
        if enabled && !voice.watching {
            voice.watching = true;
            let app = app.clone();
            std::thread::spawn(move || watch(app));
        }
        Ok(())
    })
    .await
    .map_err(|error| error.to_string())?
}

/// Enquanto o Vocoder usa a voz: placa desligada, religada ou entrada padrão trocada.
fn watch(app: AppHandle) {
    loop {
        std::thread::sleep(Duration::from_secs(2));
        let state = app.state::<AppState>();
        let Ok(mut voice) = state.voice.state.lock() else { return };
        if !voice.enabled {
            voice.watching = false;
            return;
        }
        voice.ensure(&state);
    }
}

#[tauri::command]
pub fn set_voice_isolation(enabled: bool, state: State<'_, AppState>) {
    unsafe { hk_voice_feed_set_isolation(state.voice.feed.0, enabled as i32) };
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct VocoderConfig {
    module_index: usize,
    bands: i32,
    carrier: i32,
    voice: f32,
    formant: f32,
    attack: f32,
    release: f32,
    consonants: f32,
    mix: f32,
    gate: f32,
    ensemble: f32,
    /// Patch do Bronze Synth; vazio quando a onda é outra.
    #[serde(default)]
    cat_patch: Vec<f32>,
    #[serde(default)]
    hold_ms: f32,
    #[serde(default)]
    options: i32,
}

#[tauri::command]
pub fn set_vocoder(config: VocoderConfig, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let values = [
        config.voice, config.formant, config.attack, config.release,
        config.consonants, config.mix, config.gate, config.ensemble,
    ];
    let ok = unsafe {
        hk_runtime_set_vocoder(
            engine.pointer(), config.module_index, config.bands, config.carrier, config.cat_patch.as_ptr(),
            config.cat_patch.len(), config.hold_ms, config.options, values.as_ptr(),
        )
    };
    if ok != 0 { Ok(()) } else { Err("O motor não pôde aplicar o Vocoder.".into()) }
}

#[tauri::command]
pub fn remove_vocoder(module_index: usize, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe { hk_runtime_remove_vocoder(engine.pointer(), module_index) };
    Ok(())
}

/// Voz, Gate aberto (1/0) e as bandas; vazio sem Vocoder no módulo.
#[tauri::command]
pub fn vocoder_levels(module_index: usize, state: State<'_, AppState>) -> Result<Vec<f32>, String> {
    let engine = state.engine.current()?;
    let mut values = vec![0.0_f32; 34];
    let used = unsafe { hk_runtime_vocoder_levels(engine.pointer(), module_index, values.as_mut_ptr()) };
    values.truncate(used);
    Ok(values)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Voz de mentira (440 Hz a 44,1 kHz, dois canais) pelo mesmo caminho da placa. Devolve o pico da saída.
    fn sing(engine: &NativeRuntime, feed: &VoiceFeed, voice: f32) -> f32 {
        let mut peak = 0.0_f32;
        let mut output = vec![0.0_f32; 480 * 2];
        let mut phase = 0.0_f32;
        for block in 0..120 {
            let mut input = vec![0.0_f32; 441 * 2];
            for frame in input.chunks_mut(2) {
                phase = (phase + 440.0 / 44_100.0).fract();
                frame[0] = (phase * 2.0 - 1.0) * voice;
            }
            unsafe {
                hk_voice_feed_deliver(feed.0, input.as_ptr(), 441, 2);
                super::super::hk_runtime_render(engine.pointer(), output.as_mut_ptr(), 480, 2);
            }
            if block > 60 {
                peak = output.iter().fold(peak, |peak, sample| peak.max(sample.abs()));
            }
        }
        peak
    }

    #[test]
    fn vocoder_needs_the_voice_and_the_notes() {
        let engine = NativeRuntime::new(48_000.0, 512).unwrap();
        let feed = VoiceFeed(unsafe { hk_voice_feed_create() });
        let values = [0.0_f32, 0.0, 4.0, 28.0, 0.5, 1.0, -52.0, 0.6];
        unsafe {
            super::super::hk_runtime_set_midi_input_enabled(engine.pointer(), 1);
            assert_ne!(super::super::hk_runtime_configure_module(
                engine.pointer(), 0, 1, 0, 0, 127, 0, 1, 1, 0.0, 0, 0, 0, 0, 0, 64, 0, 8, 32, 72, 127, 0, 0, 0, 0, 2, 0, 1,
            ), 0);
            assert_eq!(hk_voice_feed_open(feed.0, engine.pointer(), 44_100.0, 441, 48_000.0, 480), 1);
            hk_voice_feed_set_channel(feed.0, 0);
            assert_eq!(hk_runtime_set_vocoder(engine.pointer(), 0, 32, 4, std::ptr::null(), 0, 0.0, 0, values.as_ptr()), 1);
        }
        assert!(sing(&engine, &feed, 0.3) < 1.0e-4, "voz sem nota");
        unsafe { super::super::hk_runtime_send_midi(engine.pointer(), 0, 0x90, 60, 100) };
        let sung = sing(&engine, &feed, 0.3);
        assert!(sung > 0.01, "voz com nota: {sung}");
        assert!(sing(&engine, &feed, 0.0) < 1.0e-3, "nota sem voz");
        let mut levels = [0.0_f32; 34];
        assert_eq!(unsafe { hk_runtime_vocoder_levels(engine.pointer(), 0, levels.as_mut_ptr()) }, 34);
        unsafe { hk_runtime_remove_vocoder(engine.pointer(), 0) };
        sing(&engine, &feed, 0.3);
        assert_eq!(unsafe { hk_runtime_vocoder_levels(engine.pointer(), 0, levels.as_mut_ptr()) }, 0);
        unsafe { hk_voice_feed_close(feed.0) };
    }
}
