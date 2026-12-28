import { Capacitor, registerPlugin, type PluginListenerHandle } from '@capacitor/core';
import type { NativeTrackAction, NativeTrackBridge, NativeTrackStatus } from '../../features/tracks/NativeTrackPlayer';

export interface BlockedMidiNote { inputId: string | null; channel: number; note: number; }

export interface NativeMidiDevice {
  id: string;
  name: string;
}

export interface NativeAudioOutputDevice {
  id: string;
  name: string;
  channels: number;
}

export interface NativeAudioOutputStatus {
  outputChannels?: number;
  ready: boolean;
  failed: boolean;
  error?: string;
}

export interface NativeModuleConfig {
  moduleIndex: number;
  enabled: boolean;
  inputSlot: number;
  lowNote: number;
  highNote: number;
  octave: number;
  sustain: boolean;
  modulation: boolean;
  gmDrumHiHatChoke: boolean;
  drumZeroReleaseMask0: number;
  drumZeroReleaseMask1: number;
  drumZeroReleaseMask2: number;
  drumZeroReleaseMask3: number;
  volumeDb: number;
  polyphony: number;
  velocityCurve0: number;
  velocityCurve1: number;
  velocityCurve2: number;
  velocityCurve3: number;
  velocityCurve4: number;
  // No Sens: toda nota soa no ganho pleno da wave, ignorando o velocity da
  // tecla. É retroativo no motor — muda o ganho de notas já soando na hora.
  noVelocitySensitivity: boolean;
  // Mono: uma nota nova substitui a que estiver soando; soltar volta pra
  // tecla anterior ainda presa. Legato: só a primeira nota depois do
  // silêncio reinicia o envelope.
  mono: boolean;
  legato: boolean;
  outputChannelStart: number;
  outputChannelCount: 1 | 2;
  // Soma L+R e envia a mesma soma a cada canal da rota do módulo.
  outputDualMono: boolean;
  // BEND do módulo (segurar o MOD): desligado, o módulo ignora a roda de pitch.
  pitchBend?: boolean;
}

export interface NativeModuleEffectsConfig {
  moduleIndex: number;
  cutoffHz: number;
  cutoffVelocity0: number;
  cutoffVelocity1: number;
  cutoffVelocity2: number;
  cutoffVelocity3: number;
  cutoffVelocity4: number;
  // 0 Lowpass 2, 1 Lowpass 4, 2 Highpass 2, 3 Highpass 4.
  cutoffFilterType: number;
  cutoffEnvelopeEnabled: boolean;
  cutoffEnvelopeAttackMs: number;
  cutoffEnvelopeDecayMs: number;
  cutoffEnvelopeSustain: number;
  cutoffEnvelopeReleaseMs: number;
  cutoffEnvelopeDepthOctaves: number;
  eqTypes: number[];
  eqFrequencies: number[];
  eqGains: number[];
  eqQualities: number[];
  eqCutStages: number[];
  compressorThresholdDb: number;
  compressorRatio: number;
  compressorAttackMs: number;
  compressorReleaseMs: number;
  compressorGainDb: number;
  compressorMix: number;
  delaySync: boolean;
  delayMs: number;
  delayBeatMultiplier: number;
  delayFeedback: number;
  delayMix: number;
  reverbDecay: number;
  reverbDampen: number;
  reverbMod: number;
  // Low Cut do sinal do reverb em Hz (20 = desligado).
  reverbLowCut: number;
  reverbSize: number;
  reverbMix: number;
  // 0 Room 1, 1 Room 2, 2 Hall 1, 3 Hall 2, 4 Shimmer.
  reverbImpulse: number;
  rotaryEnabled: boolean;
  rotarySpeed: number;
  rotarySlowHz: number;
  rotaryFastHz: number;
  rotaryRampSeconds: number;
  rotaryDepth: number;
  rotaryMix: number;
  rotaryModulationEnabled: boolean;
  rotaryCabinetEnabled: boolean;
  chorusEnabled: boolean;
  chorusRateHz: number;
  chorusDepth: number;
  chorusMix: number;
  // Wah, Phaser e Amp: valores 0..1, exceto Rate (Hz) e Level (dB).
  wahEnabled: boolean;
  wahRateHz: number;
  wahDepth: number;
  wahResonance: number;
  wahEnvelope: number;
  wahMix: number;
  phaserEnabled: boolean;
  phaserRateHz: number;
  phaserDepth: number;
  phaserFeedback: number;
  phaserMix: number;
  ampEnabled: boolean;
  ampDrive: number;
  ampTone: number;
  ampLevelDb: number;
  ampMix: number;
  loFiEnabled: boolean;
  loFiBitDepth: number;
  loFiSampleRateHz: number;
  loFiMix: number;
  loFiVinylEnabled: boolean;
  loFiNoise: number;
  autoFaderEnabled: boolean;
  // Duração da volta completa em semínimas, derivada do compasso global.
  autoFaderBeats: number;
  autoFaderDepthDb: number;
  // Gain de entrada do módulo, antes dos processadores.
  inputGainDb: number;
  // Limiter/Clipper logo depois do Gain, teto fixo em -0.1 dBFS.
  gainLimiterEnabled: boolean;
}

// Tuner (-12..+12 st, fino), Trs (-12..+12 st) e Low Cut (20 Hz = Off).
export interface NativeModulePitchConfig {
  moduleIndex: number;
  tuning: number;
  transpose: number;
  lowCutHz: number;
}

/** Pedal Noise (ao pisar no sustain) e Release Noise (a cada note off), em dB. */
export interface NativeModuleNoiseConfig {
  moduleIndex: number;
  pedal: boolean;
  pedalDb: number;
  release: boolean;
  releaseDb: number;
  /** Felt: o feltro do martelo, amostra fixa do app tocada com cada tecla. */
  felt: boolean;
  feltDb: number;
  /** Mesma tecla de novo: 0 empilha; 1 (Organ) não soa nada se o pedal segura a nota; 2 (Grand/Upright/Especiales) a anterior para e a nova soa. */
  sameKeyMode: number;
  /** Re-pedaling: o pedal pisado prende a nota que ainda cai no release (só módulos normais). */
  rePedaling: boolean;
}

// Amp: % do amplificador que segue o velocity (0..100) e a curva dele.
export interface NativeModuleAmpConfig {
  moduleIndex: number;
  depth: number;
  curve: number[];
}

/** Pontos livres: as cinco posições de entrada (0..127) da curva de velocity e da curva do Amp. */
export interface NativeModuleVelocityInputsConfig {
  moduleIndex: number;
  velocity: number[];
  amp: number[];
}

export interface NativeModuleEnvelopeConfig {
  moduleIndex: number;
  attackMs: number;
  holdMs: number;
  decayMs: number;
  releaseMs: number;
  glideMs: number;
  // 0 dB segura o som cheio depois do Decay.
  sustainDb: number;
}

export interface NativeVelocityLimitsConfig {
  moduleIndex: number;
  ignoreAbove: number;
  ceiling: number;
  oscillator1Limit: number;
  oscillator2Limit: number;
  oscillator3Limit: number;
  /** Piso do Limite Velocity: a tecla mais fraca que isto não toca. 0 = sem piso. */
  ignoreBelow?: number;
}

export interface NativePickedAudioFile {
  path: string;
  name: string;
  size: number;
}

export interface NativeGlideConfig {
  moduleIndex: number;
  portamento: boolean;
  velocityGateEnabled: boolean;
  velocityGateInverted: boolean;
  velocityThreshold: number;
}

export interface NativeModuleModulationConfig {
  moduleIndex: number;
  // 0 User, 1 LFO de pitch, 2 Tremolo, 3 Pan.
  mode: number;
  rateHz: number;
  intensity: number;
}

export interface NativeTranceGateConfig {
  moduleIndex: number;
  enabled: boolean;
  steps: number;
  length: number;
  beatMultiplier: number;
  // Tamanho do compasso em semínimas; zero desliga o reset por compasso.
  measureBeats: number;
  gate: number;
  depth: number;
  attackMs: number;
  releaseMs: number;
  swing: number;
}

export interface NativeSynthConfig {
  catPatch: number[];
  holdMs: number;
  /** Bits 0–2 desligam OSC 1–3; bit 3 liga o Glide Auto (CatSynthSettings::options). */
  options?: number;
}

export interface NativeOrganConfig {
  drawbars: number[];
  /** Bronze B3: os nove drawbars do Lower (o segundo manual); sem eles, todos fechados. */
  lowerDrawbars?: number[];
  /** Dispositivo de cada manual (Map Keyboard): -2 = o do módulo, -1 = todos, 0..2 = MIDI 1 a 3. */
  upperInput?: number;
  lowerInput?: number;
}

export interface NativeMetronomeConfig {
  enabled: boolean;
  bpm: number;
  volume: number;
  clickSound: 1 | 2 | 3 | 4 | 5;
  accentEnabled: boolean;
  doubleTimeEnabled: boolean;
  timeSignatureNumerator: number;
  timeSignatureDenominator: number;
  restart?: boolean;
}

interface NativeMidiNoteEvent {
  channel: number;
  inputId: string;
  noteNumber: number;
  velocity: number;
}

interface NativeMidiControlChangeEvent {
  channel: number;
  inputId: string;
  controller: number;
  value: number;
}

