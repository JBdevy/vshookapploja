#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod audio_config;
mod audio_callback_gate;
mod desktop_io;
mod drummer;
mod voice;

use base64::{engine::general_purpose::STANDARD as BASE64, Engine as _};
use cpal::{
    traits::{DeviceTrait, HostTrait, StreamTrait},
    BufferSize, BuildStreamError, Device, SampleFormat, Stream, StreamConfig, SupportedBufferSize,
};
use midir::{Ignore, MidiInput, MidiInputConnection};
use serde::{Deserialize, Serialize};
use std::{
    collections::HashMap,
    ffi::{c_char, c_void, CString},
    fs::{self, File},
    io::Write,
    path::PathBuf,
    ptr::NonNull,
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc, Mutex, OnceLock, RwLock,
    },
    time::Instant,
};
use tauri::{AppHandle, Emitter, Manager, State};

unsafe extern "C" {
    fn hk_runtime_begin_preset_transition(handle: *mut c_void) -> i32;
    fn hk_runtime_commit_preset_transition(handle: *mut c_void) -> i32;
    fn hk_runtime_set_compatibility_mode(handle: *mut c_void, enabled: i32);
    fn hk_runtime_set_seamless_preset_switching(
        handle: *mut c_void,
        enabled: i32,
        cache_budget_bytes: usize,
    );
    fn hk_runtime_set_midi_input_enabled(handle: *mut c_void, enabled: i32);
    fn hk_runtime_set_lite_mode(handle: *mut c_void, enabled: i32);
    fn hk_runtime_set_trance_gate(handle: *mut c_void, module_index: usize, enabled: i32, steps: i32,
        length: i32, beat_multiplier: f32, measure_beats: f32, gate: f32, depth: f32, attack_ms: f32, release_ms: f32, swing: f32) -> i32;
    fn hk_runtime_create(sample_rate: f64, maximum_block_frames: usize) -> *mut c_void;
    fn hk_runtime_destroy(handle: *mut c_void);
    fn hk_runtime_load_soundfont(
        handle: *mut c_void,
        module_index: usize,
        path: *const c_char,
    ) -> i32;
    fn hk_runtime_load_organ_voice(
        handle: *mut c_void,
        drawbar_index: usize,
        path: *const c_char,
    ) -> i32;
    fn hk_runtime_load_pad_bank(handle: *mut c_void, bank_index: usize, path: *const c_char) -> i32;
    fn hk_runtime_configure_module_pitch(
        handle: *mut c_void, module_index: usize, tuning: f32, transpose: i32, low_cut_hz: f32,
    ) -> i32;
    fn hk_runtime_configure_module_amp(
        handle: *mut c_void, module_index: usize, depth_percent: f32, curve: *const i32,
    ) -> i32;
    fn hk_runtime_configure_module_velocity_inputs(
        handle: *mut c_void, module_index: usize, velocity: *const i32, amp: *const i32,
    ) -> i32;
    fn hk_runtime_configure_module_noise(
        handle: *mut c_void, module_index: usize, pedal: i32, pedal_db: f32, release: i32, release_db: f32,
        felt: i32, felt_db: f32, same_key_mode: i32, re_pedaling: i32,
    ) -> i32;
    fn hk_runtime_load_felt_soundfont(handle: *mut c_void, path: *const c_char) -> i32;
    fn hk_runtime_eq_spectrum(handle: *mut c_void, module_index: i32, output: *mut f32, capacity: usize) -> usize;
    fn hk_runtime_set_pad_note(
        handle: *mut c_void, bank_index: usize, note: i32, enabled: i32, velocity: i32) -> i32;
    fn hk_runtime_set_pad_output(
        handle: *mut c_void, db: f32, enabled: i32, channel_start: i32,
        channel_count: i32, low_cut_hz: f32, high_cut_hz: f32);
    fn hk_runtime_set_organ_drawbar(handle: *mut c_void, drawbar_index: usize, position: i32);
    fn hk_runtime_set_organ_manual_drawbar(handle: *mut c_void, manual: usize, drawbar_index: usize, position: i32);
    fn hk_runtime_set_organ_manual_inputs(handle: *mut c_void, upper: i32, lower: i32);
    fn hk_runtime_clone_soundfont(
        handle: *mut c_void,
        source_module_index: usize,
        target_module_index: usize,
    ) -> i32;
    fn hk_runtime_unload_soundfont(handle: *mut c_void, module_index: usize);
    fn hk_runtime_send_midi(
        handle: *mut c_void,
        input_slot: u8,
        status: u8,
        data1: u8,
        data2: u8,
    ) -> i32;
    fn hk_runtime_configure_module(
        handle: *mut c_void,
        module_index: usize,
        enabled: i32,
        input_slot: i32,
        low_note: i32,
        high_note: i32,
        octave: i32,
        sustain: i32,
        modulation: i32,
        volume_db: f32,
        gm_drum_hi_hat_choke: i32,
        drum_zero_release_mask0: i32,
        drum_zero_release_mask1: i32,
        drum_zero_release_mask2: i32,
        drum_zero_release_mask3: i32,
        polyphony: i32,
        velocity_curve0: i32,
        velocity_curve1: i32,
        velocity_curve2: i32,
        velocity_curve3: i32,
        velocity_curve4: i32,
        no_velocity_sensitivity: i32,
        mono: i32,
        legato: i32,
        output_channel_start: i32,
        output_channel_count: i32,
        output_dual_mono: i32,
        pitch_bend: i32,
    ) -> i32;
    fn hk_runtime_set_module_gain(
        handle: *mut c_void,
        module_index: usize,
        db: f32,
    ) -> i32;
    fn hk_runtime_configure_velocity_limits(
        handle: *mut c_void,
        module_index: usize,
        ignore_above: i32,
        ceiling: i32,
        oscillator1_limit: i32,
        oscillator2_limit: i32,
        oscillator3_limit: i32,
        ignore_below: i32,
    ) -> i32;
    fn hk_runtime_configure_glide(
        handle: *mut c_void,
        module_index: usize,
        portamento: i32,
        velocity_gate_enabled: i32,
        velocity_gate_inverted: i32,
        velocity_threshold: i32,
    ) -> i32;
    fn hk_runtime_configure_module_modulation(
        handle: *mut c_void,
        module_index: usize,
        mode: i32,
        rate_hz: f32,
        intensity: f32,
    ) -> i32;
    fn hk_runtime_configure_effects(
        handle: *mut c_void,
        module_index: usize,
        cutoff_hz: f32,
        cutoff_velocity: *const i32,
        cutoff_filter_type: i32,
        cutoff_envelope_enabled: i32,
        cutoff_envelope_attack_ms: f32,
        cutoff_envelope_decay_ms: f32,
        cutoff_envelope_sustain: f32,
        cutoff_envelope_release_ms: f32,
        cutoff_envelope_depth_octaves: f32,
        eq_types: *const i32,
        eq_frequencies: *const f32,
        eq_gains: *const f32,
        eq_qualities: *const f32,
        eq_cut_stages: *const i32,
        compressor_threshold_db: f32,
        compressor_ratio: f32,
        compressor_attack_ms: f32,
        compressor_release_ms: f32,
        compressor_gain_db: f32,
        compressor_mix: f32,
        delay_sync: i32,
        delay_ms: f32,
        delay_beat_multiplier: f32,
        delay_feedback: f32,
        delay_mix: f32,
        reverb_decay: f32,
        reverb_dampen: f32,
        reverb_mod: f32,
        reverb_low_cut: f32,
        reverb_size: f32,
        reverb_mix: f32,
        reverb_impulse: i32,
        rotary_enabled: i32,
        rotary_speed: i32,
        rotary_slow_hz: f32,
        rotary_fast_hz: f32,
        rotary_ramp_seconds: f32,
        rotary_depth: f32,
        rotary_mix: f32,
        rotary_modulation_enabled: i32,
        rotary_cabinet_enabled: i32,
        chorus_enabled: i32,
        chorus_rate_hz: f32,
        chorus_depth: f32,
        chorus_mix: f32,
        lo_fi_enabled: i32,
        lo_fi_bit_depth: f32,
        lo_fi_sample_rate_hz: f32,
        lo_fi_mix: f32,
        lo_fi_vinyl_enabled: i32,
        lo_fi_noise: f32,
        auto_fader_enabled: i32,
        auto_fader_beats: f32,
        auto_fader_depth_db: f32,
        input_gain_db: f32,
    ) -> i32;
    fn hk_runtime_configure_envelope(
        handle: *mut c_void,
        module_index: usize,
        attack_ms: f32,
        hold_ms: f32,
        decay_ms: f32,
        release_ms: f32,
        glide_ms: f32,
        sustain_db: f32,
    ) -> i32;
    fn hk_runtime_configure_synth(
        handle: *mut c_void, patch: *const f32, patch_len: usize, hold_ms: f32, options: i32,
    ) -> i32;
    fn hk_runtime_set_tempo(handle: *mut c_void, bpm: f32) -> i32;
    fn hk_runtime_set_global_transpose(handle: *mut c_void, semitones: i32) -> i32;
    fn hk_runtime_set_metronome_output(handle: *mut c_void, channel_start: i32, channel_count: i32);
    fn hk_runtime_configure_metronome(
        handle: *mut c_void,
        enabled: i32,
        bpm: f32,
        volume: f32,
        click_sound: i32,
        accent_enabled: i32,
        double_time_enabled: i32,
        numerator: i32,
        denominator: i32,
        restart: i32,
    );
    fn hk_runtime_set_output_gain(
        handle: *mut c_void, db: f32, enabled: i32, channel_start: i32, channel_count: i32);
    fn hk_runtime_stop_all_notes(handle: *mut c_void);
    fn hk_runtime_render(handle: *mut c_void, output: *mut f32, frames: usize, channels: usize);
    fn hk_runtime_module_peaks(handle: *mut c_void, output: *mut f32);
    fn hk_runtime_audio_load(handle: *mut c_void, output: *mut f32);
    fn hk_runtime_module_analysis(handle: *mut c_void, module_index: usize, output: *mut f32);
}

struct NativeRuntime(NonNull<c_void>);
#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeTranceGateConfig {
    module_index: usize,
    enabled: bool,
    steps: i32,
    length: i32,
    beat_multiplier: f32,
    measure_beats: f32,
    gate: f32,
    depth: f32,
    attack_ms: f32,
    release_ms: f32,
    swing: f32,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeVelocityLimitsConfig {
    module_index: usize,
    ignore_above: i32,
    ceiling: i32,
    oscillator1_limit: i32,
    oscillator2_limit: i32,
    oscillator3_limit: i32,
    #[serde(default)]
    ignore_below: i32,
}

#[tauri::command]
fn configure_velocity_limits(config: NativeVelocityLimitsConfig, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let applied = unsafe {
        hk_runtime_configure_velocity_limits(
            engine.pointer(), config.module_index, config.ignore_above, config.ceiling,
            config.oscillator1_limit, config.oscillator2_limit, config.oscillator3_limit,
            config.ignore_below,
        )
    };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar os limites de velocity.".into()) }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeGlideConfig {
    module_index: usize,
    portamento: bool,
    velocity_gate_enabled: bool,
    velocity_gate_inverted: bool,
    velocity_threshold: i32,
}

#[tauri::command]
fn configure_glide(config: NativeGlideConfig, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let applied = unsafe {
        hk_runtime_configure_glide(
            engine.pointer(), config.module_index, config.portamento as i32,
            config.velocity_gate_enabled as i32, config.velocity_gate_inverted as i32,
            config.velocity_threshold,
        )
    };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar o Glide.".into()) }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeModuleModulationConfig {
    module_index: usize,
    // 0 User, 1 LFO de pitch, 2 Tremolo.
    mode: i32,
    rate_hz: f32,
    intensity: f32,
}