interface NativeMidiProgramChangeEvent {
  channel: number;
  inputId: string;
  program: number;
}

interface NativeMidiPitchBendEvent {
  channel: number;
  inputId: string;
  value: number;
}

// Junta as mensagens MIDI que chegam entre dois quadros da tela. Um controle que
// só muda de valor fica com o último; quem cruza o meio (64) continua separado,
// para nenhum aperto de botão ou pedal se perder. Notas e Program Change entregam
// antes o que estava guardado, para manter a ordem (pedal antes da nota, banco
// antes do programa).
type QueuedMidiEvent =
  | { kind: 'control'; detail: NativeMidiControlChangeEvent }
  | { kind: 'pitch'; detail: NativeMidiPitchBendEvent };
const queuedMidiEvents: QueuedMidiEvent[] = [];
let queuedMidiFrame = 0;

function flushQueuedMidi(): void {
  if (queuedMidiFrame) {
    cancelAnimationFrame(queuedMidiFrame);
    queuedMidiFrame = 0;
  }
  const batch = queuedMidiEvents.splice(0);
  for (const event of batch) {
    window.dispatchEvent(new CustomEvent(
      event.kind === 'control' ? 'hookkeys:native-midi-control-change' : 'hookkeys:native-midi-pitch-bend',
      { detail: event.detail },
    ));
  }
}

function queueMidi(event: QueuedMidiEvent): void {
  for (let i = queuedMidiEvents.length - 1; i >= 0; i -= 1) {
    const old = queuedMidiEvents[i];
    if (!old) continue;
    if (old.kind !== event.kind || old.detail.inputId !== event.detail.inputId || old.detail.channel !== event.detail.channel) continue;
    if (event.kind === 'pitch') {
      queuedMidiEvents[i] = event;
      return;
    }
    const previous = old.detail as NativeMidiControlChangeEvent;
    if (previous.controller !== event.detail.controller) continue;
    if ((previous.value >= 64) === (event.detail.value >= 64)) {
      queuedMidiEvents[i] = event;
      return;
    }
    break;
  }
  queuedMidiEvents.push(event);
  if (!queuedMidiFrame) queuedMidiFrame = requestAnimationFrame(() => {
    queuedMidiFrame = 0;
    flushQueuedMidi();
  });
}

/** Entrada do microfone do CAM no Android: o microfone do aparelho ou a entrada da placa de áudio. */
export interface NativeMicInput {
  id: 'device' | 'external';
  name: string;
  builtIn: boolean;
}

/** Entrada de áudio (voz do Vocoder). O id não muda quando a placa é religada. */
export interface NativeAudioInputDevice {
  id: string;
  name: string;
  channels: number;
}

/** Vocoder de um módulo, já com o patch do Bronze Synth que ele usa como onda (se for o caso). */
export interface NativeVocoderConfig {
  moduleIndex: number;
  bands: number;
  carrier: number;
  catPatch: number[];
  holdMs: number;
  options: number;
  voice: number;
  formant: number;
  attack: number;
  release: number;
  consonants: number;
  mix: number;
  gate: number;
  ensemble: number;
}

interface HookKeysNativePlugin {
  listAudioInputDevices(): Promise<{ devices: NativeAudioInputDevice[] }>;
  requestVoiceInput(options: { prompt: boolean }): Promise<{ granted: boolean }>;
  openAppSettings(): Promise<void>;
  setVoiceCapture(options: { enabled: boolean; deviceId: string; channel: number }): Promise<void>;
  setVoiceIsolation(options: { enabled: boolean }): Promise<void>;
  setVocoder(options: NativeVocoderConfig): Promise<void>;
  removeVocoder(options: { moduleIndex: number }): Promise<void>;
  vocoderLevels(options: { moduleIndex: number }): Promise<{ values: number[] }>;
  setMidiInputEnabled(options: { enabled: boolean }): Promise<void>;
  initialize(options: { bufferSize: number; sampleRate: number }): Promise<{ ready: boolean }>;
  discoverBluetoothMidi(): Promise<void>;
  listMidiDevices(): Promise<{ devices: NativeMidiDevice[] }>;
  listAudioOutputDevices(): Promise<{ devices: NativeAudioOutputDevice[] }>;
  setAudioOutputDevice(options: {
    deviceId: string;
    channels: number;
    bufferSize: number;
    sampleRate: number;
    preserveEngine?: boolean;
  }): Promise<void>;
  audioOutputStatus(): Promise<NativeAudioOutputStatus>;
  memoryUsage(): Promise<{ percent: number; usedBytes: number; limitBytes: number }>;
  lockOrientation(options: { mode: 'landscape' | 'portrait' | 'free' | 'locked' }): Promise<void>;
  prepareMicCapture(): Promise<{ granted: boolean; inputs: NativeMicInput[] }>;
  startMicCapture(options: { external: boolean }): Promise<void>;
  stopMicCapture(): Promise<{ path?: string; startedAt?: number }>;
  displayCutoutSide(): Promise<{ side: 'left' | 'right' | 'top' | 'none' }>;
  moduleMeterLevels(): Promise<{ levels: number[] }>;
  eqSpectrum(options: { moduleIndex: number }): Promise<{ packed: string }>;
  moduleAnalysis(options: { moduleIndex: number }): Promise<{ values: number[] }>;
  setMidiInputs(options: { deviceIds: Array<string | null> }): Promise<void>;
  configureModule(options: NativeModuleConfig): Promise<void>;
  beginPresetTransition(): Promise<void>;
  commitPresetTransition(): Promise<void>;
  setModuleGain(options: { moduleIndex: number; db: number }): Promise<void>;
  configureModuleEffects(options: NativeModuleEffectsConfig): Promise<void>;
  configureTranceGate(options: NativeTranceGateConfig): Promise<void>;
  configureModuleEnvelope(options: NativeModuleEnvelopeConfig): Promise<void>;
  configureModulePitch(options: NativeModulePitchConfig): Promise<void>;
  configureModuleNoise(options: NativeModuleNoiseConfig): Promise<void>;
  configureModuleAmp(options: NativeModuleAmpConfig): Promise<void>;
  configureModuleVelocityInputs(options: NativeModuleVelocityInputsConfig): Promise<void>;
  configureModuleModulation(options: NativeModuleModulationConfig): Promise<void>;
  configureGlide(options: NativeGlideConfig): Promise<void>;
  configureVelocityLimits(options: NativeVelocityLimitsConfig): Promise<void>;
  configureSynth(options: NativeSynthConfig): Promise<void>;
  configureOrgan(options: NativeOrganConfig): Promise<void>;
  sendMidi(options: { inputSlot: number; status: number; data1: number; data2: number }): Promise<void>;
  setPadNote(options: { bankIndex: number; note: number; enabled: boolean; velocity: number }): Promise<void>;
  configurePadOutput(options: {
    db: number;
    enabled: boolean;
    channelStart: number;
    channelCount: number;
    lowCutHz: number;
    highCutHz: number;
  }): Promise<void>;
  setTempo(options: { bpm: number }): Promise<void>;
  setGlobalTranspose(options: { semitones: number }): Promise<void>;
  configureMetronome(options: NativeMetronomeConfig): Promise<void>;
  setMetronomeOutput(options: { channelStart: number; channelCount: number }): Promise<void>;
  setOutputGain(options: { db: number; enabled: boolean; channelStart: number; channelCount: number }): Promise<void>;
  setCompatibilityMode(options: { enabled: boolean }): Promise<void>;
  setBlockedNotes(options: { notes: BlockedMidiNote[]; learning: boolean }): Promise<void>;
  setLiteMode(options: { enabled: boolean }): Promise<void>;
  setSeamlessPresetSwitching(options: { enabled: boolean }): Promise<void>;
  stopAllNotes(): Promise<void>;
  performHaptic(options: { strength: 'light' | 'medium' }): Promise<void>;
  setPresetBankAssets(options: { keys: string[]; usesOrgan: boolean }): Promise<{ missing: string[] }>;
  cancelBankUpload(): Promise<void>;
  downloadCatalogSound(options: { transferId: string; key: string; url: string }):
    Promise<{ byteSize: number; sha256: string }>;
  cancelCatalogDownload(options: { transferId: string }): Promise<void>;
  fetchCatalogLoop(options: { url: string }): Promise<{ data: string }>;
  existingCatalogSounds(options: { keys: string[] }): Promise<{ keys: string[] }>;
  removeCatalogSound(options: { key: string }): Promise<void>;
  loadCatalogSound(options: { moduleIndex: number; key: string }): Promise<void>;
  addListener(eventName: 'catalogDownloadProgress',
    listener: (event: { transferId: string; received: number; total: number }) => void): Promise<PluginListenerHandle>;
  beginSoundFontUpload(options: { moduleIndex: number; assetKey: string }): Promise<{ cached: boolean }>;
  appendSoundFontChunk(options: { moduleIndex: number; base64: string }): Promise<void>;
  finishSoundFontUpload(options: { moduleIndex: number }): Promise<void>;
  cloneSoundFont(options: { sourceModuleIndex: number; targetModuleIndex: number }): Promise<void>;
  unloadSoundFont(options: { moduleIndex: number }): Promise<void>;
  beginBackupZip(options?: { fileName?: string }): Promise<{ token?: string }>;
  appendBackupZip(options: { token: string; base64: string }): Promise<void>;
  finishBackupZip(options: { token: string }): Promise<void>;
  saveBackup(options: { fileName: string; content: string }): Promise<{ saved: boolean }>;
  pickAudioFiles(): Promise<{ files: NativePickedAudioFile[] }>;
  releasePickedAudioFile(options: { path: string }): Promise<void>;
  adoptPickedAudioFile(options: { path: string; key: string; extension: string }): Promise<void>;
  deleteTrackFile(options: { key: string; extension: string }): Promise<void>;
  beginTrackUpload(options: { key: string; extension: string; size: number }): Promise<{ cached: boolean }>;
  appendTrackChunk(options: { key: string; base64: string }): Promise<void>;
  finishTrackUpload(options: { key: string }): Promise<void>;
  loadTrack(options: { sourceId: number; key: string; extension: string }): Promise<{ durationSeconds: number }>;
  startRecording(options: { sources: number }): Promise<{ id: string }>;
  stopRecording(): Promise<{ id: string | null; seconds: number; size: number }>;
  recordingStatus(): Promise<{ recording: boolean }>;
  deleteRecording(options: { id: string }): Promise<void>;
  exportRecording(options: { id: string; format: 'wav' | 'mp3'; fileName: string }): Promise<{ saved: boolean }>;
  readRecordingChunk(options: { id: string; offset: number; length: number }): Promise<{ base64: string; size: number }>;
  beginVideoSave(): Promise<void>;
  writeVideoChunk(options: { base64: string; position: number }): Promise<void>;
  finishVideoSave(options: { fileName: string }): Promise<{ saved: boolean }>;
  discardVideoSave(): Promise<void>;
  controlTrack(options: {
    sourceId: number;
    action: NativeTrackAction;
    seconds?: number;
    loop?: boolean;
    playbackRate?: number;
    syncMetronome?: boolean;
  }): Promise<void>;
  trackStatus(): Promise<NativeTrackStatus>;
  configureTrackOutput(options: { channelStart: number; channelCount: number; db: number; enabled: boolean }): Promise<void>;
  addListener(eventName: 'midiNote', listener: (event: NativeMidiNoteEvent) => void): Promise<PluginListenerHandle>;
  addListener(
    eventName: 'midiControlChange',
    listener: (event: NativeMidiControlChangeEvent) => void,
  ): Promise<PluginListenerHandle>;
  addListener(eventName: 'midiDevicesChanged', listener: () => void): Promise<PluginListenerHandle>;
  addListener(eventName: 'micInputsChanged', listener: () => void): Promise<PluginListenerHandle>;
  addListener(eventName: 'midiProgramChange', listener: (event: NativeMidiProgramChangeEvent) => void): Promise<PluginListenerHandle>;
  addListener(eventName: 'midiPitchBend', listener: (event: NativeMidiPitchBendEvent) => void): Promise<PluginListenerHandle>;
}

const plugin = registerPlugin<HookKeysNativePlugin>('HookKeysNative');
const SOUNDFONT_CHUNK_BYTES = 4 * 1024 * 1024;

class HookKeysNativeBridge {
  private initializePromise: Promise<boolean> | null = null;
  private initialized = false;
  /** Motor de áudio já criado (o Bronze Drummer manda o estado dele quando isto vira true). */
  get engineInitialized(): boolean { return this.initialized; }
  private lastInitializationError: unknown = null;
  private listenersPromise: Promise<void> | null = null;
  private readonly moduleConfigKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly tranceGateKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly moduleEffectsKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly moduleEnvelopeKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly modulePitchKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly moduleNoiseKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly moduleAmpKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly moduleVelocityInputKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly moduleModulationKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly glideKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly velocityLimitKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private readonly vocoderKeys: (string | null)[] = Array.from({ length: 10 }, () => null);
  private lastVoiceCaptureKey: string | null = null;
  private lastVoiceIsolation: boolean | null = null;
  private lastSynthKey: string | null = null;
  private lastOrganKey: string | null = null;
  private lastTempo: number | null = null;
  private lastGlobalTranspose: number | null = null;
  private lastMetronomeKey: string | null = null;
  private lastMetronomeOutputKey: string | null = null;
  private lastTrackOutputKey: string | null = null;
  private lastOutputGainKey: string | null = null;
  private lastCompatibilityMode: boolean | null = null;
  private lastSeamlessPresetSwitching: boolean | null = null;
  private lastAudioDeviceKey: string | null = null;

  isAvailable(): boolean {
    return Capacitor.isNativePlatform() || this.tauriInvoke() !== null;
  }

  initialize(bufferSize = 256, sampleRate = 48_000): Promise<boolean> {
    if (!this.isAvailable()) return Promise.resolve(false);
    if (!this.initializePromise) {
      this.initializePromise = this.call<{ ready: boolean }>(
        'initialize', { bufferSize, sampleRate }, () => plugin.initialize({ bufferSize, sampleRate }),
      )
        .then(({ ready }) => {
          // initialize já abre a saída padrão com dois canais. Registrar essa
          // rota evita destruir e recriar o stream imediatamente durante o
          // boot — em Android, iOS e drivers exclusivos do desktop essa
          // segunda abertura podia deixar o motor sem uma saída ativa.
          if (ready && this.lastAudioDeviceKey === null) {
            this.lastAudioDeviceKey = `:2:${bufferSize}:${sampleRate}`;
          }
          if (!ready) this.initializePromise = null;
          this.initialized = ready;
          if (ready) this.lastInitializationError = null;
          // Motor novo: quem guarda estado nele (o Bronze Drummer) manda tudo de novo.
          if (ready) window.dispatchEvent(new Event('hookkeys:native-engine-ready'));
          return ready;
        })
        .catch((error) => {
          // Uma saída de áudio pode estar temporariamente ocupada durante o
          // boot. Não memorize a falha: a próxima nota/alteração pode tentar
          // iniciar o motor novamente.
          this.lastInitializationError = error;
          this.initialized = false;
          this.initializePromise = null;
          return false;
        });
      void this.attachEventForwarders();
    }
    return this.initializePromise;
  }

  async discoverBluetoothMidi(): Promise<void> {
    await plugin.discoverBluetoothMidi();
  }

  async listMidiDevices(): Promise<NativeMidiDevice[]> {
    if (!this.isAvailable()) return [];
    await this.attachEventForwarders().catch(() => undefined);
    const result = await this.call<{ devices: NativeMidiDevice[] } | NativeMidiDevice[]>(
      'list_midi_devices', {}, () => plugin.listMidiDevices(),
    );
    const devices = Array.isArray(result) ? result : result.devices;
    return Array.isArray(devices) ? devices : [];
  }

  async listAudioOutputDevices(): Promise<NativeAudioOutputDevice[]> {
    if (!await this.initialize()) return [];
    const result = await this.call<{ devices: NativeAudioOutputDevice[] } | NativeAudioOutputDevice[]>(
      'list_audio_output_devices', {}, () => plugin.listAudioOutputDevices(),
    );
    const devices = Array.isArray(result) ? result : result.devices;
    return Array.isArray(devices) ? devices : [];
  }

  async setAudioOutputDevice(
    deviceId: string,
    channels: number,
    bufferSize: number,
    sampleRate: number,
    preserveEngine = false,
  ): Promise<boolean> {
    if (!await this.initialize(bufferSize, sampleRate)) return false;
    const key = `${deviceId}:${channels}:${bufferSize}:${sampleRate}`;
    if (key === this.lastAudioDeviceKey) return false;
    // Trocar somente o buffer mantém o mesmo motor e os SF2 já decodificados.
    // Uma mudança real de dispositivo/canais continua invalidando todos os
    // caches porque pode também alterar a taxa de amostragem.
    if (!preserveEngine) this.resetSynchronizationCache();
    try {
      await this.call('set_audio_output_device', { deviceId, channels, bufferSize, sampleRate, preserveEngine }, () => (
        plugin.setAudioOutputDevice({ deviceId, channels, bufferSize, sampleRate, preserveEngine })
      ));
      this.lastAudioDeviceKey = key;
      this.initialized = true;
      this.initializePromise = null;
      if (!preserveEngine) window.dispatchEvent(new Event('hookkeys:native-engine-ready'));
      return true;
    } catch (error) {
      this.lastAudioDeviceKey = null;
      this.initialized = false;
      this.initializePromise = null;
      throw error;
    }
  }

  async audioOutputStatus(): Promise<NativeAudioOutputStatus> {
    if (!this.isAvailable()) return { ready: false, failed: false };
    try {
      const result = await this.call<Partial<NativeAudioOutputStatus>>(
        'audio_output_status', {}, () => plugin.audioOutputStatus(),
      );
      const failed = result.failed === true;
      this.initialized = result.ready === true && !failed;
      return {
        ready: result.ready === true && !failed,
        outputChannels: result.outputChannels && result.outputChannels > 0 ? result.outputChannels : undefined,
        failed,
        error: typeof result.error === 'string' && result.error.trim() ? result.error.trim() : undefined,
      };
    } catch {
      // A ponte não responder também significa que não existe uma saída
      // confiável para receber Synth, SF2 e metrônomo.
      return { ready: false, failed: true };
    }
  }