#[tauri::command]
fn configure_module_modulation(
    config: NativeModuleModulationConfig,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    let applied = unsafe {
        hk_runtime_configure_module_modulation(
            engine.pointer(), config.module_index, config.mode.clamp(0, 4), config.rate_hz,
            config.intensity.clamp(0.0, 1.0),
        )
    };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar a modulação do módulo.".into()) }
}

#[tauri::command]
fn configure_trance_gate(config: NativeTranceGateConfig, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let applied = unsafe { hk_runtime_set_trance_gate(engine.pointer(), config.module_index,
        config.enabled as i32, config.steps, config.length, config.beat_multiplier,
        config.measure_beats, config.gate,
        config.depth, config.attack_ms, config.release_ms, config.swing) };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar o Trance Gate.".into()) }
}

#[tauri::command]
async fn begin_preset_transition(state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    tauri::async_runtime::spawn_blocking(move || {
        if unsafe { hk_runtime_begin_preset_transition(engine.pointer()) } != 0 {
            Ok(())
        } else {
            Err("Não foi possível preparar o preset sem interromper as notas anteriores.".into())
        }
    }).await.map_err(|error| error.to_string())?
}

#[tauri::command]
fn commit_preset_transition(state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    if unsafe { hk_runtime_commit_preset_transition(engine.pointer()) } != 0 { Ok(()) }
    else { Err("Não foi possível aplicar o novo preset.".into()) }
}
unsafe impl Send for NativeRuntime {}
unsafe impl Sync for NativeRuntime {}

impl NativeRuntime {
    fn new(sample_rate: f64, block_frames: usize) -> Result<Self, String> {
        if !sample_rate.is_finite()
            || sample_rate < audio_config::MIN_SAMPLE_RATE as f64
            || sample_rate > audio_config::MAX_SAMPLE_RATE as f64
        {
            return Err("A taxa de amostragem da saída não é compatível com o motor de áudio.".into());
        }
        NonNull::new(unsafe { hk_runtime_create(sample_rate, block_frames) })
            .map(Self)
            .ok_or_else(|| "Não foi possível criar o motor de áudio.".to_string())
    }

    fn pointer(&self) -> *mut c_void {
        self.0.as_ptr()
    }

    // Felt: o feltro do martelo, uma amostra fixa do app tocada junto com cada tecla dos pianos.
    fn load_felt(&self, path: &PathBuf) -> Result<(), String> {
        let native_path = CString::new(path.to_string_lossy().as_bytes())
            .map_err(|_| "O caminho do Felt é inválido.".to_string())?;
        if unsafe { hk_runtime_load_felt_soundfont(self.pointer(), native_path.as_ptr()) } == 0 {
            return Err("Não foi possível carregar o Felt.".into());
        }
        Ok(())
    }

    fn load_organ_voices(&self, paths: &[PathBuf]) -> Result<(), String> {
        if paths.len() != 9 {
            return Err("O banco do Organ está incompleto.".into());
        }
        for (index, path) in paths.iter().enumerate() {
            let native_path = CString::new(path.to_string_lossy().as_bytes())
                .map_err(|_| "O caminho do banco do Organ é inválido.".to_string())?;
            if unsafe { hk_runtime_load_organ_voice(self.pointer(), index, native_path.as_ptr()) } == 0 {
                return Err(format!("Não foi possível carregar o drawbar {} do Organ.", index + 1));
            }
        }
        Ok(())
    }

    fn load_pad_bank(&self, bank_index: usize, path: &PathBuf) -> Result<(), String> {
        let native_path = CString::new(path.to_string_lossy().as_bytes())
            .map_err(|_| format!("O caminho do banco do Pad {} é inválido.", bank_index + 1))?;
        if unsafe { hk_runtime_load_pad_bank(self.pointer(), bank_index, native_path.as_ptr()) } != 0 {
            Ok(())
        } else {
            Err(format!("Não foi possível carregar o banco SF2 do Pad {}.", bank_index + 1))
        }
    }
}

impl Drop for NativeRuntime {
    fn drop(&mut self) {
        unsafe { hk_runtime_destroy(self.pointer()) }
    }
}

struct AudioRuntime {
    _stream: Stream,
    _engine: Arc<NativeRuntime>,
    sample_rate: u32,
    buffer_frames: u32,
    failed: Arc<AtomicBool>,
    callback_seen: Arc<AtomicBool>,
    callback_gate: Arc<audio_callback_gate::CallbackGate>,
}

struct EngineHub(RwLock<Option<Arc<NativeRuntime>>>);

impl EngineHub {
    fn current(&self) -> Result<Arc<NativeRuntime>, String> {
        self.0
            .read()
            .map_err(|_| "Motor de áudio indisponível.".to_string())?
            .clone()
            .ok_or_else(|| "O motor ainda não foi inicializado.".to_string())
    }
}

struct UploadSession {
    file: File,
    temporary: PathBuf,
    destination: PathBuf,
}

#[derive(Deserialize, Clone)]
#[serde(rename_all = "camelCase")]
struct BlockedNote {
    input_id: Option<String>,
    /// 1-16; 0 = qualquer canal.
    channel: u8,
    note: u8,
}

/// Modo Learn Note: notas dos presets (por entrada e canal) e, durante o Learn, todo Note On fora do canal 10.
#[derive(Default)]
struct BlockedNotes {
    learning: bool,
    notes: Vec<BlockedNote>,
}

impl BlockedNotes {
    fn blocks(&self, input_id: &str, status: u8, note: u8, velocity: u8) -> bool {
        if status & 0xf0 != 0x90 || velocity == 0 || status & 0x0f == 9 {
            return false;
        }
        let channel = (status & 0x0f) + 1;
        self.learning
            || self.notes.iter().any(|blocked| {
                blocked.note == note
                    && (blocked.channel == 0 || blocked.channel == channel)
                    && blocked.input_id.as_deref().map_or(true, |id| id == input_id)
            })
    }
}

struct AppState {
    audio_restart: Mutex<()>,
    engine: Arc<EngineHub>,
    audio: Mutex<Option<AudioRuntime>>,
    midi: Mutex<Vec<MidiInputConnection<()>>>,
    uploads: Mutex<HashMap<usize, UploadSession>>,
    compatibility_mode: Arc<AtomicBool>,
    /// Modo Learn Note: Note On que não chega ao motor nem ao Drummer.
    blocked_notes: Arc<RwLock<BlockedNotes>>,
    allow_close: AtomicBool,
    /// Caminho rápido do MIDI do Bronze Drummer.
    drummer: Arc<drummer::Router>,
    /// Entrada de voz do Vocoder.
    voice: voice::VoiceInput,
}

impl Default for AppState {
    fn default() -> Self {
        Self {
            audio_restart: Mutex::new(()),
            engine: Arc::new(EngineHub(RwLock::new(None))),
            audio: Mutex::new(None),
            midi: Mutex::new(Vec::new()),
            uploads: Mutex::new(HashMap::new()),
            compatibility_mode: Arc::new(AtomicBool::new(false)),
            blocked_notes: Arc::new(RwLock::new(BlockedNotes::default())),
            allow_close: AtomicBool::new(false),
            drummer: Arc::new(drummer::Router::default()),
            voice: voice::VoiceInput::default(),
        }
    }
}

#[derive(Serialize)]
struct AudioDevice {
    id: String,
    name: String,
    channels: u16,
}