  // RAM usada no aparelho inteiro, em % da RAM instalada. No desktop vem do
  // Windows; no navegador, null.
  async memoryUsage(): Promise<{ percent: number; usedBytes: number; limitBytes: number } | null> {
    const invoke = this.tauriInvoke();
    if (invoke) {
      const result = await invoke('memory_usage').catch(() => null) as
        { percent?: unknown; usedBytes?: unknown; limitBytes?: unknown } | null;
      const percent = Number(result?.percent);
      if (!Number.isFinite(percent)) return null;
      return {
        percent,
        usedBytes: Number(result?.usedBytes) || 0,
        limitBytes: Number(result?.limitBytes) || 0,
      };
    }
    if (!Capacitor.isNativePlatform()) return null;
    try {
      const result = await plugin.memoryUsage();
      return Number.isFinite(result.percent) ? result : null;
    } catch {
      return null;
    }
  }

  // Paisagem dos dois lados (iOS e Android). Devolve false quando o binário
  // nativo ainda não tem o método, para o chamador usar o plugin de orientação.
  async lockOrientation(mode: 'landscape' | 'portrait' | 'free' | 'locked'): Promise<boolean> {
    if (!Capacitor.isNativePlatform() || this.tauriInvoke()) return false;
    try {
      await plugin.lockOrientation({ mode });
      return true;
    } catch {
      return false;
    }
  }

  /** Microfone do CAM pelo Android (escolhe a entrada; o navegador interno não escolhe). null fora do Android. */
  get nativeMicCapture(): boolean {
    return Capacitor.getPlatform() === 'android' && !this.tauriInvoke();
  }

  async prepareMicCapture(): Promise<{ granted: boolean; inputs: NativeMicInput[] } | null> {
    if (!this.nativeMicCapture) return null;
    try {
      const result = await plugin.prepareMicCapture();
      return { granted: result.granted === true, inputs: Array.isArray(result.inputs) ? result.inputs : [] };
    } catch {
      return null;
    }
  }

  async startMicCapture(external: boolean): Promise<boolean> {
    if (!this.nativeMicCapture) return false;
    try {
      await plugin.startMicCapture({ external });
      return true;
    } catch {
      return false;
    }
  }

  /** Arquivo WAV do microfone (para ler pelo WebView) e a hora do primeiro quadro (relógio de parede, ms). */
  async stopMicCapture(): Promise<{ url: string; startedAt: number } | null> {
    if (!this.nativeMicCapture) return null;
    try {
      const result = await plugin.stopMicCapture();
      if (!result.path || typeof result.startedAt !== 'number') return null;
      return { url: Capacitor.convertFileSrc(`file://${result.path}`), startedAt: result.startedAt };
    } catch {
      return null;
    }
  }

  onMicInputsChanged(listener: () => void): () => void {
    if (!this.nativeMicCapture) return () => {};
    const handle = plugin.addListener('micInputsChanged', listener);
    return () => { void handle.then((value) => value.remove()).catch(() => {}); };
  }

  async displayCutoutSide(): Promise<'left' | 'right' | 'top' | null> {
    if (!Capacitor.isNativePlatform() || this.tauriInvoke()) return null;
    try {
      const result = await plugin.displayCutoutSide();
      return result.side === 'left' || result.side === 'right' || result.side === 'top'
        ? result.side
        : null;
    } catch {
      return null;
    }
  }

  async audioOutputFailed(): Promise<boolean> {
    return !(await this.audioOutputStatus()).ready;
  }

  async moduleMeterLevels(): Promise<number[]> {
    if (!this.isAvailable()) return [];
    const result = await this.call<number[] | { levels: number[] }>(
      'module_meter_levels', {}, () => plugin.moduleMeterLevels(),
    );
    const levels = Array.isArray(result) ? result : result.levels;
    // 0..15: oito módulos; 16..17: soma dos módulos; 18..19: Playlist;
    // 20..21: Click; 22..23: Pads; 24..27: módulos 9 e 10 (só no desktop).
    return Array.from({ length: 28 }, (_, index) => {
      const value = levels?.[index];
      return typeof value === 'number' && Number.isFinite(value) ? Math.max(0, value) : 0;
    });
  }

  async eqSpectrum(moduleIndex: number): Promise<number[] | Float32Array> {
    if (!this.isAvailable()) return [];
    const result = await this.call<number[] | { packed: string }>(
      'eq_spectrum', { moduleIndex }, () => plugin.eqSpectrum({ moduleIndex }),
    );
    if (Array.isArray(result)) return result;
    const bytes = Uint8Array.from(atob(result.packed), char => char.charCodeAt(0));
    return new Float32Array(bytes.buffer);
  }

  async moduleAnalysis(moduleIndex: number): Promise<number[]> {
    if (!this.isAvailable() || !Number.isInteger(moduleIndex) || moduleIndex < 0 || moduleIndex >= 10) return [];
    const result = await this.call<number[] | { values: number[] }>(
      'module_analysis', { moduleIndex }, () => plugin.moduleAnalysis({ moduleIndex }),
    );
    const values = Array.isArray(result) ? result : result.values;
    return Array.from({ length: 2 }, (_, index) => {
      const value = values?.[index];
      return typeof value === 'number' && Number.isFinite(value) ? Math.max(0, value) : 0;
    });
  }

  // Custo real do callback de audio contra o prazo do bloco: [0] pior bloco,
  // [1] media suavizada, [2] estouros. So o desktop mede; nas plataformas
  // moveis o comando nao existe e o medidor nao aparece.
  async audioLoad(): Promise<{ peak: number; smoothed: number; overruns: number } | null> {
    const invoke = this.tauriInvoke();
    if (!invoke) return null;
    // O medidor nao pode derrubar o laco que atualiza os VUs dos modulos.
    const result = await invoke('audio_load').catch(() => null) as unknown;
    if (!Array.isArray(result)) return null;
    const at = (index: number) => {
      const entry = result[index];
      return typeof entry === 'number' && Number.isFinite(entry) ? Math.max(0, entry) : 0;
    };
    return { peak: at(0), smoothed: at(1), overruns: at(2) };
  }

  // CPU apenas do processo Hook Keys no desktop, sem misturar o consumo dos
  // demais aplicativos ou o percentual global do computador.
  async processCpuUsage(): Promise<number | null> {
    const invoke = this.tauriInvoke();
    if (!invoke) return null;
    const result = Number(await invoke('process_cpu_usage').catch(() => Number.NaN));
    return Number.isFinite(result) ? Math.min(100, Math.max(0, result)) : null;
  }

  async recoverDefaultAudioOutput(bufferSize: number, sampleRate = 48_000): Promise<boolean> {
    // Força uma abertura real mesmo que a rota padrão continue com a mesma
    // chave. Isso recupera stream interrompido e troca de placa/fone.
    this.lastAudioDeviceKey = null;
    // initialize() registra a chave padrão quando consegue reabrir uma sessão
    // que falhou no boot. Limpe novamente depois dele para que o passo seguinte
    // não confunda "inicializou" com "a recuperação forçada já foi feita".
    if (!await this.initialize(bufferSize, sampleRate)) return false;
    this.lastAudioDeviceKey = null;
    return this.setAudioOutputDevice('', 2, bufferSize, sampleRate);
  }

  async recoverAudioOutput(
    deviceId: string,
    channels: number,
    bufferSize: number,
    sampleRate = 48_000,
  ): Promise<boolean> {
    if (!this.isAvailable()) return false;
    // A WebView móvel pode ativar a própria sessão ao iniciar um FX e parar o
    // stream nativo sem mudar a rota. Nesse caso a chave continua igual, então
    // a recuperação precisa atravessar a ponte mesmo sem alteração de aparelho.
    const key = `${deviceId}:${channels}:${bufferSize}:${sampleRate}`;
    this.lastAudioDeviceKey = null;
    try {
      await this.call(
        'set_audio_output_device',
        { deviceId, channels, bufferSize, sampleRate, preserveEngine: true },
        () => plugin.setAudioOutputDevice({ deviceId, channels, bufferSize, sampleRate, preserveEngine: true }),
      );
      this.lastAudioDeviceKey = key;
      this.initialized = true;
      this.initializePromise = null;
      return true;
    } catch (error) {
      this.initialized = false;
      this.initializePromise = null;
      this.lastInitializationError = error;
      return false;
    }
  }

  initializationErrorMessage(): string | null {
    return errorMessage(this.lastInitializationError);
  }

  async setMidiInputs(deviceIds: readonly (string | null)[]): Promise<void> {
    if (!this.isAvailable()) return;
    await this.attachEventForwarders().catch(() => undefined);
    const normalized = [...deviceIds].slice(0, 3);
    await this.call('set_midi_inputs', { deviceIds: normalized }, () => plugin.setMidiInputs({ deviceIds: normalized }));
  }

  sendMidi(inputSlot: number, status: number, data1: number, data2: number): Promise<void> {
    const send = () => this.call('send_midi', { inputSlot, status, data1, data2 }, () => (
      plugin.sendMidi({ inputSlot, status, data1, data2 })
    ));
    // Com o motor confirmado, entre na ponte durante o próprio evento de
    // toque. Até um await de Promise resolvida deixa a nota atrás de uma
    // pintura/layout já pendente no WebView.
    if (this.initialized) return send();
    return this.initialize().then((ready) => ready ? send() : undefined);
  }

  setPadNote(bankIndex: number, note: number, enabled: boolean, velocity = 127): Promise<void> {
    const options = {
      bankIndex: Math.min(1, Math.max(0, Math.round(bankIndex))),
      note: Math.min(71, Math.max(60, Math.round(note))),
      enabled,
      velocity: Math.min(127, Math.max(1, Math.round(velocity))),
    };
    const send = () => this.call('set_pad_note', options, () => plugin.setPadNote(options));
    if (this.initialized) return send();
    return this.initialize().then((ready) => ready ? send() : undefined);
  }

  async configurePadOutput(
    channelStart: number,
    channelCount: 1 | 2,
    db: number,
    enabled: boolean,
    lowCutHz: number,
    highCutHz: number,
  ): Promise<void> {
    if (!await this.initialize()) return;
    const options = { channelStart, channelCount, db, enabled, lowCutHz, highCutHz };
    await this.call('configure_pad_output', options, () => plugin.configurePadOutput(options));
  }

  async beginPresetTransition(): Promise<void> {
    if (!await this.initialize()) return;
    await this.call('begin_preset_transition', {}, () => plugin.beginPresetTransition());
    // The fresh layer needs ALL settings, including values equal to the old
    // preset. Keep file/upload caches and the running audio device intact.
    this.resetSynchronizationCache();
  }

  async commitPresetTransition(): Promise<void> {
    await this.call('commit_preset_transition', {}, () => plugin.commitPresetTransition());
  }