#[derive(Serialize)]
struct MidiDevice {
    id: String,
    name: String,
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
struct MidiNoteEvent {
    channel: u8,
    input_id: String,
    note_number: u8,
    velocity: u8,
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
struct MidiControlEvent {
    channel: u8,
    input_id: String,
    controller: u8,
    value: u8,
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
struct MidiPitchBendEvent {
    channel: u8,
    input_id: String,
    value: u16,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct ModuleConfig {
    module_index: usize,
    enabled: bool,
    input_slot: i32,
    low_note: i32,
    high_note: i32,
    octave: i32,
    sustain: bool,
    modulation: bool,
    volume_db: f32,
    gm_drum_hi_hat_choke: bool,
    #[serde(default)]
    drum_zero_release_mask0: i32,
    #[serde(default)]
    drum_zero_release_mask1: i32,
    #[serde(default)]
    drum_zero_release_mask2: i32,
    #[serde(default)]
    drum_zero_release_mask3: i32,
    polyphony: i32,
    velocity_curve0: i32,
    velocity_curve1: i32,
    velocity_curve2: i32,
    velocity_curve3: i32,
    velocity_curve4: i32,
    no_velocity_sensitivity: bool,
    mono: bool,
    legato: bool,
    output_channel_start: i32,
    output_channel_count: i32,
    #[serde(default)]
    output_dual_mono: bool,
    // BEND do módulo: vem ligado quando a interface não manda.
    #[serde(default = "default_true")]
    pitch_bend: bool,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct EnvelopeConfig {
    module_index: usize,
    attack_ms: f32,
    hold_ms: f32,
    decay_ms: f32,
    release_ms: f32,
    #[serde(default)]
    glide_ms: f32,
    #[serde(default)]
    sustain_db: f32,
}

fn default_true() -> bool { true }
// Os nomes permanecem no ABI, mas transportam Amount (semitons), Rate (Hz)
// e um campo reservado. O efeito visível é Vibes e não possui Mix.
fn default_lo_fi_bit_depth() -> f32 { 0.25 }
fn default_lo_fi_sample_rate() -> f32 { 1.0 }
fn default_lo_fi_mix() -> f32 { 1.0 }
fn default_vibes_vinyl_enabled() -> bool { true }
fn default_vibes_noise() -> f32 { -24.0 }

// Low Cut do reverb desligado (20 Hz) para quem manda a config sem o campo.
fn default_reverb_low_cut() -> f32 {
    20.0
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct EffectsConfig {
    module_index: usize,
    cutoff_hz: f32,
    cutoff_velocity0: i32,
    cutoff_velocity1: i32,
    cutoff_velocity2: i32,
    cutoff_velocity3: i32,
    cutoff_velocity4: i32,
    #[serde(default)]
    cutoff_filter_type: i32,
    #[serde(default)]
    cutoff_envelope_enabled: bool,
    #[serde(default)]
    cutoff_envelope_attack_ms: f32,
    #[serde(default)]
    cutoff_envelope_decay_ms: f32,
    #[serde(default)]
    cutoff_envelope_sustain: f32,
    #[serde(default)]
    cutoff_envelope_release_ms: f32,
    #[serde(default)]
    cutoff_envelope_depth_octaves: f32,
    eq_types: Vec<i32>,
    eq_frequencies: Vec<f32>,
    eq_gains: Vec<f32>,
    eq_qualities: Vec<f32>,
    eq_cut_stages: Vec<i32>,
    compressor_threshold_db: f32,
    compressor_ratio: f32,
    compressor_attack_ms: f32,
    compressor_release_ms: f32,
    compressor_gain_db: f32,
    compressor_mix: f32,
    delay_sync: bool,
    delay_ms: f32,
    delay_beat_multiplier: f32,
    delay_feedback: f32,
    delay_mix: f32,
    reverb_decay: f32,
    reverb_dampen: f32,
    #[serde(default)]
    reverb_mod: f32,
    #[serde(default = "default_reverb_low_cut")]
    reverb_low_cut: f32,
    reverb_size: f32,
    reverb_mix: f32,
    #[serde(default)]
    reverb_impulse: i32,
    rotary_enabled: bool,
    rotary_speed: i32,
    rotary_slow_hz: f32,
    rotary_fast_hz: f32,
    rotary_ramp_seconds: f32,
    rotary_depth: f32,
    rotary_mix: f32,
    #[serde(default)]
    rotary_modulation_enabled: bool,
    #[serde(default = "default_true")]
    rotary_cabinet_enabled: bool,
    #[serde(default)]
    chorus_enabled: bool,
    #[serde(default)]
    chorus_rate_hz: f32,
    #[serde(default)]
    chorus_depth: f32,
    #[serde(default)]
    chorus_mix: f32,
    #[serde(default)]
    lo_fi_enabled: bool,
    #[serde(default = "default_lo_fi_bit_depth")]
    lo_fi_bit_depth: f32,
    #[serde(default = "default_lo_fi_sample_rate")]
    lo_fi_sample_rate_hz: f32,
    #[serde(default = "default_lo_fi_mix")]
    lo_fi_mix: f32,
    #[serde(default = "default_vibes_vinyl_enabled")]
    lo_fi_vinyl_enabled: bool,
    #[serde(default = "default_vibes_noise")]
    lo_fi_noise: f32,
    #[serde(default)]
    auto_fader_enabled: bool,
    #[serde(default)]
    auto_fader_beats: f32,
    #[serde(default)]
    auto_fader_depth_db: f32,
    #[serde(default)]
    input_gain_db: f32,
}

/// No WASAPI, `name()` pode ser apenas "Alto-falantes" ou "Line". A linha estendida contém o
/// FriendlyName do Windows (normalmente com fabricante/modelo) e é o nome útil ao músico.
fn device_name(device: &Device) -> Option<String> {
    let description = device.description().ok()?;
    let extended = description
        .extended()
        .iter()
        .filter(|line| !line.trim().is_empty())
        .max_by_key(|line| line.len())
        .filter(|line| line.len() > description.name().len())
        .cloned();
    Some(extended.unwrap_or_else(|| description.name().to_owned()))
}

fn audio_devices() -> Vec<(Device, AudioDevice)> {
    cpal::default_host()
        .output_devices()
        .map(|devices| {
            devices
                .enumerate()
                .map(|(index, device)| {
                    // Algumas interfaces USB aparecem no WASAPI antes que a lista
                    // completa de formatos esteja disponível. Elas ainda são saídas
                    // válidas e não podem desaparecer do seletor por causa disso.
                    let name = device_name(&device)
                        .unwrap_or_else(|| format!("Saída de áudio {}", index + 1));
                    let channels = device
                        .supported_output_configs()
                        .ok()
                        .and_then(|configs| configs.map(|config| config.channels()).max())
                        .or_else(|| device.default_output_config().ok().map(|config| config.channels()))
                        .unwrap_or(2)
                        .clamp(1, 32);
                    // O ID do backend permanece estável mesmo que a ordem dos
                    // endpoints mude ao conectar uma interface USB.
                    let id = device
                        .id()
                        .map(|id| id.to_string())
                        .unwrap_or_else(|_| format!("desktop-audio-{index}-{name}"));
                    (device, AudioDevice { id, name, channels })
                })
                .collect()
        })
        .unwrap_or_default()
}

#[tauri::command]
fn list_audio_output_devices() -> Vec<AudioDevice> {
    audio_devices()
        .into_iter()
        .map(|(_, description)| description)
        .collect()
}

#[tauri::command]
fn list_midi_devices() -> Vec<MidiDevice> {
    let Ok(input) = MidiInput::new("Bronze Keys") else {
        return vec![];
    };
    input
        .ports()
        .iter()
        .enumerate()
        .map(|(index, port)| MidiDevice {
            id: format!("desktop-midi-{index}"),
            name: input
                .port_name(port)
                .unwrap_or_else(|_| format!("MIDI {}", index + 1)),
        })
        .collect()
}

fn select_device(device_id: &str) -> Result<Device, String> {
    if device_id.is_empty() {
        return cpal::default_host()
            .default_output_device()
            .ok_or_else(|| "Nenhuma saída de áudio foi encontrada.".to_string());
    }
    audio_devices()
        .into_iter()
        .find(|(_, description)| description.id == device_id)
        .map(|(device, _)| device)
        .ok_or_else(|| "O dispositivo de áudio selecionado não está mais conectado.".to_string())
}

fn organ_voice_paths(app: &AppHandle) -> Result<Vec<PathBuf>, String> {
    let bundled = app.path().resource_dir()
        .map_err(|error| format!("Não foi possível localizar os recursos do Organ: {error}"))?
        .join("hook-b3");
    let development = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../native-engine/assets/hook-b3");
    let directory = if bundled.join("drawbar-0.sf2").is_file() {
        bundled
    } else {
        development
    };
    let paths = (0..9)
        .map(|index| directory.join(format!("drawbar-{index}.sf2")))
        .collect::<Vec<_>>();
    if paths.iter().all(|path| path.is_file()) {
        Ok(paths)
    } else {
        Err("Os nove bancos SF2 do Organ não foram encontrados na instalação.".into())
    }
}

fn felt_soundfont_path(app: &AppHandle) -> Result<PathBuf, String> {
    let bundled = app.path().resource_dir()
        .map_err(|error| format!("Não foi possível localizar o Felt: {error}"))?
        .join("felt").join("Felt.sf2");
    let development = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../native-engine/assets/felt/Felt.sf2");
    if bundled.is_file() { Ok(bundled) } else if development.is_file() { Ok(development) }
    else { Err("O Felt.sf2 não foi encontrado na instalação.".into()) }
}

fn pad_bank_paths(app: &AppHandle) -> Result<Vec<PathBuf>, String> {
    let resource_dir = app.path().resource_dir()
        .map_err(|error| format!("Não foi possível localizar os recursos dos Pads: {error}"))?
        .join("pads");
    let development_dir = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../native-engine/assets/pads");
    (1..=2)
        .map(|number| {
            let file_name = format!("pads-{number}.sf2");
            let bundled = resource_dir.join(&file_name);
            let development = development_dir.join(&file_name);
            if bundled.is_file() { Ok(bundled) }
            else if development.is_file() { Ok(development) }
            else { Err(format!("O banco SF2 do Pad {number} não foi encontrado na instalação.")) }
        })
        .collect()
}

fn start_audio(
    app: &AppHandle,
    state: &AppState,
    device_id: &str,
    requested_channels: u16,
    buffer_size: u32,
    sample_rate: u32,
    preserve_engine: bool,
) -> Result<(), String> {
    let _restart = state.audio_restart.lock()
        .map_err(|_| "Falha ao sincronizar a troca da saída de áudio.".to_string())?;
    let device = select_device(device_id)?;
    let buffer_size = buffer_size.clamp(64, 512);
    let requested_channels = requested_channels.clamp(1, 32);
    let system_default = device.default_output_config().ok();
    let selected = audio_config::select_config(
        system_default,
        device.supported_output_configs().map_err(|error| error.to_string())?,
        requested_channels,
        device_id.is_empty(),
        sample_rate,
    ).ok_or_else(|| {
        "A saída selecionada não oferece a taxa e quantidade de canais escolhidas.".to_string()
    })?;

    let channels = selected.channels();
    let sample_rate = selected.sample_rate();
    let sample_format = selected.sample_format();
    let supported_buffer_size = *selected.buffer_size();
    let reusable_engine = if preserve_engine {
        state
            .audio
            .lock()
            .map_err(|_| "Falha ao consultar o motor de áudio.".to_string())?
            .as_ref()
            .filter(|runtime| runtime.sample_rate == sample_rate)
            .map(|runtime| Arc::clone(&runtime._engine))
    } else {
        None
    };
    if preserve_engine && reusable_engine.is_none() {
        return Err("A taxa de amostragem mudou; é necessário recarregar o motor.".to_string());
    }
    let engine = match reusable_engine {
        Some(engine) => engine,
        None => {
            let engine = Arc::new(NativeRuntime::new(
                sample_rate as f64,
                buffer_size.max(512) as usize,
            )?);
            engine.load_organ_voices(&organ_voice_paths(app)?)?;
            engine.load_felt(&felt_soundfont_path(app)?)?;
            for (bank_index, path) in pad_bank_paths(app)?.iter().enumerate() {
                engine.load_pad_bank(bank_index, path)?;
            }
            engine
        }
    };
    if !preserve_engine {
        unsafe { hk_runtime_set_midi_input_enabled(engine.pointer(), 0) };
    }
    let failed = Arc::new(AtomicBool::new(false));
    let callback_seen = Arc::new(AtomicBool::new(false));
    let callback_gate = Arc::new(audio_callback_gate::CallbackGate::default());
    let mut config: StreamConfig = selected.into();
    config.buffer_size = match supported_buffer_size {
        SupportedBufferSize::Range { min, max } if max >= min && max > 0 => {
            BufferSize::Fixed(buffer_size.clamp(min.max(1), max))
        }
        SupportedBufferSize::Range { .. } | SupportedBufferSize::Unknown => BufferSize::Default,
    };

    let stream = build_audio_stream(
        &device,
        &config,
        sample_format,
        Arc::clone(&engine),
        Arc::clone(&failed),
        Arc::clone(&callback_seen),
        Arc::clone(&callback_gate),
        channels,
    )
    .or_else(|_| {
        config.buffer_size = BufferSize::Default;
        build_audio_stream(
            &device,
            &config,
            sample_format,
            Arc::clone(&engine),
            Arc::clone(&failed),
            Arc::clone(&callback_seen),
            Arc::clone(&callback_gate),
            channels,
        )
    })
    .map_err(|error| error.to_string())?;
    // Pause o stream antigo antes de ativar o novo. Quando o motor é
    // preservado, dois callbacks simultâneos consumiriam a mesma fila MIDI.
    let old_audio = {
        let mut audio = state
            .audio
            .lock()
            .map_err(|_| "Falha ao alterar a saída de áudio.".to_string())?;
        let previous = audio.take();
        if let Some(runtime) = previous.as_ref() {
            if !runtime.callback_gate.suspend_and_wait() {
                runtime.callback_gate.resume();
                *audio = previous;
                return Err("A saída anterior ainda está ocupada. Tente novamente.".into());
            }
            let _ = runtime._stream.pause();
        }
        previous
    };
    if let Err(error) = stream.play() {
        if let Some(previous) = old_audio {
            previous.callback_gate.resume();
            let _ = previous._stream.play();
            if let Ok(mut audio) = state.audio.lock() {
                *audio = Some(previous);
            }
        }
        return Err(error.to_string());
    }

    *state
        .engine
        .0
        .write()
        .map_err(|_| "Falha ao ativar o motor de áudio.".to_string())? = Some(Arc::clone(&engine));
    *state
        .audio
        .lock()
        .map_err(|_| "Falha ao registrar a saída de áudio.".to_string())? = Some(AudioRuntime {
        _stream: stream,
        _engine: engine,
        sample_rate,
        buffer_frames: buffer_size,
        failed,
        callback_seen,
        callback_gate,
    });
    drop(old_audio);
    // Motor, taxa ou bloco novos: a voz do Vocoder acompanha.
    state.voice.ensure(state);
    Ok(())
}

fn build_audio_stream(
    device: &Device,
    config: &StreamConfig,
    sample_format: SampleFormat,
    engine: Arc<NativeRuntime>,
    failed: Arc<AtomicBool>,
    callback_seen: Arc<AtomicBool>,
    callback_gate: Arc<audio_callback_gate::CallbackGate>,
    channels: u16,
) -> Result<Stream, BuildStreamError> {
    let channel_count = channels as usize;
    // Evita a primeira alocação (e eventuais realocações se o WASAPI variar
    // o bloco entregue) dentro do callback de tempo real.
    const MAX_CALLBACK_FRAMES: usize = 8192;
    let scratch_capacity = MAX_CALLBACK_FRAMES.saturating_mul(channel_count);
    match sample_format {
        SampleFormat::F32 => device.build_output_stream(
            config,
            move |output: &mut [f32], _| unsafe {
                let Some(_active) = callback_gate.enter() else { output.fill(0.0); return; };
                callback_seen.store(true, Ordering::Release);
                hk_runtime_render(
                    engine.pointer(),
                    output.as_mut_ptr(),
                    output.len() / channel_count,
                    channel_count,
                )
            },
            move |error| {
                failed.store(true, Ordering::Release);
                eprintln!("Bronze Keys audio: {error}");
            },
            None,
        ),
        SampleFormat::F64 => {
            let mut scratch = Vec::<f32>::with_capacity(scratch_capacity);
            let stream_failed = Arc::clone(&failed);
            device.build_output_stream(
                config,
                move |output: &mut [f64], _| {
                    let Some(_active) = callback_gate.enter() else { output.fill(0.0); return; };
                    callback_seen.store(true, Ordering::Release);
                    scratch.resize(output.len(), 0.0);
                    unsafe {
                        hk_runtime_render(
                            engine.pointer(),
                            scratch.as_mut_ptr(),
                            output.len() / channel_count,
                            channel_count,
                        )
                    };
                    for (target, source) in output.iter_mut().zip(&scratch) {
                        *target = source.clamp(-1.0, 1.0) as f64;
                    }
                },
                move |error| {
                    stream_failed.store(true, Ordering::Release);
                    eprintln!("Bronze Keys audio: {error}");
                },
                None,
            )
        }
        SampleFormat::I16 => {
            let mut scratch = Vec::<f32>::with_capacity(scratch_capacity);
            let stream_failed = Arc::clone(&failed);
            device.build_output_stream(
                config,
                move |output: &mut [i16], _| {
                    let Some(_active) = callback_gate.enter() else { output.fill(0); return; };
                    callback_seen.store(true, Ordering::Release);
                    scratch.resize(output.len(), 0.0);
                    unsafe {
                        hk_runtime_render(
                            engine.pointer(),
                            scratch.as_mut_ptr(),
                            output.len() / channel_count,
                            channel_count,
                        )
                    };
                    for (target, source) in output.iter_mut().zip(&scratch) {
                        *target = (source.clamp(-1.0, 1.0) * i16::MAX as f32) as i16;
                    }
                },
                move |error| {
                    stream_failed.store(true, Ordering::Release);
                    eprintln!("Bronze Keys audio: {error}");
                },
                None,
            )
        }
        SampleFormat::U16 => {
            let mut scratch = Vec::<f32>::with_capacity(scratch_capacity);
            let stream_failed = Arc::clone(&failed);
            device.build_output_stream(
                config,
                move |output: &mut [u16], _| {
                    let Some(_active) = callback_gate.enter() else { output.fill(32768); return; };
                    callback_seen.store(true, Ordering::Release);
                    scratch.resize(output.len(), 0.0);
                    unsafe {
                        hk_runtime_render(
                            engine.pointer(),
                            scratch.as_mut_ptr(),
                            output.len() / channel_count,
                            channel_count,
                        )
                    };
                    for (target, source) in output.iter_mut().zip(&scratch) {
                        *target = ((source.clamp(-1.0, 1.0) * 0.5 + 0.5) * u16::MAX as f32) as u16;
                    }
                },
                move |error| {
                    stream_failed.store(true, Ordering::Release);
                    eprintln!("Bronze Keys audio: {error}");
                },
                None,
            )
        }
        _ => Err(BuildStreamError::StreamConfigNotSupported),
    }
}

#[tauri::command]
fn initialize(
    buffer_size: u32,
    sample_rate: u32,
    app: AppHandle,
    state: State<'_, AppState>,
) -> Result<HashMap<&'static str, bool>, String> {
    let ready = state
        .audio
        .lock()
        .map_err(|_| "Motor de áudio indisponível.".to_string())?
        .is_some();
    if !ready {
        start_audio(&app, &state, "", 2, buffer_size, sample_rate, false)?;
    }
    Ok(HashMap::from([("ready", true)]))
}

#[tauri::command]
fn set_audio_output_device(
    device_id: String,
    channels: u16,
    buffer_size: u32,
    sample_rate: u32,
    preserve_engine: bool,
    app: AppHandle,
    state: State<'_, AppState>,
) -> Result<(), String> {
    start_audio(&app, &state, &device_id, channels, buffer_size, sample_rate, preserve_engine)
}

#[tauri::command]
fn configure_organ(
    drawbars: Vec<i32>,
    lower_drawbars: Option<Vec<i32>>,
    upper_input: Option<i32>,
    lower_input: Option<i32>,
    state: State<'_, AppState>,
) -> Result<(), String> {
    if drawbars.len() != 9 {
        return Err("A configuração do Organ precisa ter nove drawbars.".into());
    }
    let engine = state.engine.current()?;
    for (index, position) in drawbars.into_iter().enumerate() {
        unsafe { hk_runtime_set_organ_drawbar(engine.pointer(), index, position.clamp(0, 8)) };
    }
    // Bronze B3 de dois manuais: o Lower vem todo fechado e os dois seguem o dispositivo do módulo.
    let lower = lower_drawbars.filter(|values| values.len() == 9).unwrap_or_else(|| vec![0; 9]);
    for (index, position) in lower.into_iter().enumerate() {
        unsafe { hk_runtime_set_organ_manual_drawbar(engine.pointer(), 1, index, position.clamp(0, 8)) };
    }
    unsafe { hk_runtime_set_organ_manual_inputs(engine.pointer(), upper_input.unwrap_or(-2), lower_input.unwrap_or(-2)) };
    Ok(())
}

#[tauri::command]
fn set_midi_input_enabled(enabled: bool, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe { hk_runtime_set_midi_input_enabled(engine.pointer(), i32::from(enabled)) };
    Ok(())
}

#[tauri::command]
fn audio_output_status(state: State<'_, AppState>) -> Result<HashMap<&'static str, bool>, String> {
    let audio = state
        .audio
        .lock()
        .map_err(|_| "Motor de áudio indisponível.".to_string())?;
    let ready = audio.as_ref().is_some_and(|runtime| {
        !runtime.failed.load(Ordering::Acquire)
            && runtime.callback_seen.load(Ordering::Acquire)
    });
    Ok(HashMap::from([("ready", ready), ("failed", !ready)]))
}

#[tauri::command]
fn module_meter_levels(state: State<'_, AppState>) -> Result<[f32; 28], String> {
    let engine = state.engine.current()?;
    let mut peaks = [0.0; 28];
    unsafe { hk_runtime_module_peaks(engine.pointer(), peaks.as_mut_ptr()) };
    Ok(peaks)
}

#[tauri::command]
fn set_pad_note(
    bank_index: usize, note: i32, enabled: bool, velocity: i32,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    if !(60..=71).contains(&note) {
        return Err("A nota do Pad 1 precisa estar entre C3 e B3.".into());
    }
    if bank_index > 1 {
        return Err("Banco de Pads inválido.".into());
    }
    if unsafe { hk_runtime_set_pad_note(
        engine.pointer(), bank_index, note, enabled as i32, velocity.clamp(1, 127)) } != 0 {
        Ok(())
    } else {
        Err("A fila de áudio dos Pads está ocupada.".into())
    }
}

#[tauri::command]
fn configure_pad_output(
    db: f32, enabled: bool, channel_start: i32, channel_count: i32,
    low_cut_hz: f32, high_cut_hz: f32,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe {
        hk_runtime_set_pad_output(
            engine.pointer(), db.clamp(-90.0, 0.0), enabled as i32,
            channel_start.clamp(0, 31), if channel_count == 1 { 1 } else { 2 },
            low_cut_hz.clamp(20.0, 20_000.0), high_cut_hz.clamp(20.0, 20_000.0));
    }
    Ok(())
}

// Posições de timbre SF2 do motor: 0-6 (a 6 é o Organ, que também carrega SF2) e os módulos 9 e 10 (8 e 9).
fn is_timbre_module(index: usize) -> bool {
    index < 7 || (8..10).contains(&index)
}

#[tauri::command]
fn clone_sound_font(
    source_module_index: usize,
    target_module_index: usize,
    state: State<'_, AppState>,
) -> Result<(), String> {
    if !is_timbre_module(source_module_index) || !is_timbre_module(target_module_index) ||
        source_module_index == target_module_index {
        return Err("Módulos de timbre inválidos.".into());
    }
    let engine = state.engine.current()?;
    if unsafe {
        hk_runtime_clone_soundfont(
            engine.pointer(), source_module_index, target_module_index)
    } != 0 {
        Ok(())
    } else {
        Err("O timbre compartilhado não pôde ser preparado.".into())
    }
}

#[tauri::command]
fn unload_sound_font(module_index: usize, state: State<'_, AppState>) -> Result<(), String> {
    if !is_timbre_module(module_index) {
        return Err("Módulo de timbre inválido.".into());
    }
    let engine = state.engine.current()?;
    unsafe { hk_runtime_unload_soundfont(engine.pointer(), module_index) };
    Ok(())
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeModulePitchConfig {
    module_index: usize,
    tuning: f32,
    transpose: i32,
    low_cut_hz: f32,
}

#[tauri::command]
fn configure_module_pitch(config: NativeModulePitchConfig, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let applied = unsafe {
        hk_runtime_configure_module_pitch(
            engine.pointer(), config.module_index, config.tuning, config.transpose, config.low_cut_hz,
        )
    };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar a afinação do módulo.".into()) }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeModuleAmpConfig {
    module_index: usize,
    depth: f32,
    curve: Vec<i32>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeModuleVelocityInputsConfig {
    module_index: usize,
    velocity: Vec<i32>,
    amp: Vec<i32>,
}

// Pontos livres das curvas de velocity e do Amp (posições de entrada dos cinco pontos).
#[tauri::command]
fn configure_module_velocity_inputs(
    config: NativeModuleVelocityInputsConfig,
    state: State<'_, AppState>,
) -> Result<(), String> {
    if config.velocity.len() != 5 || config.amp.len() != 5 {
        return Err("Os pontos livres precisam de cinco posições.".into());
    }
    let engine = state.engine.current()?;
    let applied = unsafe {
        hk_runtime_configure_module_velocity_inputs(
            engine.pointer(), config.module_index, config.velocity.as_ptr(), config.amp.as_ptr(),
        )
    };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar os pontos da curva.".into()) }
}

#[tauri::command]
fn configure_module_amp(config: NativeModuleAmpConfig, state: State<'_, AppState>) -> Result<(), String> {
    if config.curve.len() != 5 {
        return Err("A curva do Amp precisa de cinco pontos.".into());
    }
    let engine = state.engine.current()?;
    let applied = unsafe {
        hk_runtime_configure_module_amp(engine.pointer(), config.module_index, config.depth, config.curve.as_ptr())
    };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar o Amp.".into()) }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct NativeModuleNoiseConfig {
    module_index: usize,
    pedal: bool,
    pedal_db: f32,
    release: bool,
    release_db: f32,
    #[serde(default)]
    felt: bool,
    #[serde(default = "default_felt_db")]
    felt_db: f32,
    #[serde(default)]
    same_key_mode: i32,
    #[serde(default = "default_re_pedaling")]
    re_pedaling: bool,
}

fn default_felt_db() -> f32 { -10.0 }
fn default_re_pedaling() -> bool { true }

#[tauri::command]
fn configure_module_noise(config: NativeModuleNoiseConfig, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let applied = unsafe {
        hk_runtime_configure_module_noise(
            engine.pointer(), config.module_index, config.pedal as i32, config.pedal_db, config.release as i32,
            config.release_db, config.felt as i32, config.felt_db, config.same_key_mode.clamp(0, 2),
            config.re_pedaling as i32,
        )
    };
    if applied != 0 { Ok(()) } else { Err("Não foi possível configurar os ruídos do módulo.".into()) }
}

#[tauri::command]
fn eq_spectrum(module_index: usize, state: State<'_, AppState>) -> Result<Vec<f32>, String> {
    if module_index >= 10 {
        return Err("Módulo inválido.".to_string());
    }
    let engine = state.engine.current()?;
    let mut levels = vec![0.0_f32; 512];
    let count = unsafe {
        hk_runtime_eq_spectrum(engine.pointer(), module_index as i32, levels.as_mut_ptr(), levels.len())
    };
    levels.truncate(count);
    Ok(levels)
}

#[tauri::command]
fn module_analysis(module_index: usize, state: State<'_, AppState>) -> Result<Vec<f32>, String> {
    if module_index >= 10 {
        return Err("Módulo inválido.".to_string());
    }
    let engine = state.engine.current()?;
    let mut analysis = vec![0.0; 2];
    unsafe { hk_runtime_module_analysis(engine.pointer(), module_index, analysis.as_mut_ptr()) };
    Ok(analysis)
}

#[tauri::command]
fn configure_module(config: ModuleConfig, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let ok = unsafe {
        hk_runtime_configure_module(
            engine.pointer(),
            config.module_index,
            config.enabled as i32,
            config.input_slot,
            config.low_note,
            config.high_note,
            config.octave,
            config.sustain as i32,
            config.modulation as i32,
            config.volume_db,
            config.gm_drum_hi_hat_choke as i32,
            config.drum_zero_release_mask0,
            config.drum_zero_release_mask1,
            config.drum_zero_release_mask2,
            config.drum_zero_release_mask3,
            config.polyphony,
            config.velocity_curve0,
            config.velocity_curve1,
            config.velocity_curve2,
            config.velocity_curve3,
            config.velocity_curve4,
            config.no_velocity_sensitivity as i32,
            config.mono as i32,
            config.legato as i32,
            config.output_channel_start,
            config.output_channel_count,
            config.output_dual_mono as i32,
            config.pitch_bend as i32,
        )
    };
    if ok != 0 {
        Ok(())
    } else {
        Err("Não foi possível configurar o módulo.".into())
    }
}

#[tauri::command]
fn set_module_gain(module_index: usize, db: f32, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    let ok = unsafe { hk_runtime_set_module_gain(engine.pointer(), module_index, db) };
    if ok != 0 {
        Ok(())
    } else {
        Err("Não foi possível ajustar o volume do módulo.".into())
    }
}

fn five_f32(values: &[f32], fallback: f32) -> [f32; 5] {
    std::array::from_fn(|index| values.get(index).copied().unwrap_or(fallback))
}

fn five_i32(values: &[i32], fallback: i32) -> [i32; 5] {
    std::array::from_fn(|index| values.get(index).copied().unwrap_or(fallback))
}

#[tauri::command]
fn configure_module_effects(
    config: EffectsConfig,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    let types = five_i32(&config.eq_types, 2);
    let frequencies = five_f32(&config.eq_frequencies, 1000.0);
    let gains = five_f32(&config.eq_gains, 0.0);
    let qualities = five_f32(&config.eq_qualities, std::f32::consts::FRAC_1_SQRT_2);
    let stages = five_i32(&config.eq_cut_stages, 1);
    let cutoff_velocity = [config.cutoff_velocity0, config.cutoff_velocity1,
        config.cutoff_velocity2, config.cutoff_velocity3, config.cutoff_velocity4];
    let ok = unsafe {
        hk_runtime_configure_effects(
            engine.pointer(),
            config.module_index,
            config.cutoff_hz,
            cutoff_velocity.as_ptr(),
            config.cutoff_filter_type,
            if config.cutoff_envelope_enabled { 1 } else { 0 },
            config.cutoff_envelope_attack_ms,
            config.cutoff_envelope_decay_ms,
            config.cutoff_envelope_sustain,
            config.cutoff_envelope_release_ms,
            config.cutoff_envelope_depth_octaves,
            types.as_ptr(),
            frequencies.as_ptr(),
            gains.as_ptr(),
            qualities.as_ptr(),
            stages.as_ptr(),
            config.compressor_threshold_db,
            config.compressor_ratio,
            config.compressor_attack_ms,
            config.compressor_release_ms,
            config.compressor_gain_db,
            config.compressor_mix,
            config.delay_sync as i32,
            config.delay_ms,
            config.delay_beat_multiplier,
            config.delay_feedback,
            config.delay_mix,
            config.reverb_decay,
            config.reverb_dampen,
            config.reverb_mod,
            config.reverb_low_cut,
            config.reverb_size,
            config.reverb_mix,
            config.reverb_impulse,
            if config.rotary_enabled { 1 } else { 0 },
            config.rotary_speed,
            config.rotary_slow_hz,
            config.rotary_fast_hz,
            config.rotary_ramp_seconds,
            config.rotary_depth,
            config.rotary_mix,
            if config.rotary_modulation_enabled { 1 } else { 0 },
            if config.rotary_cabinet_enabled { 1 } else { 0 },
            if config.chorus_enabled { 1 } else { 0 },
            config.chorus_rate_hz,
            config.chorus_depth,
            config.chorus_mix,
            if config.lo_fi_enabled { 1 } else { 0 },
            config.lo_fi_bit_depth,
            config.lo_fi_sample_rate_hz,
            config.lo_fi_mix,
            if config.lo_fi_vinyl_enabled { 1 } else { 0 },
            config.lo_fi_noise,
            if config.auto_fader_enabled { 1 } else { 0 },
            config.auto_fader_beats,
            config.auto_fader_depth_db,
            config.input_gain_db,
        )
    };
    if ok != 0 {
        Ok(())
    } else {
        Err("Não foi possível configurar os efeitos.".into())
    }
}

#[tauri::command]
fn configure_module_envelope(
    config: EnvelopeConfig,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    let ok = unsafe {
        hk_runtime_configure_envelope(
            engine.pointer(),
            config.module_index,
            config.attack_ms,
            config.hold_ms,
            config.decay_ms,
            config.release_ms,
            config.glide_ms,
            config.sustain_db,
        )
    };
    if ok != 0 {
        Ok(())
    } else {
        Err("Não foi possível configurar o envelope.".into())
    }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct SynthConfig {
    // Patch do Bronze Synth: 34 valores, na ordem do CatSynth::Patch.
    cat_patch: Vec<f32>,
    hold_ms: f32,
    #[serde(default)]
    options: i32,
}

#[tauri::command]
fn configure_synth(config: SynthConfig, state: State<'_, AppState>) -> Result<(), String> {
    if config.cat_patch.len() != 34 {
        return Err("Patch Bronze Synth inválido.".into());
    }
    let engine = state.engine.current()?;
    let ok = unsafe {
        hk_runtime_configure_synth(
            engine.pointer(), config.cat_patch.as_ptr(), config.cat_patch.len(), config.hold_ms, config.options,
        )
    };
    if ok != 0 { Ok(()) } else { Err("O motor não pôde aplicar o patch do Bronze Synth.".into()) }
}

#[tauri::command]
fn send_midi(
    input_slot: u8,
    status: u8,
    data1: u8,
    data2: u8,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    if unsafe { hk_runtime_send_midi(engine.pointer(), input_slot, status, data1, data2) } != 0 {
        Ok(())
    } else {
        Err("A fila MIDI está ocupada.".into())
    }
}

#[tauri::command]
fn set_tempo(bpm: f32, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    if unsafe { hk_runtime_set_tempo(engine.pointer(), bpm) } != 0 {
        Ok(())
    } else {
        Err("Não foi possível alterar o tempo.".into())
    }
}

#[tauri::command]
fn set_global_transpose(semitones: i32, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    if unsafe { hk_runtime_set_global_transpose(engine.pointer(), semitones) } != 0 {
        Ok(())
    } else {
        Err("Não foi possível alterar o transpose geral.".into())
    }
}

#[tauri::command]
fn set_metronome_output(channel_start: i32, channel_count: i32, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe { hk_runtime_set_metronome_output(engine.pointer(), channel_start.clamp(0, 31), channel_count) };
    Ok(())
}

#[tauri::command]
fn configure_metronome(
    enabled: bool,
    bpm: f32,
    volume: f32,
    click_sound: i32,
    accent_enabled: bool,
    double_time_enabled: bool,
    time_signature_numerator: i32,
    time_signature_denominator: i32,
    restart: bool,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe {
        hk_runtime_configure_metronome(
            engine.pointer(),
            enabled as i32,
            bpm.clamp(60.0, 300.0),
            volume.clamp(0.0, 1.0),
            click_sound.clamp(1, 5),
            accent_enabled as i32,
            double_time_enabled as i32,
            time_signature_numerator.clamp(1, 16),
            if (1..=16).contains(&time_signature_denominator) {
                time_signature_denominator
            } else { 4 },
            restart as i32,
        )
    };
    Ok(())
}

#[tauri::command]
fn set_output_gain(
    db: f32, enabled: bool, channel_start: i32, channel_count: i32,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe { hk_runtime_set_output_gain(
        engine.pointer(), db, enabled as i32, channel_start, channel_count) };
    Ok(())
}

#[tauri::command]
fn stop_all_notes(state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe { hk_runtime_stop_all_notes(engine.pointer()) };
    Ok(())
}

#[tauri::command]
fn set_blocked_notes(notes: Vec<BlockedNote>, learning: bool, state: State<'_, AppState>) {
    if let Ok(mut blocked) = state.blocked_notes.write() {
        blocked.notes = notes;
        blocked.learning = learning;
    }
}

#[tauri::command]
fn set_compatibility_mode(enabled: bool, state: State<'_, AppState>) {
    state.compatibility_mode.store(enabled, Ordering::Release);
    if let Ok(engine) = state.engine.current() {
        unsafe { hk_runtime_set_compatibility_mode(engine.pointer(), enabled as i32) };
    }
}

/// Modo Lite (Settings), como no Mac: o motor desliga o Organ e libera a memória das amostras.
#[tauri::command]
fn set_lite_mode(enabled: bool, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe { hk_runtime_set_lite_mode(engine.pointer(), enabled as i32) };
    Ok(())
}

#[tauri::command]
fn set_seamless_preset_switching(enabled: bool, state: State<'_, AppState>) -> Result<(), String> {
    let engine = state.engine.current()?;
    unsafe {
        hk_runtime_set_seamless_preset_switching(
            engine.pointer(),
            enabled as i32,
            soundfont_cache_budget_bytes(),
        )
    };
    Ok(())
}

// Um cache de SF2 retem bancos de amostras inteiros. Acima disto ele disputa
// RAM com o timbre que esta tocando, e e essa disputa que empurra as amostras
// em uso para o arquivo de paginacao - onde o callback de audio passa a
// esperar disco a cada nota.
fn soundfont_cache_budget_bytes() -> usize {
    const MIB: u64 = 1024 * 1024;
    let physical = memory::physical_bytes();
    if physical == 0 {
        return 0; // o motor aplica o proprio padrao conservador
    }
    (physical / 8).min(768 * MIB) as usize
}

// RAM do computador inteiro, como no app: usada e total, em bytes.
#[tauri::command]
fn memory_usage() -> Result<HashMap<&'static str, f64>, String> {
    let (total, available) = memory::status_bytes();
    if total == 0 {
        return Err("memoria indisponivel".into());
    }
    let used = total.saturating_sub(available);
    let mut result = HashMap::new();
    result.insert("usedBytes", used as f64);
    result.insert("limitBytes", total as f64);
    result.insert("percent", (used as f64 / total as f64) * 100.0);
    Ok(result)
}

// [0] pior bloco desde a ultima leitura, [1] media suavizada, [2] estouros.
// 1.0 significa que o callback consumiu o prazo inteiro do bloco.
#[tauri::command]
fn audio_load(state: State<'_, AppState>) -> Result<Vec<f32>, String> {
    let engine = state.engine.current()?;
    let mut load = vec![0.0; 3];
    unsafe { hk_runtime_audio_load(engine.pointer(), load.as_mut_ptr()) };
    Ok(load)
}

#[derive(Default)]
struct ProcessCpuSample {
    wall: Option<Instant>,
    cpu_seconds: f64,
}

static PROCESS_CPU_SAMPLE: OnceLock<Mutex<ProcessCpuSample>> = OnceLock::new();

// Percentual usado somente pelo processo Hook Keys, normalizado pela
// capacidade total dos processadores lógicos (mesma escala do Gerenciador de
// Tarefas). Não inclui os outros programas nem a CPU ociosa do computador.
#[tauri::command]
fn process_cpu_usage() -> Result<f64, String> {
    let cpu_seconds = process_cpu::seconds()
        .ok_or_else(|| "cpu do processo indisponivel".to_string())?;
    let now = Instant::now();
    let logical_cpus = std::thread::available_parallelism()
        .map(|count| count.get())
        .unwrap_or(1) as f64;
    let mut sample = PROCESS_CPU_SAMPLE
        .get_or_init(|| Mutex::new(ProcessCpuSample::default()))
        .lock()
        .map_err(|_| "medidor de cpu indisponivel".to_string())?;
    let percent = sample.wall.map(|previous_wall| {
        let wall_seconds = now.duration_since(previous_wall).as_secs_f64();
        let used_seconds = (cpu_seconds - sample.cpu_seconds).max(0.0);
        if wall_seconds > 0.0 {
            used_seconds / wall_seconds / logical_cpus * 100.0
        } else {
            0.0
        }
    }).unwrap_or(0.0);
    sample.wall = Some(now);
    sample.cpu_seconds = cpu_seconds;
    Ok(percent.clamp(0.0, 100.0))
}

#[cfg(windows)]
mod process_cpu {
    use std::ffi::c_void;

    #[repr(C)]
    #[derive(Default)]
    struct FileTime {
        low: u32,
        high: u32,
    }

    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn GetCurrentProcess() -> *mut c_void;
        fn GetProcessTimes(
            process: *mut c_void,
            creation: *mut FileTime,
            exit: *mut FileTime,
            kernel: *mut FileTime,
            user: *mut FileTime,
        ) -> i32;
    }

    fn ticks(value: &FileTime) -> u64 {
        (u64::from(value.high) << 32) | u64::from(value.low)
    }

    pub fn seconds() -> Option<f64> {
        let mut creation = FileTime::default();
        let mut exit = FileTime::default();
        let mut kernel = FileTime::default();
        let mut user = FileTime::default();
        let ok = unsafe {
            GetProcessTimes(
                GetCurrentProcess(), &mut creation, &mut exit, &mut kernel, &mut user,
            )
        };
        (ok != 0).then(|| (ticks(&kernel) + ticks(&user)) as f64 / 10_000_000.0)
    }
}

#[cfg(target_os = "macos")]
mod process_cpu {
    pub fn seconds() -> Option<f64> {
        let mut usage = unsafe { std::mem::zeroed::<libc::rusage>() };
        if unsafe { libc::getrusage(libc::RUSAGE_SELF, &mut usage) } != 0 {
            return None;
        }
        let timeval = |value: libc::timeval| {
            value.tv_sec as f64 + value.tv_usec as f64 / 1_000_000.0
        };
        Some(timeval(usage.ru_utime) + timeval(usage.ru_stime))
    }
}

#[cfg(not(any(windows, target_os = "macos")))]
mod process_cpu {
    pub fn seconds() -> Option<f64> { None }
}

#[tauri::command]
fn set_midi_inputs(
    device_ids: Vec<Option<String>>,
    app: AppHandle,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let mut connections = Vec::new();
    for (slot, selected_id) in device_ids.into_iter().take(3).enumerate() {
        let Some(selected_id) = selected_id.filter(|id| !id.is_empty()) else {
            continue;
        };
        let index = selected_id
            .strip_prefix("desktop-midi-")
            .and_then(|value| value.parse::<usize>().ok())
            .ok_or_else(|| "Entrada MIDI inválida.".to_string())?;
        let mut input = MidiInput::new(&format!("Bronze Keys MIDI {}", slot + 1))
            .map_err(|error| error.to_string())?;
        input.ignore(Ignore::None);
        let ports = input.ports();
        let port = ports
            .get(index)
            .ok_or_else(|| "A entrada MIDI não está mais conectada.".to_string())?;
        let hub = Arc::clone(&state.engine);
        let compatibility = Arc::clone(&state.compatibility_mode);
        let blocked_notes = Arc::clone(&state.blocked_notes);
        let drummer_router = Arc::clone(&state.drummer);
        let event_app = app.clone();
        let event_input_id = selected_id.clone();
        let connection = input
            .connect(
                port,
                "Bronze Keys",
                move |_, message, _| {
                    if message.len() < 2 {
                        return;
                    }
                    let status = message[0];
                    let data1 = message[1];
                    let data2 = message.get(2).copied().unwrap_or(0);
                    let message_type = status & 0xf0;
                    let blocked_compatibility_message = compatibility.load(Ordering::Acquire)
                        && (message_type == 0xc0
                            || (message_type == 0xb0
                                && matches!(data1, 0 | 6 | 7 | 10 | 16 | 32 | 91 | 100 | 101)));
                    let reserved_pad_note = (message_type == 0x80 || message_type == 0x90)
                        && (status & 0x0f) == 9;
                    // Modo Learn Note: a nota do preset só troca o preset (a interface recebe a cópia abaixo).
                    let blocked_note = blocked_notes
                        .read()
                        .map_or(false, |blocked| blocked.blocks(&event_input_id, status, data1, data2));
                    let engine = hub.current().ok();
                    if !blocked_compatibility_message && !reserved_pad_note && !blocked_note {
                        if let Some(engine) = engine.as_ref() {
                            unsafe {
                                hk_runtime_send_midi(
                                    engine.pointer(),
                                    slot as u8,
                                    status,
                                    data1,
                                    data2,
                                );
                            }
                        }
                    }
                    // Bronze Drummer: a batida sai já aqui, na thread do MIDI (qualquer canal, o 10 também).
                    if !blocked_note { drummer::route_midi(
                        &drummer_router,
                        &event_app,
                        engine.as_ref().map_or(std::ptr::null_mut(), |engine| engine.pointer()),
                        status,
                        data1,
                        data2,
                    ); }
                    if message_type == 0x80 || message_type == 0x90 {
                        let velocity = if message_type == 0x90 { data2 } else { 0 };
                        let _ = event_app.emit(
                            "midiNote",
                            MidiNoteEvent {
                                channel: (status & 0x0f) + 1,
                                input_id: event_input_id.clone(),
                                note_number: data1,
                                velocity,
                            },
                        );
                    } else if message_type == 0xb0 {
                        let _ = event_app.emit(
                            "midiControlChange",
                            MidiControlEvent {
                                channel: (status & 0x0f) + 1,
                                input_id: event_input_id.clone(),
                                controller: data1,
                                value: data2,
                            },
                        );
                    } else if message_type == 0xe0 {
                        let _ = event_app.emit(
                            "midiPitchBend",
                            MidiPitchBendEvent {
                                channel: (status & 0x0f) + 1,
                                input_id: event_input_id.clone(),
                                value: u16::from(data1 & 0x7f) | (u16::from(data2 & 0x7f) << 7),
                            },
                        );
                    }
                },
                (),
            )
            .map_err(|error| error.to_string())?;
        connections.push(connection);
    }
    *state
        .midi
        .lock()
        .map_err(|_| "Falha ao conectar MIDI.".to_string())? = connections;
    Ok(())
}

fn soundfont_directory(app: &AppHandle) -> Result<PathBuf, String> {
    let directory = app
        .path()
        .app_data_dir()
        .map_err(|error| error.to_string())?
        .join("SoundFonts");
    fs::create_dir_all(&directory).map_err(|error| error.to_string())?;
    Ok(directory)
}

// Um asset valido e exatamente asset-<64 digitos hexadecimais>.sf2, o mesmo
// nome que begin_sound_font_upload escreve e o unico que o motor chega a
// carregar. Qualquer outra coisa no diretorio e sobra.
fn is_sound_font_asset(name: &str) -> bool {
    let Some(rest) = name.strip_prefix("asset-") else {
        return false;
    };
    let Some(key) = rest.strip_suffix(".sf2") else {
        return false;
    };
    key.len() == 64 && key.bytes().all(|byte| byte.is_ascii_hexdigit())
}

// O esquema antigo gravava o timbre como module-N.sf2, e um download
// interrompido deixa um module-N.sf2.part para tras. Nenhum dos dois volta a
// ser lido, e cada um custa centenas de megabytes de disco. Roda na partida,
// antes de qualquer upload poder comecar.
fn remove_orphan_sound_fonts(app: &AppHandle) {
    let Ok(directory) = soundfont_directory(app) else {
        return;
    };
    let Ok(entries) = fs::read_dir(&directory) else {
        return;
    };
    for entry in entries.flatten() {
        if !entry.file_type().is_ok_and(|kind| kind.is_file()) {
            continue;
        }
        let name = entry.file_name();
        if name.to_str().is_some_and(is_sound_font_asset) {
            continue;
        }
        let _ = fs::remove_file(entry.path());
    }
}

// O slot 10 só guarda o arquivo (banco de presets em segundo plano): nunca vai para um módulo.
const BANK_STORAGE_SLOT: usize = 10;

#[tauri::command]
fn cancel_bank_upload(state: State<'_, AppState>) -> Result<(), String> {
    let upload = state
        .uploads
        .lock()
        .map_err(|_| "Falha no carregamento do timbre.".to_string())?
        .remove(&BANK_STORAGE_SLOT);
    if let Some(upload) = upload {
        drop(upload.file);
        let _ = fs::remove_file(upload.temporary);
    }
    Ok(())
}

#[tauri::command]
async fn begin_sound_font_upload(
    module_index: usize,
    asset_key: String,
    app: AppHandle,
    state: State<'_, AppState>,
) -> Result<HashMap<&'static str, bool>, String> {
    if module_index > BANK_STORAGE_SLOT {
        return Err("Módulo inválido.".into());
    }
    let directory = soundfont_directory(&app)?;
    if asset_key.len() != 64 || !asset_key.bytes().all(|byte| byte.is_ascii_hexdigit()) {
        return Err("Identificador de timbre inválido.".into());
    }
    let temporary = directory.join(format!("module-{module_index}.sf2.part"));
    let destination = directory.join(format!("asset-{asset_key}.sf2"));
    if destination.exists() && module_index == BANK_STORAGE_SLOT {
        return Ok(HashMap::from([("cached", true)]));
    }
    if destination.exists() {
        let engine = state.engine.current()?;
        let cached_path = destination.clone();
        let loaded = tauri::async_runtime::spawn_blocking(move || {
            let Ok(path) = CString::new(cached_path.to_string_lossy().as_bytes()) else { return false };
            unsafe { hk_runtime_load_soundfont(engine.pointer(), module_index, path.as_ptr()) != 0 }
        }).await.map_err(|error| error.to_string())?;
        if loaded { return Ok(HashMap::from([("cached", true)])); }
    }
    let file = File::create(&temporary).map_err(|error| error.to_string())?;
    state
        .uploads
        .lock()
        .map_err(|_| "Falha ao iniciar o timbre.".to_string())?
        .insert(
            module_index,
            UploadSession {
                file,
                temporary,
                destination,
            },
        );
    Ok(HashMap::from([("cached", false)]))
}

#[tauri::command]
fn append_sound_font_chunk(
    module_index: usize,
    base64: String,
    state: State<'_, AppState>,
) -> Result<(), String> {
    let bytes = BASE64.decode(base64).map_err(|error| error.to_string())?;
    let mut uploads = state
        .uploads
        .lock()
        .map_err(|_| "Falha no carregamento do timbre.".to_string())?;
    uploads
        .get_mut(&module_index)
        .ok_or_else(|| "Carregamento de timbre inválido.".to_string())?
        .file
        .write_all(&bytes)
        .map_err(|error| error.to_string())
}

#[tauri::command]
async fn finish_sound_font_upload(module_index: usize, state: State<'_, AppState>) -> Result<(), String> {
    let upload = state
        .uploads
        .lock()
        .map_err(|_| "Falha no carregamento do timbre.".to_string())?
        .remove(&module_index)
        .ok_or_else(|| "Nenhum timbre está sendo carregado.".to_string())?;
    drop(upload.file);
    if upload.destination.exists() {
        fs::remove_file(&upload.destination).map_err(|error| error.to_string())?;
    }
    fs::rename(&upload.temporary, &upload.destination).map_err(|error| error.to_string())?;
    if module_index == BANK_STORAGE_SLOT {
        return Ok(());
    }
    let path = CString::new(upload.destination.to_string_lossy().as_bytes())
        .map_err(|error| error.to_string())?;
    let engine = state.engine.current()?;
    tauri::async_runtime::spawn_blocking(move || {
        if unsafe { hk_runtime_load_soundfont(engine.pointer(), module_index, path.as_ptr()) } != 0 {
            Ok(())
        } else {
            Err("O arquivo SF2 não pôde ser carregado.".into())
        }
    }).await.map_err(|error| error.to_string())?
}

#[tauri::command]
fn confirm_app_close(app: AppHandle, state: State<'_, AppState>) {
    state.allow_close.store(true, Ordering::SeqCst);
    app.exit(0);
}

#[derive(Serialize)]
struct SaveBackupResult {
    saved: bool,
}

fn safe_backup_file_name(value: &str) -> String {
    let stem = value.trim().strip_suffix(".json").unwrap_or(value.trim());
    let stem: String = stem.chars().map(|character| match character {
        'a'..='z' | 'A'..='Z' | '0'..='9' | ' ' | '-' | '_' => character,
        _ => '-',
    }).collect();
    let stem = stem.trim_matches([' ', '-', '_']);
    format!("{}.json", if stem.is_empty() { "Bronze Keys Backup" } else { stem })
}

#[tauri::command]
async fn save_backup(file_name: String, content: String) -> Result<SaveBackupResult, String> {
    const MAX_BACKUP_BYTES: usize = 16 * 1024 * 1024;
    if content.is_empty() || content.len() > MAX_BACKUP_BYTES {
        return Err("O arquivo de backup é inválido ou muito grande.".into());
    }
    let file_name = safe_backup_file_name(&file_name);
    tauri::async_runtime::spawn_blocking(move || {
        let Some(path) = rfd::FileDialog::new()
            .add_filter("Backup Bronze Keys", &["json"])
            .set_file_name(&file_name)
            .save_file()
        else {
            return Ok(SaveBackupResult { saved: false });
        };
        fs::write(path, content.as_bytes()).map_err(|error| error.to_string())?;
        Ok(SaveBackupResult { saved: true })
    }).await.map_err(|error| error.to_string())?
}

// A thread de audio le amostras espalhadas por centenas de megabytes. Quando o
// Windows apara o working set do processo - e numa maquina de 8 GB ele apara -
// cada leitura vira falta de pagina resolvida em disco e o callback fica
// parado esperando I/O. O processo aparece com 0% de CPU enquanto o som corta.
#[cfg(windows)]
mod memory {
    use std::ffi::c_void;

    #[repr(C)]
    #[derive(Clone, Copy, Default)]
    struct Luid {
        low_part: u32,
        high_part: i32,
    }

    #[repr(C)]
    struct LuidAndAttributes {
        luid: Luid,
        attributes: u32,
    }

    #[repr(C)]
    struct TokenPrivileges {
        privilege_count: u32,
        privileges: [LuidAndAttributes; 1],
    }

    #[repr(C)]
    #[derive(Default)]
    struct MemoryStatusEx {
        length: u32,
        memory_load: u32,
        total_physical: u64,
        available_physical: u64,
        total_page_file: u64,
        available_page_file: u64,
        total_virtual: u64,
        available_virtual: u64,
        available_extended_virtual: u64,
    }

    unsafe extern "system" {
        fn GetCurrentProcess() -> *mut c_void;
        fn OpenProcessToken(process: *mut c_void, access: u32, token: *mut *mut c_void) -> i32;
        fn LookupPrivilegeValueW(system: *const u16, name: *const u16, luid: *mut Luid) -> i32;
        fn AdjustTokenPrivileges(
            token: *mut c_void,
            disable_all: i32,
            new_state: *const TokenPrivileges,
            buffer_length: u32,
            previous_state: *mut TokenPrivileges,
            return_length: *mut u32,
        ) -> i32;
        fn CloseHandle(object: *mut c_void) -> i32;
        fn SetProcessWorkingSetSizeEx(
            process: *mut c_void,
            minimum: usize,
            maximum: usize,
            flags: u32,
        ) -> i32;
        fn GlobalMemoryStatusEx(buffer: *mut MemoryStatusEx) -> i32;
    }

    const TOKEN_QUERY: u32 = 0x0008;
    const TOKEN_ADJUST_PRIVILEGES: u32 = 0x0020;
    const SE_PRIVILEGE_ENABLED: u32 = 0x0002;
    const QUOTA_LIMITS_HARDWS_MIN_ENABLE: u32 = 0x0001;

    pub fn physical_bytes() -> u64 {
        status_bytes().0
    }

    // (total, disponivel). Zero quando o Windows nao responde.
    pub fn status_bytes() -> (u64, u64) {
        let mut status = MemoryStatusEx {
            length: std::mem::size_of::<MemoryStatusEx>() as u32,
            ..Default::default()
        };
        if unsafe { GlobalMemoryStatusEx(&mut status) } == 0 {
            return (0, 0);
        }
        (status.total_physical, status.available_physical)
    }

    // SeIncreaseWorkingSetPrivilege ja pertence ao usuario comum; falta apenas
    // habilita-lo no token deste processo.
    fn enable_working_set_privilege() {
        let name: Vec<u16> = "SeIncreaseWorkingSetPrivilege"
            .encode_utf16()
            .chain(std::iter::once(0))
            .collect();
        unsafe {
            let mut token: *mut c_void = std::ptr::null_mut();
            if OpenProcessToken(
                GetCurrentProcess(),
                TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
                &mut token,
            ) == 0
            {
                return;
            }
            let mut luid = Luid::default();
            if LookupPrivilegeValueW(std::ptr::null(), name.as_ptr(), &mut luid) != 0 {
                let privileges = TokenPrivileges {
                    privilege_count: 1,
                    privileges: [LuidAndAttributes {
                        luid,
                        attributes: SE_PRIVILEGE_ENABLED,
                    }],
                };
                AdjustTokenPrivileges(
                    token,
                    0,
                    &privileges,
                    0,
                    std::ptr::null_mut(),
                    std::ptr::null_mut(),
                );
            }
            CloseHandle(token);
        }
    }

    // O minimo nao reserva nada: apenas impede o corte enquanto o processo
    // realmente usa a memoria. Por isso pode ser generoso sem tirar RAM de
    // quem esta ao lado.
    pub fn pin_working_set() {
        const GIB: u64 = 1024 * 1024 * 1024;
        let physical = physical_bytes();
        if physical == 0 {
            return;
        }
        let minimum = (physical / 100 * 35).min(3 * GIB / 2) as usize;
        let maximum = (physical / 100 * 60).min(3 * GIB) as usize;
        if minimum == 0 || maximum <= minimum {
            return;
        }
        enable_working_set_privilege();
        unsafe {
            let process = GetCurrentProcess();
            if SetProcessWorkingSetSizeEx(
                process,
                minimum,
                maximum,
                QUOTA_LIMITS_HARDWS_MIN_ENABLE,
            ) == 0
            {
                // Sem o privilegio o minimo vira apenas uma dica, que ja reduz
                // muito a frequencia do corte.
                SetProcessWorkingSetSizeEx(process, minimum, maximum, 0);
            }
        }
    }
}

// macOS: a RAM do topo como no app do Mac (ativa + presa + comprimida sobre a RAM
// instalada). physical_bytes continua 0 para o cache de SF2 seguir o padrão do motor.
#[cfg(target_os = "macos")]
mod memory {
    pub fn physical_bytes() -> u64 {
        0
    }
    fn installed_bytes() -> u64 {
        let mut size: u64 = 0;
        let mut length = std::mem::size_of::<u64>();
        let name = b"hw.memsize\0";
        let status = unsafe {
            libc::sysctlbyname(
                name.as_ptr() as *const libc::c_char,
                &mut size as *mut u64 as *mut libc::c_void,
                &mut length,
                std::ptr::null_mut(),
                0,
            )
        };
        if status == 0 { size } else { 0 }
    }
    #[allow(deprecated)]
    pub fn status_bytes() -> (u64, u64) {
        let total = installed_bytes();
        if total == 0 {
            return (0, 0);
        }
        unsafe {
            let mut stats: libc::vm_statistics64 = std::mem::zeroed();
            let mut count = (std::mem::size_of::<libc::vm_statistics64>()
                / std::mem::size_of::<libc::integer_t>()) as libc::mach_msg_type_number_t;
            let result = libc::host_statistics64(
                libc::mach_host_self(),
                libc::HOST_VM_INFO64,
                &mut stats as *mut libc::vm_statistics64 as libc::host_info64_t,
                &mut count,
            );
            if result != libc::KERN_SUCCESS {
                return (0, 0);
            }
            let page = libc::vm_page_size as u64;
            let used = (stats.active_count as u64 + stats.wire_count as u64 + stats.compressor_page_count as u64) * page;
            (total, total.saturating_sub(used.min(total)))
        }
    }
    pub fn pin_working_set() {}
}

#[cfg(all(not(windows), not(target_os = "macos")))]
mod memory {
    pub fn physical_bytes() -> u64 {
        0
    }
    pub fn status_bytes() -> (u64, u64) {
        (0, 0)
    }
    pub fn pin_working_set() {}
}

fn main() {
    memory::pin_working_set();
    tauri::Builder::default()
        .manage(AppState::default())
        .manage(desktop_io::DesktopIo::default())
        .setup(|app| {
            remove_orphan_sound_fonts(app.handle());
            // O Hook Keys é um instrumento, não uma página de navegador. No
            // Windows, desliga no próprio WebView2 os atalhos de localizar,
            // imprimir, recarregar, salvar página, DevTools etc. Atalhos de
            // edição de texto como Ctrl+C/Ctrl+V continuam disponíveis.
            #[cfg(windows)]
            if let Some(main_webview) = app.get_webview_window("main") {
                // Match the Mac window's outer 1128 x 673 logical-point frame,
                // subtracting the actual Windows border/title bar at this DPI.
                if let (Ok(outer), Ok(inner), Ok(scale)) = (
                    main_webview.outer_size(), main_webview.inner_size(), main_webview.scale_factor(),
                ) {
                    let border_width = outer.width.saturating_sub(inner.width) as f64 / scale;
                    let border_height = outer.height.saturating_sub(inner.height) as f64 / scale;
                    let _ = main_webview.set_size(tauri::LogicalSize::new(
                        1128.0 - border_width, 673.0 - border_height,
                    ));
                }
                let _ = main_webview.with_webview(|webview| unsafe {
                    use webview2_com::Microsoft::Web::WebView2::Win32::ICoreWebView2Settings3;
                    use windows::core::Interface;

                    if let Ok(core_webview) = webview.controller().CoreWebView2() {
                        if let Ok(settings) = core_webview.Settings() {
                            if let Ok(settings3) = settings.cast::<ICoreWebView2Settings3>() {
                                let _ = settings3.SetAreBrowserAcceleratorKeysEnabled(false);
                            }
                        }
                    }
                });
            }
            Ok(())
        })
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { api, .. } = event {
                let state = window.state::<AppState>();
                if !state.allow_close.load(Ordering::SeqCst) {
                    api.prevent_close();
                    let _ = window.emit("hook-keys://close-requested", ());
                }
            }
        })
        .invoke_handler(tauri::generate_handler![
            initialize,
            list_audio_output_devices,
            list_midi_devices,
            set_audio_output_device,
            set_midi_input_enabled,
            audio_output_status,
            module_meter_levels,
            set_pad_note,
            configure_pad_output,
            module_analysis,
            configure_module_pitch,
            configure_module_amp,
            configure_module_velocity_inputs,
            configure_module_noise,
            eq_spectrum,
            audio_load,
            process_cpu_usage,
            memory_usage,
            set_midi_inputs,
            configure_module,
            set_module_gain,
            configure_module_effects,
            configure_module_envelope,
            configure_module_modulation,
            configure_glide,
            configure_velocity_limits,
            configure_trance_gate,
            begin_preset_transition,
            commit_preset_transition,
            configure_synth,
            voice::set_vocoder,
            voice::remove_vocoder,
            voice::vocoder_levels,
            voice::list_audio_input_devices,
            voice::request_voice_input,
            voice::open_voice_input_settings,
            voice::set_voice_capture,
            voice::set_voice_isolation,
            configure_organ,
            send_midi,
            set_tempo,
            set_global_transpose,
            configure_metronome,
            set_metronome_output,
            set_output_gain,
            set_compatibility_mode,
            set_blocked_notes,
            set_seamless_preset_switching,
            set_lite_mode,
            stop_all_notes,
            begin_sound_font_upload,
            cancel_bank_upload,
            append_sound_font_chunk,
            finish_sound_font_upload,
            clone_sound_font,
            unload_sound_font,
            save_backup,
            confirm_app_close,
            desktop_io::download_catalog_sound,
            desktop_io::fetch_catalog_loop,
            desktop_io::cancel_catalog_download,
            desktop_io::existing_catalog_sounds,
            desktop_io::remove_catalog_sound,
            desktop_io::load_catalog_sound,
            desktop_io::set_preset_bank_assets,
            desktop_io::begin_track_upload,
            desktop_io::append_track_chunk,
            desktop_io::finish_track_upload,
            desktop_io::delete_track_file,
            desktop_io::load_track,
            desktop_io::control_track,
            desktop_io::track_status,
            desktop_io::configure_track_output,
            desktop_io::start_recording,
            desktop_io::stop_recording,
            desktop_io::recording_status,
            desktop_io::delete_recording,
            desktop_io::export_recording,
            desktop_io::read_recording_chunk,
            desktop_io::begin_video_save,
            desktop_io::write_video_chunk,
            desktop_io::finish_video_save,
            desktop_io::discard_video_save,
            desktop_io::begin_backup_zip,
            desktop_io::append_backup_zip,
            desktop_io::finish_backup_zip,
            drummer::drummer_realtime,
            drummer::drummer_sync,
            drummer::drummer_mix,
            drummer::drummer_trigger,
            drummer::drummer_peaks,
            drummer::drummer_eq_spectrum,
            drummer::drummer_pack_missing,
            drummer::drummer_pack_download,
            drummer::drummer_pack_cancel,
            drummer::drummer_image,
        ])
        .run(tauri::generate_context!())
        .expect("erro ao iniciar Bronze Keys");
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cleanup_keeps_only_checksum_named_sound_fonts() {
        let key = "a".repeat(64);
        assert!(is_sound_font_asset(&format!("asset-{key}.sf2")));
        assert!(!is_sound_font_asset("module-0.sf2"));
        assert!(!is_sound_font_asset("module-5.sf2.part"));
        assert!(!is_sound_font_asset(&format!("asset-{key}.sf2.part")));
        assert!(!is_sound_font_asset(&format!("asset-{}.sf2", "a".repeat(63))));
        assert!(!is_sound_font_asset(&format!("asset-{}.sf2", "z".repeat(64))));
        assert!(!is_sound_font_asset("asset-.sf2"));
    }

    #[test]
    fn backup_file_name_cannot_escape_the_native_save_dialog() {
        assert_eq!(safe_backup_file_name("Bronze Keys Backup 2026-09-14.json"), "Bronze Keys Backup 2026-09-14.json");
        assert_eq!(safe_backup_file_name("../segredo.json"), "segredo.json");
        assert_eq!(safe_backup_file_name("<>:.json"), "Bronze Keys Backup.json");
    }

    #[test]
    fn diagnostic_real_sf2_six_note_chord() {
        let Ok(soundfont) = std::env::var("HOOK_KEYS_DIAGNOSTIC_SF2") else { return };
        let engine = NativeRuntime::new(48_000.0, 512).expect("runtime");
        let path = CString::new(soundfont).expect("path");
        let loading_started = std::time::Instant::now();
        assert_ne!(unsafe { hk_runtime_load_soundfont(engine.pointer(), 0, path.as_ptr()) }, 0);
        let loading_elapsed = loading_started.elapsed();
        assert_ne!(unsafe {
            hk_runtime_configure_module(
                engine.pointer(), 0, 1, 0, 0, 127, 0, 1, 1, 0.0, 0, 0, 0, 0, 0, 64,
                127, 127, 127, 127, 127, 0, 0, 0, 0, 2, 0, 1,
            )
        }, 0);
        for note in [48, 52, 55, 60, 64, 67] {
            assert_ne!(unsafe { hk_runtime_send_midi(engine.pointer(), 0, 0x90, note, 127) }, 0);
        }
        let mut output = vec![0.0_f32; 512 * 2];
        let mut maximum_callback = std::time::Duration::ZERO;
        let render_started = std::time::Instant::now();
        let mut peak = 0.0_f32;
        for _ in 0..200 {
            let callback_started = std::time::Instant::now();
            unsafe { hk_runtime_render(engine.pointer(), output.as_mut_ptr(), 512, 2) };
            maximum_callback = maximum_callback.max(callback_started.elapsed());
            peak = output.iter().fold(peak, |value, sample| value.max(sample.abs()));
        }
        println!(
            "SF2_DIAGNOSTIC loading={loading_elapsed:?} render_200={:?} max_callback={maximum_callback:?} peak={peak}",
            render_started.elapsed(),
        );
        assert!(output.iter().all(|sample| sample.is_finite()));
    }

    #[test]
    fn shared_engine_loads_sf2_and_renders_audio() {
        let engine = NativeRuntime::new(48_000.0, 512).expect("runtime");
        let soundfont = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
            .join("../native-engine/third_party/TinySoundFont/examples/florestan-subset.sf2");
        let path = CString::new(soundfont.to_string_lossy().as_bytes()).expect("path");
        assert_ne!(
            unsafe { hk_runtime_load_soundfont(engine.pointer(), 0, path.as_ptr()) },
            0
        );
        assert_ne!(
            unsafe {
                hk_runtime_configure_module(
                    engine.pointer(),
                    0,
                    1,
                    0,
                    0,
                    127,
                    0,
                    1,
                    1,
                    0.0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    64,
                    0,
                    8,
                    32,
                    72,
                    127,
                    0,
                    0,
                    0,
                    2,
                    2,
                    0,
                    1,
                )
            },
            0
        );
        assert_ne!(
            unsafe { hk_runtime_send_midi(engine.pointer(), 0, 0x90, 60, 110) },
            0
        );
        let mut output = vec![0.0_f32; 4096 * 4];
        unsafe { hk_runtime_render(engine.pointer(), output.as_mut_ptr(), 4096, 4) };
        assert!(output
            .chunks_exact(4)
            .all(|frame| frame[0] == 0.0 && frame[1] == 0.0));
        assert!(output
            .chunks_exact(4)
            .any(|frame| frame[2].abs() > 0.00001 || frame[3].abs() > 0.00001));
    }

    #[test]
    fn bundled_pad_one_plays_c3_through_its_own_bus() {
        let engine = NativeRuntime::new(48_000.0, 512).expect("runtime");
        let soundfont = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
            .join("../native-engine/assets/pads/pads-1.sf2");
        let path = CString::new(soundfont.to_string_lossy().as_bytes()).expect("path");
        assert_ne!(unsafe { hk_runtime_load_pad_bank(engine.pointer(), 0, path.as_ptr()) }, 0);
        unsafe { hk_runtime_set_pad_output(engine.pointer(), 0.0, 1, 0, 2, 20.0, 20_000.0) };
        assert_ne!(unsafe { hk_runtime_set_pad_note(engine.pointer(), 0, 60, 1, 127) }, 0);
        // Os pads são lidos aos poucos do disco: renderiza em blocos, no ritmo do tempo real, até soar.
        let mut output = vec![0.0_f32; 512 * 2];
        let mut heard = false;
        let mut all_finite = true;
        for _ in 0..600 {
            unsafe { hk_runtime_render(engine.pointer(), output.as_mut_ptr(), 512, 2) };
            all_finite &= output.iter().all(|sample| sample.is_finite());
            if output.iter().any(|sample| sample.abs() > 0.00001) { heard = true; break; }
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
        assert!(all_finite);
        assert!(heard, "Pad 1 C3 deve produzir áudio");
        let mut peaks = [0.0_f32; 28];
        unsafe { hk_runtime_module_peaks(engine.pointer(), peaks.as_mut_ptr()) };
        assert!(peaks[22] > 0.0 || peaks[23] > 0.0, "medidor dos Pads deve receber o sinal");
    }

    #[test]
    fn bundled_pad_two_plays_c3_through_its_own_bus() {
        let engine = NativeRuntime::new(48_000.0, 512).expect("runtime");
        let soundfont = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
            .join("../native-engine/assets/pads/pads-2.sf2");
        let path = CString::new(soundfont.to_string_lossy().as_bytes()).expect("path");
        assert_ne!(unsafe { hk_runtime_load_pad_bank(engine.pointer(), 1, path.as_ptr()) }, 0);
        unsafe { hk_runtime_set_pad_output(engine.pointer(), 0.0, 1, 0, 2, 20.0, 20_000.0) };
        assert_ne!(unsafe { hk_runtime_set_pad_note(engine.pointer(), 1, 60, 1, 127) }, 0);
        // Os pads são lidos aos poucos do disco: renderiza em blocos, no ritmo do tempo real, até soar.
        let mut output = vec![0.0_f32; 512 * 2];
        let mut heard = false;
        let mut all_finite = true;
        for _ in 0..600 {
            unsafe { hk_runtime_render(engine.pointer(), output.as_mut_ptr(), 512, 2) };
            all_finite &= output.iter().all(|sample| sample.is_finite());
            if output.iter().any(|sample| sample.abs() > 0.00001) { heard = true; break; }
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
        assert!(all_finite);
        assert!(heard, "Pad 2 C3 deve produzir áudio");
        let mut peaks = [0.0_f32; 28];
        unsafe { hk_runtime_module_peaks(engine.pointer(), peaks.as_mut_ptr()) };
        assert!(peaks[22] > 0.0 || peaks[23] > 0.0, "medidor dos Pads deve receber o sinal");
    }

    #[test]
    fn metronome_renders_through_the_shared_output() {
        let engine = NativeRuntime::new(48_000.0, 512).expect("runtime");
        unsafe {
            hk_runtime_configure_metronome(engine.pointer(), 1, 120.0, 1.0, 1, 1, 0, 4, 4, 0);
        }
        let mut output = vec![0.0_f32; 2048 * 2];
        unsafe { hk_runtime_render(engine.pointer(), output.as_mut_ptr(), 2048, 2) };
        assert!(output.iter().any(|sample| sample.abs() > 0.00001));

        unsafe {
            hk_runtime_configure_metronome(engine.pointer(), 1, 120.0, 1.0, 5, 0, 0, 4, 4, 1);
        }
        let mut sampled_click = vec![0.0_f32; 16_384 * 2];
        unsafe { hk_runtime_render(engine.pointer(), sampled_click.as_mut_ptr(), 16_384, 2) };
        assert!(sampled_click.iter().any(|sample| sample.abs() > 0.00001),
            "Click 5.mp3 converted to PCM must render through the native metronome");
    }
}