  async configureModule(config: NativeModuleConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.moduleConfigKeys[config.moduleIndex] === key) return;
    await this.call('configure_module', { config }, () => plugin.configureModule(config));
    this.moduleConfigKeys[config.moduleIndex] = key;
  }

  async setModuleGain(moduleIndex: number, db: number): Promise<void> {
    if (!await this.initialize()) return;
    const safeDb = Number.isFinite(db) ? Math.min(6, Math.max(-90, db)) : 0;
    await this.call('set_module_gain', { moduleIndex, db: safeDb }, () => (
      plugin.setModuleGain({ moduleIndex, db: safeDb })
    ));
  }

  async configureTranceGate(config: NativeTranceGateConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.tranceGateKeys[config.moduleIndex] === key) return;
    await this.call('configure_trance_gate', { config }, () => plugin.configureTranceGate(config));
    this.tranceGateKeys[config.moduleIndex] = key;
  }

  async configureModuleEffects(config: NativeModuleEffectsConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.moduleEffectsKeys[config.moduleIndex] === key) return;
    await this.call('configure_module_effects', { config }, () => plugin.configureModuleEffects(config));
    this.moduleEffectsKeys[config.moduleIndex] = key;
  }

  async configureModuleEnvelope(config: NativeModuleEnvelopeConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.moduleEnvelopeKeys[config.moduleIndex] === key) return;
    await this.call('configure_module_envelope', { config }, () => plugin.configureModuleEnvelope(config));
    this.moduleEnvelopeKeys[config.moduleIndex] = key;
  }

  async configureModulePitch(config: NativeModulePitchConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.modulePitchKeys[config.moduleIndex] === key) return;
    await this.call('configure_module_pitch', { config }, () => plugin.configureModulePitch(config));
    this.modulePitchKeys[config.moduleIndex] = key;
  }

  async configureModuleNoise(config: NativeModuleNoiseConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.moduleNoiseKeys[config.moduleIndex] === key) return;
    await this.call('configure_module_noise', { config }, () => plugin.configureModuleNoise(config));
    this.moduleNoiseKeys[config.moduleIndex] = key;
  }

  async configureModuleAmp(config: NativeModuleAmpConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.moduleAmpKeys[config.moduleIndex] === key) return;
    await this.call('configure_module_amp', { config }, () => plugin.configureModuleAmp(config));
    this.moduleAmpKeys[config.moduleIndex] = key;
  }

  async configureModuleVelocityInputs(config: NativeModuleVelocityInputsConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.moduleVelocityInputKeys[config.moduleIndex] === key) return;
    await this.call('configure_module_velocity_inputs', { config }, () => plugin.configureModuleVelocityInputs(config));
    this.moduleVelocityInputKeys[config.moduleIndex] = key;
  }

  async configureVelocityLimits(config: NativeVelocityLimitsConfig): Promise<void> {
    if (!await this.initialize()) return;
    if (!Number.isInteger(config.moduleIndex) || config.moduleIndex < 0 || config.moduleIndex >= 10) return;
    const limit = (value: number) => Number.isFinite(value) ? Math.round(Math.min(127, Math.max(0, value))) : 127;
    const normalized: NativeVelocityLimitsConfig = {
      moduleIndex: config.moduleIndex,
      ignoreAbove: limit(config.ignoreAbove),
      ceiling: limit(config.ceiling),
      oscillator1Limit: limit(config.oscillator1Limit),
      oscillator2Limit: limit(config.oscillator2Limit),
      oscillator3Limit: limit(config.oscillator3Limit),
      ignoreBelow: Math.min(limit(config.ignoreAbove), Number.isFinite(config.ignoreBelow) ? limit(config.ignoreBelow ?? 0) : 0),
    };
    const key = JSON.stringify(normalized);
    if (this.velocityLimitKeys[config.moduleIndex] === key) return;
    await this.call('configure_velocity_limits', { config: normalized }, () => plugin.configureVelocityLimits(normalized));
    this.velocityLimitKeys[config.moduleIndex] = key;
  }

  async configureGlide(config: NativeGlideConfig): Promise<void> {
    if (!await this.initialize()) return;
    if (!Number.isInteger(config.moduleIndex) || config.moduleIndex < 0 || config.moduleIndex >= 10) return;
    const normalized: NativeGlideConfig = {
      moduleIndex: config.moduleIndex,
      portamento: config.portamento === true,
      velocityGateEnabled: config.velocityGateEnabled === true,
      velocityGateInverted: config.velocityGateInverted === true,
      velocityThreshold: Number.isFinite(config.velocityThreshold)
        ? Math.round(Math.min(127, Math.max(0, config.velocityThreshold))) : 64,
    };
    const key = JSON.stringify(normalized);
    if (this.glideKeys[config.moduleIndex] === key) return;
    await this.call('configure_glide', { config: normalized }, () => plugin.configureGlide(normalized));
    this.glideKeys[config.moduleIndex] = key;
  }

  async configureModuleModulation(config: NativeModuleModulationConfig): Promise<void> {
    if (!await this.initialize()) return;
    if (!Number.isInteger(config.moduleIndex) || config.moduleIndex < 0 || config.moduleIndex >= 10) return;
    const normalized = {
      moduleIndex: config.moduleIndex,
      mode: Number.isInteger(config.mode) ? Math.min(4, Math.max(0, config.mode)) : 1,
      rateHz: Number.isFinite(config.rateHz) ? Math.min(20, Math.max(0.1, config.rateHz)) : 6.85,
      intensity: Number.isFinite(config.intensity) ? Math.min(1, Math.max(0, config.intensity)) : 1,
    };
    const key = JSON.stringify(normalized);
    if (this.moduleModulationKeys[config.moduleIndex] === key) return;
    await this.call('configure_module_modulation', { config: normalized }, () => (
      plugin.configureModuleModulation(normalized)
    ));
    this.moduleModulationKeys[config.moduleIndex] = key;
  }

  async configureSynth(config: NativeSynthConfig): Promise<void> {
    if (!await this.initialize()) return;
    const key = JSON.stringify(config);
    if (this.lastSynthKey === key) return;
    await this.call('configure_synth', { config }, () => plugin.configureSynth(config));
    this.lastSynthKey = key;
  }

  // ---- Vocoder ----------------------------------------------------------------

  /** Vocoder do módulo; null tira. Só o que mudou vai ao motor. */
  async setVocoder(moduleIndex: number, config: NativeVocoderConfig | null): Promise<void> {
    if (!await this.initialize()) return;
    const key = config ? JSON.stringify(config) : '';
    if (this.vocoderKeys[moduleIndex] === key) return;
    if (config) await this.call('set_vocoder', { config }, () => plugin.setVocoder(config));
    else await this.call('remove_vocoder', { moduleIndex }, () => plugin.removeVocoder({ moduleIndex }));
    this.vocoderKeys[moduleIndex] = key;
  }

  /** Voz, Gate aberto (1/0) e as bandas; vazio sem Vocoder no módulo. */
  async vocoderLevels(moduleIndex: number): Promise<number[]> {
    if (!this.isAvailable()) return [];
    const result = await this.call<number[] | { values: number[] }>(
      'vocoder_levels', { moduleIndex }, () => plugin.vocoderLevels({ moduleIndex }),
    );
    return Array.isArray(result) ? result : result.values;
  }

  async listAudioInputDevices(): Promise<NativeAudioInputDevice[]> {
    if (!this.isAvailable()) return [];
    const result = await this.call<NativeAudioInputDevice[] | { devices: NativeAudioInputDevice[] }>(
      'list_audio_input_devices', {}, () => plugin.listAudioInputDevices(),
    );
    const devices = Array.isArray(result) ? result : result.devices;
    return Array.isArray(devices) ? devices : [];
  }

  /** Permissão do microfone. `prompt` false só confere, sem perguntar. */
  async requestVoiceInput(prompt: boolean): Promise<boolean> {
    if (!this.isAvailable()) return false;
    const result = await this.call<{ granted: boolean }>(
      'request_voice_input', { prompt }, () => plugin.requestVoiceInput({ prompt }),
    );
    return result.granted === true;
  }

  async openVoiceInputSettings(): Promise<void> {
    await this.call('open_voice_input_settings', {}, () => plugin.openAppSettings());
  }

  async setVoiceCapture(enabled: boolean, deviceId: string, channel: number): Promise<void> {
    if (!await this.initialize()) return;
    const options = { enabled, deviceId, channel };
    const key = JSON.stringify(options);
    if (this.lastVoiceCaptureKey === key) return;
    await this.call('set_voice_capture', options, () => plugin.setVoiceCapture(options));
    this.lastVoiceCaptureKey = key;
  }

  async setVoiceIsolation(enabled: boolean): Promise<void> {
    if (!await this.initialize() || this.lastVoiceIsolation === enabled) return;
    await this.call('set_voice_isolation', { enabled }, () => plugin.setVoiceIsolation({ enabled }));
    this.lastVoiceIsolation = enabled;
  }

  async configureOrgan(config: NativeOrganConfig): Promise<void> {
    if (!await this.initialize()) return;
    const bars = (values: readonly number[] | undefined) => Array.from({ length: 9 }, (_, index) => (
      Math.min(8, Math.max(0, Math.round(Number(values?.[index]) || 0)))
    ));
    const input = (value: number | undefined) => (
      Number.isInteger(value) && value! >= -1 && value! <= 2 ? value! : -2
    );
    const normalized = {
      drawbars: bars(config.drawbars),
      lowerDrawbars: bars(config.lowerDrawbars),
      upperInput: input(config.upperInput),
      lowerInput: input(config.lowerInput),
    };
    const key = JSON.stringify(normalized);
    if (key === this.lastOrganKey) return;
    await this.call('configure_organ', normalized, () => plugin.configureOrgan(normalized));
    this.lastOrganKey = key;
  }

  async setTempo(bpm: number): Promise<void> {
    if (!await this.initialize()) return;
    if (this.lastTempo === bpm) return;
    await this.call('set_tempo', { bpm }, () => plugin.setTempo({ bpm }));
    this.lastTempo = bpm;
  }

  async setGlobalTranspose(semitones: number): Promise<void> {
    if (!await this.initialize()) return;
    if (this.lastGlobalTranspose === semitones) return;
    await this.call('set_global_transpose', { semitones }, () => plugin.setGlobalTranspose({ semitones }));
    this.lastGlobalTranspose = semitones;
  }

  async configureMetronome(config: NativeMetronomeConfig): Promise<void> {
    if (!await this.initialize()) return;
    const normalized: NativeMetronomeConfig = {
      enabled: Boolean(config.enabled),
      bpm: Math.min(300, Math.max(60, Math.round(config.bpm * 2) / 2)),
      volume: Math.min(10 ** (12 / 20), Math.max(0, config.volume)),
      clickSound: Math.min(5, Math.max(1, Math.round(config.clickSound))) as 1 | 2 | 3 | 4 | 5,
      accentEnabled: Boolean(config.accentEnabled),
      doubleTimeEnabled: Boolean(config.doubleTimeEnabled),
      timeSignatureNumerator: Math.min(16, Math.max(1, Math.round(config.timeSignatureNumerator))),
      timeSignatureDenominator: Math.round(config.timeSignatureDenominator) >= 1 && Math.round(config.timeSignatureDenominator) <= 16
        ? Math.round(config.timeSignatureDenominator) : 4,
      restart: Boolean(config.restart),
    };
    const key = JSON.stringify(normalized);
    if (!normalized.restart && key === this.lastMetronomeKey) return;
    await this.call('configure_metronome', { ...normalized }, () => plugin.configureMetronome(normalized));
    this.lastMetronomeKey = JSON.stringify({ ...normalized, restart: false });
  }

  async setMetronomeOutput(channelStart: number, channelCount: 1 | 2): Promise<void> {
    if (!await this.initialize()) return;
    const options = { channelStart: Math.min(31, Math.max(0, Math.round(channelStart))), channelCount };
    const key = JSON.stringify(options);
    if (key === this.lastMetronomeOutputKey) return;
    await this.call('set_metronome_output', options, () => plugin.setMetronomeOutput(options));
    this.lastMetronomeOutputKey = key;
  }

  async setOutputGain(db: number, enabled: boolean, channelStart: number, channelCount: 1 | 2): Promise<void> {
    if (!await this.initialize()) return;
    const options = {
      db, enabled,
      channelStart: Math.min(31, Math.max(0, Math.round(channelStart))),
      channelCount,
    };
    const key = JSON.stringify(options);
    if (this.lastOutputGainKey === key) return;
    await this.call('set_output_gain', options, () => plugin.setOutputGain(options));
    this.lastOutputGainKey = key;
  }

  async setCompatibilityMode(enabled: boolean): Promise<void> {
    if (!await this.initialize()) return;
    if (this.lastCompatibilityMode === enabled) return;
    await this.call('set_compatibility_mode', { enabled }, () => plugin.setCompatibilityMode({ enabled }));
    this.lastCompatibilityMode = enabled;
  }

  /** Modo Learn Note: Note On que não chega ao motor nem ao Bronze Drummer (entrada nula = qualquer;
   * canal 0 = qualquer). Com learning ligado, nenhum Note On fora do canal 10 chega ao motor. */
  async setBlockedNotes(notes: BlockedMidiNote[], learning: boolean): Promise<void> {
    if (!await this.initialize()) return;
    await this.call('set_blocked_notes', { notes, learning }, () => plugin.setBlockedNotes({ notes, learning }));
  }

  async setLiteMode(enabled: boolean): Promise<void> {
    if (Capacitor.getPlatform() === 'android' && this.isAvailable()) { await plugin.setLiteMode({ enabled }); return; }
    // Desktop (Windows/Mac antigo): o mesmo motor, pelo comando do Tauri.
    const invoke = this.tauriInvoke();
    if (invoke && await this.initialize()) await invoke('set_lite_mode', { enabled });
  }

  async setSeamlessPresetSwitching(enabled: boolean): Promise<void> {
    if (!await this.initialize()) return;
    if (this.lastSeamlessPresetSwitching === enabled) return;
    await this.call('set_seamless_preset_switching', { enabled }, () => (
      plugin.setSeamlessPresetSwitching({ enabled })
    ));
    this.lastSeamlessPresetSwitching = enabled;
  }

  async stopAllNotes(): Promise<void> {
    if (!this.isAvailable()) return;
    await this.call('stop_all_notes', {}, () => plugin.stopAllNotes());
  }

  async setMidiInputEnabled(enabled: boolean): Promise<void> {
    if (!this.isAvailable()) return;
    await this.call('set_midi_input_enabled', { enabled }, () => plugin.setMidiInputEnabled({ enabled }));
  }

  async performHaptic(strength: 'light' | 'medium'): Promise<boolean> {
    if (!this.isAvailable()) return false;
    try {
      await plugin.performHaptic({ strength });
      return true;
    } catch {
      return false;
    }
  }

  async loadCatalogSound(moduleIndex: number, key: string, cancelled: () => boolean): Promise<void> {
    if (!await this.initialize()) throw new Error('native_engine_unavailable');
    if (cancelled()) throw new DOMException('Seleção substituída', 'AbortError');
    await this.call('load_catalog_sound', { moduleIndex, key }, () => plugin.loadCatalogSound({ moduleIndex, key }));
  }

  async soundFontAssetKey(file: Blob, cacheKey: string): Promise<string> {
    const metadata = file as File;
    const identity = `${cacheKey}:${file.size}:${metadata.lastModified ?? ''}`;
    const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(identity));
    return Array.from(new Uint8Array(digest), byte => byte.toString(16).padStart(2, '0')).join('');
  }

  async setPresetBankAssets(keys: string[], usesOrgan: boolean): Promise<string[]> {
    if (!this.isAvailable()) return [];
    const result = await this.call('set_preset_bank_assets', { keys, usesOrgan }, () => (
      plugin.setPresetBankAssets({ keys, usesOrgan })
    ));
    return result.missing;
  }

  // Upload slot 8 is for background storage only. It cannot target a live module.
  async storeBankSound(file: Blob, key: string, cancelled: () => boolean): Promise<void> {
    if (cancelled()) return;
    // No desktop a posição 8 é um módulo de verdade: o armazenamento usa a 10.
    const moduleIndex = this.tauriInvoke() ? 10 : 8;
    const { cached } = await this.call('begin_sound_font_upload', { moduleIndex, assetKey: key }, () => (
      plugin.beginSoundFontUpload({ moduleIndex, assetKey: key })
    ));
    if (cached) return;
    try {
      for (let offset = 0; offset < file.size; offset += SOUNDFONT_CHUNK_BYTES) {
        if (cancelled()) return;
        const base64 = await blobToBase64(file.slice(offset, offset + SOUNDFONT_CHUNK_BYTES));
        if (cancelled()) return;
        await this.call('append_sound_font_chunk', { moduleIndex, base64 }, () => (
          plugin.appendSoundFontChunk({ moduleIndex, base64 })
        ));
      }
      await this.call('finish_sound_font_upload', { moduleIndex }, () => plugin.finishSoundFontUpload({ moduleIndex }));
    } finally {
      await this.call('cancel_bank_upload', {}, () => plugin.cancelBankUpload());
    }
  }

  async loadSoundFont(
    moduleIndex: number,
    file: Blob,
    cancelled: () => boolean = () => false,
    progress: (percent: number) => void = () => {},
    cacheKey = '',
  ): Promise<void> {
    if (!await this.initialize()) throw new Error('native_engine_unavailable');
    if (cancelled()) throw new DOMException('Seleção substituída', 'AbortError');
    const assetKey = await this.soundFontAssetKey(file, cacheKey);
    const prepared = await this.call('begin_sound_font_upload', { moduleIndex, assetKey }, () => (
      plugin.beginSoundFontUpload({ moduleIndex, assetKey })
    ));
    if (prepared?.cached) { progress(100); return; }
    for (let offset = 0; offset < file.size; offset += SOUNDFONT_CHUNK_BYTES) {
      if (cancelled()) throw new DOMException('Seleção substituída', 'AbortError');
      const base64 = await blobToBase64(file.slice(offset, offset + SOUNDFONT_CHUNK_BYTES));
      if (cancelled()) throw new DOMException('Seleção substituída', 'AbortError');
      await this.call('append_sound_font_chunk', { moduleIndex, base64 }, () => (
        plugin.appendSoundFontChunk({ moduleIndex, base64 })
      ));
      progress(Math.min(99, Math.round((offset + SOUNDFONT_CHUNK_BYTES) / file.size * 100)));
    }
    if (cancelled()) throw new DOMException('Seleção substituída', 'AbortError');
    await this.call('finish_sound_font_upload', { moduleIndex }, () => plugin.finishSoundFontUpload({ moduleIndex }));
    progress(100);
  }

  async cloneSoundFont(sourceModuleIndex: number, targetModuleIndex: number): Promise<void> {
    if (!await this.initialize()) throw new Error('native_engine_unavailable');
    const options = { sourceModuleIndex, targetModuleIndex };
    await this.call('clone_sound_font', options, () => plugin.cloneSoundFont(options));
  }

  async unloadSoundFont(moduleIndex: number): Promise<void> {
    if (!await this.initialize()) return;
    const options = { moduleIndex };
    await this.call('unload_sound_font', options, () => plugin.unloadSoundFont(options));
  }

  async savePortableBackup(blob: Blob, name: string): Promise<boolean> {
    if (!this.tauriInvoke() && Capacitor.getPlatform() !== 'android') {
      const link = document.createElement('a');
      const url = URL.createObjectURL(blob);
      link.href = url;
      link.download = name;
      link.click();
      window.setTimeout(() => URL.revokeObjectURL(url), 30_000);
      return true;
    }
    const { token } = await this.call('begin_backup_zip', { fileName: name }, () => plugin.beginBackupZip({ fileName: name }));
    if (!token) return false;
    try {
      for (let offset = 0; offset < blob.size; offset += 256 * 1024) {
        const base64 = await blobToBase64(blob.slice(offset, offset + 256 * 1024));
        await this.call('append_backup_zip', { token, base64 }, () => plugin.appendBackupZip({ token, base64 }));
      }
    } catch (error) {
      await this.call('finish_backup_zip', { token }, () => plugin.finishBackupZip({ token })).catch(() => undefined);
      throw error;
    }
    await this.call('finish_backup_zip', { token }, () => plugin.finishBackupZip({ token }));
    return true;
  }

  async saveBackup(fileName: string, content: string): Promise<boolean | null> {
    const invoke = this.tauriInvoke();
    if (invoke) {
      const result = await invoke('save_backup', { fileName, content }) as { saved?: boolean };
      return result?.saved === true;
    }
    if (!Capacitor.isNativePlatform()) return null;
    const result = await plugin.saveBackup({ fileName, content });
    return result.saved === true;
  }

  tracksAvailable(): boolean {
    return Capacitor.isNativePlatform() || this.tauriInvoke() !== null;
  }

  // Rec: só no app Android (no iPad/Mac o app é nativo em Swift).
  readonly recorder = {
    isAvailable: () => Capacitor.getPlatform() === 'android' || this.tauriInvoke() !== null,
    start: async (sources: number) => {
      if (!await this.initialize()) throw new Error('native_engine_unavailable');
      return (await this.call('start_recording', { sources }, () => plugin.startRecording({ sources }))).id;
    },
    stop: () => this.call('stop_recording', {}, () => plugin.stopRecording()),
    status: async () => (await this.call('recording_status', {}, () => plugin.recordingStatus())).recording,
    delete: (id: string) => this.call('delete_recording', { id }, () => plugin.deleteRecording({ id })),
    export: async (id: string, format: 'wav' | 'mp3', fileName: string) =>
      (await this.call('export_recording', { id, format, fileName }, () => (
        plugin.exportRecording({ id, format, fileName })
      ))).saved,
  };

  // CAM: lê o WAV do motor (a mesma Config Rec do REC) e salva o vídeo pronto.
  // O vídeo é escrito em pedaços durante a gravação; no fim o Windows pergunta onde
  // salvar e o Android põe na galeria (Filmes/Bronze Keys).
  readonly cameraVideo = {
    readRecording: (id: string, offset: number, length: number) =>
      this.call<{ base64: string; size: number }>('read_recording_chunk', { id, offset, length },
        () => plugin.readRecordingChunk({ id, offset, length })),
    begin: () => this.call<void>('begin_video_save', {}, () => plugin.beginVideoSave()),
    write: (base64: string, position: number) =>
      this.call<void>('write_video_chunk', { base64, position }, () => plugin.writeVideoChunk({ base64, position })),
    finish: async (fileName: string) =>
      (await this.call<{ saved: boolean }>('finish_video_save', { fileName }, () => plugin.finishVideoSave({ fileName }))).saved,
    discard: () => this.call<void>('discard_video_save', {}, () => plugin.discardVideoSave()),
  };

  private readonly trackUploads = new Map<string, Promise<void>>();

  private async storeTrackFile(key: string, extension: string, file: Blob): Promise<void> {
    if (!await this.initialize()) throw new Error('native_engine_unavailable');
    // As gravações do Rec já estão no armazenamento nativo.
    if (/^rec-[0-9a-f-]{36}$/.test(key)) return;
    const prepared = await this.call('begin_track_upload', { key, extension, size: file.size }, () => (
      plugin.beginTrackUpload({ key, extension, size: file.size })
    ));
    if (prepared.cached) return;
    for (let offset = 0; offset < file.size; offset += SOUNDFONT_CHUNK_BYTES) {
      const base64 = await blobToBase64(file.slice(offset, offset + SOUNDFONT_CHUNK_BYTES));
      await this.call('append_track_chunk', { key, base64 }, () => plugin.appendTrackChunk({ key, base64 }));
    }
    await this.call('finish_track_upload', { key }, () => plugin.finishTrackUpload({ key }));
  }

  readonly trackBridge: NativeTrackBridge = {
    storeTrackFile: (key, extension, file) => {
      const pending = this.trackUploads.get(key);
      if (pending) return pending;
      const upload = this.storeTrackFile(key, extension, file).finally(() => this.trackUploads.delete(key));
      this.trackUploads.set(key, upload);
      return upload;
    },
    loadTrack: async (sourceId, key, extension) => {
      if (!await this.initialize()) throw new Error('native_engine_unavailable');
      return (await this.call('load_track', { sourceId, key, extension }, () => (
        plugin.loadTrack({ sourceId, key, extension })
      ))).durationSeconds;
    },
    controlTrack: async (sourceId, action, options = {}) => {
      const invoke = this.tauriInvoke();
      if (!invoke) return plugin.controlTrack({ sourceId, action, ...options });
      const { loop, ...rest } = options as { loop?: boolean };
      try {
        await invoke('control_track', { sourceId, action, ...rest, looping: loop });
      } catch (error) {
        // O motor responde com o mesmo código do Android para uma música que não está carregada.
        if (errorMessage(error) === 'track_not_loaded') throw Object.assign(new Error('track_not_loaded'), { code: 'track_not_loaded' });
        throw error;
      }
    },
    trackStatus: () => this.call('track_status', {}, () => plugin.trackStatus()),
  };

  async configureTrackOutput(channelStart: number, channelCount: 1 | 2, db: number, enabled: boolean): Promise<void> {
    if (!this.tracksAvailable() || !await this.initialize()) return;
    const options = { channelStart: Math.min(31, Math.max(0, Math.round(channelStart))), channelCount, db, enabled };
    const key = JSON.stringify(options);
    if (key === this.lastTrackOutputKey) return;
    await this.call('configure_track_output', options, () => plugin.configureTrackOutput(options));
    this.lastTrackOutputKey = key;
  }

  // Seletor de documentos nativo para "Add música": só no app iOS/iPadOS.
  readonly audioPicker = {
    isAvailable: () => Capacitor.getPlatform() === 'ios',
    pick: async () => (await plugin.pickAudioFiles()).files,
    release: (path: string) => plugin.releasePickedAudioFile({ path }),
    // A música escolhida vira o arquivo que o motor toca, sem outra cópia.
    adopt: (path: string, key: string, extension: string) => plugin.adoptPickedAudioFile({ path, key, extension }),
    delete: (key: string, extension: string) => this.call('delete_track_file', { key, extension }, () => (
      plugin.deleteTrackFile({ key, extension })
    )),
    fileUrl: (path: string) => Capacitor.convertFileSrc(path.startsWith('file://') ? path : `file://${path}`),
  };

  private attachEventForwarders(): Promise<void> {
    if (this.listenersPromise) return this.listenersPromise;
    if (this.tauriInvoke()) {
      this.listenersPromise = import('@tauri-apps/api/event').then(async ({ listen }) => {
        await Promise.all([
          listen<NativeMidiNoteEvent>('midiNote', ({ payload }) => {
            flushQueuedMidi();
            window.dispatchEvent(new CustomEvent('hookkeys:native-midi-note', { detail: payload }));
          }),
          listen<NativeMidiControlChangeEvent>('midiControlChange', ({ payload }) => {
            queueMidi({ kind: 'control', detail: payload });
          }),
          listen('midiDevicesChanged', () => {
            window.dispatchEvent(new Event('hookkeys:native-midi-devices-changed'));
          }),
          listen<NativeMidiProgramChangeEvent>('midiProgramChange', ({ payload }) => {
            flushQueuedMidi();
            window.dispatchEvent(new CustomEvent('hookkeys:native-midi-program-change', { detail: payload }));
          }),
          listen<NativeMidiPitchBendEvent>('midiPitchBend', ({ payload }) => {
            queueMidi({ kind: 'pitch', detail: payload });
          }),
          // Bronze Drummer: o que tocou pelo MIDI (já saiu no motor) para acender as peças e o pedal.
          listen('drummerHits', ({ payload }) => {
            window.dispatchEvent(new CustomEvent('hookkeys:drummer-hits', { detail: payload }));
          }),
        ]);
      }).catch((error) => {
        this.listenersPromise = null;
        throw error;
      });
      return this.listenersPromise;
    }
    this.listenersPromise = Promise.all([
      plugin.addListener('midiNote', (event) => {
        flushQueuedMidi();
        window.dispatchEvent(new CustomEvent('hookkeys:native-midi-note', { detail: event }));
      }),
      plugin.addListener('midiControlChange', (event) => {
        queueMidi({ kind: 'control', detail: event });
      }),
      plugin.addListener('midiDevicesChanged', () => {
        window.dispatchEvent(new Event('hookkeys:native-midi-devices-changed'));
      }),
      plugin.addListener('midiProgramChange', (event) => {
        flushQueuedMidi();
        window.dispatchEvent(new CustomEvent('hookkeys:native-midi-program-change', { detail: event }));
      }),
      plugin.addListener('midiPitchBend', (event) => {
        queueMidi({ kind: 'pitch', detail: event });
      }),
    ]).then(() => undefined).catch((error) => {
      this.listenersPromise = null;
      throw error;
    });
    return this.listenersPromise;
  }

  private tauriInvoke(): ((command: string, args?: Record<string, unknown>) => Promise<unknown>) | null {
    return (window as unknown as {
      __TAURI_INTERNALS__?: { invoke?: (command: string, args?: Record<string, unknown>) => Promise<unknown> };
    }).__TAURI_INTERNALS__?.invoke ?? null;
  }

  private call<T>(
    command: string,
    args: Record<string, unknown>,
    capacitorCall: () => Promise<T>,
  ): Promise<T> {
    const invoke = this.tauriInvoke();
    return invoke ? invoke(command, args) as Promise<T> : capacitorCall();
  }

  private resetSynchronizationCache(): void {
    this.moduleConfigKeys.fill(null);
    this.tranceGateKeys.fill(null);
    this.moduleEffectsKeys.fill(null);
    this.moduleEnvelopeKeys.fill(null);
    this.modulePitchKeys.fill(null);
    this.moduleNoiseKeys.fill(null);
    this.moduleAmpKeys.fill(null);
    this.moduleVelocityInputKeys.fill(null);
    this.moduleModulationKeys.fill(null);
    this.glideKeys.fill(null);
    this.velocityLimitKeys.fill(null);
    this.vocoderKeys.fill(null);
    this.lastVoiceCaptureKey = null;
    this.lastVoiceIsolation = null;
    this.lastSynthKey = null;
    this.lastOrganKey = null;
    this.lastTempo = null;
    this.lastGlobalTranspose = null;
    this.lastMetronomeKey = null;
    this.lastMetronomeOutputKey = null;
    this.lastTrackOutputKey = null;
    this.lastOutputGainKey = null;
    this.lastCompatibilityMode = null;
    this.lastSeamlessPresetSwitching = null;
  }
}

function blobToBase64(blob: Blob): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onerror = () => reject(reader.error ?? new Error('Falha ao ler o SF2'));
    reader.onload = () => {
      const result = String(reader.result);
      resolve(result.slice(result.indexOf(',') + 1));
    };
    reader.readAsDataURL(blob);
  });
}

function errorMessage(error: unknown): string | null {
  if (error instanceof Error && error.message.trim()) return error.message.trim();
  if (typeof error === 'string' && error.trim()) return error.trim();
  if (error && typeof error === 'object' && 'message' in error) {
    const message = (error as { message?: unknown }).message;
    if (typeof message === 'string' && message.trim()) return message.trim();
  }
  return null;
}

export const hookKeysNative = new HookKeysNativeBridge();

function tauriInvokeFunction(): ((command: string, args?: Record<string, unknown>) => Promise<unknown>) | null {
  return (window as unknown as {
    __TAURI_INTERNALS__?: { invoke?: (command: string, args?: Record<string, unknown>) => Promise<unknown> };
  }).__TAURI_INTERNALS__?.invoke ?? null;
}

function catalogCall<T>(command: string, args: Record<string, unknown>, capacitorCall: () => Promise<T>): Promise<T> {
  const invoke = tauriInvokeFunction();
  return invoke ? invoke(command, args) as Promise<T> : capacitorCall();
}

/**
 * Baixa um loop da playlist Loops (R2 23-Loops). O R2 não manda CORS: no Windows/macOS o download passa
 * pelo Rust e no Android pelo plugin; no navegador de desenvolvimento tenta o fetch direto.
 */
export async function fetchCatalogLoop(url: string): Promise<Blob> {
  const invoke = tauriInvokeFunction();
  if (invoke) return new Blob([await invoke('fetch_catalog_loop', { url }) as ArrayBuffer], { type: 'audio/wav' });
  if (Capacitor.getPlatform() === 'android' && Capacitor.isPluginAvailable('HookKeysNative')) {
    const { data } = await plugin.fetchCatalogLoop({ url });
    const bytes = Uint8Array.from(atob(data), (char) => char.charCodeAt(0));
    return new Blob([bytes], { type: 'audio/wav' });
  }
  const response = await fetch(url, { cache: 'no-store', credentials: 'omit', referrerPolicy: 'no-referrer' });
  if (!response.ok) throw new Error(`loop_download_failed:${response.status}`);
  return response.blob();
}

export const androidCatalogStorage = {
  isAvailable: () => tauriInvokeFunction() !== null
    || (Capacitor.getPlatform() === 'android' && Capacitor.isPluginAvailable('HookKeysNative')),
  availableKeys: async (keys: string[]) => new Set((await catalogCall('existing_catalog_sounds', { keys }, () => (
    plugin.existingCatalogSounds({ keys })
  ))).keys),
  remove: (key: string) => catalogCall('remove_catalog_sound', { key }, () => plugin.removeCatalogSound({ key })),
  async download(identity: string, url: string, signal: AbortSignal,
      progress: (received: number, total: number | null) => void) {
    const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(identity));
    const key = Array.from(new Uint8Array(digest), byte => byte.toString(16).padStart(2, '0')).join('');
    const transferId = crypto.randomUUID();
    const onProgress = (event: { transferId: string; received: number; total: number }) => {
      if (event.transferId === transferId) progress(event.received, event.total > 0 ? event.total : null);
    };
    const listener = tauriInvokeFunction()
      ? await import('@tauri-apps/api/event').then(({ listen }) => listen<{ transferId: string; received: number; total: number }>(
        'catalogDownloadProgress', ({ payload }) => onProgress(payload),
      )).then((unlisten) => ({ remove: async () => unlisten() }))
      : await plugin.addListener('catalogDownloadProgress', onProgress);
    const cancel = () => {
      void catalogCall('cancel_catalog_download', { transferId }, () => plugin.cancelCatalogDownload({ transferId })).catch(() => {});
    };
    try {
      if (signal.aborted) throw new DOMException('Cancelado', 'AbortError');
      signal.addEventListener('abort', cancel, { once: true });
      const result = await catalogCall('download_catalog_sound', { transferId, key, url }, () => (
        plugin.downloadCatalogSound({ transferId, key, url })
      ));
      return { key, ...result };
    } catch (error) {
      if (signal.aborted) throw new DOMException('Cancelado', 'AbortError');
      throw error;
    } finally {
      signal.removeEventListener('abort', cancel);
      await listener.remove().catch(() => {});
    }
  },
};
