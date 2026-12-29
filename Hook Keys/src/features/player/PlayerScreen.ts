import { watchModuleLabels } from './ModuleLabelFit';
import {
  VOCODER_CLASSIC_CARRIER, VOCODER_COLOR, VOCODER_EFFECT_RANGES, VOCODER_LIBRARY_CARRIER, VOCODER_NAME, VOCODER_SYNTH_CARRIER,
  VOCODER_TIMBRES, applyVocoderTimbre, hasVocoder, readModuleVocoderSettings, resetVocoder, vocoderAcceptsSound,
  type ModuleVocoderSettings,
} from './Vocoder';
import {
  createVocoderLibraryMarkup, createVocoderPageMarkup, createVocoderPickerMarkup, drawVocoderDisplay, type VocoderLevels,
} from './VocoderView';
import { desktopPlayer, hasNoiseControls, isTimbreModuleNumber, mobilePlayer, moduleCount, moduleNumbers, moduleIndices, presetColumns as PRESETS_PER_ROW, presetCount as PRESET_COUNT } from './PlayerLayout';
import type { HookKeysAccount } from '../auth/types';
import {
  appearanceTitle, applyAppearance, createAppearanceMarkup, createModuleViewMarkup, moduleView, normalizeModuleView,
  setAppearanceColor, setModuleView, type AppearanceTarget, type ModuleViewOption,
} from './Appearance';
import {
  createGlideCardMarkup,
  createGlideVelocityMarkup,
  createVoiceModeMarkup,
  DEFAULT_MODULE_GLIDE_MS,
  effectiveGlideMs,
  formatGlideMs,
  readGlideMode,
  readGlideVelocity,
  readLegato,
  readNoVelocitySensitivity,
  updateGlideVelocityMarkup,
} from './GlideView';
import type { DeviceOverviewResponse } from '../auth/types';
import type { PlayerStateService } from '../account/PlayerStateService';
import { KeyboardMidiRouter, keyboardMidiRoute } from './KeyboardMidiRouter';
import { KeyboardExpressionController } from './KeyboardExpressionController';
import type { PlayerBackupService } from '../account/PlayerBackupService';
import type { AccountProfile } from '../account/AccountApi';
import {
  formatMidiNote,
  MidiInputService,
  type MidiControlChangeInput,
  type MidiNoteInput,
  type MidiPitchBendInput,
  type MidiProgramChangeInput,
} from '../midi/MidiInputService';
import { createModuleFaderMarkup, formatFaderDb, MODULE_FADER_MAX_DB, MODULE_FADER_MIN_DB, ModuleFader, visualPositionToFaderDb } from './ModuleFader';
import {
  createAudioInputChannelOptions,
  createAudioInputOptions,
  createAudioSettingsMarkup,
  createAppSettingsMarkup,
  type PresetCompatibilityMode,
  createMidiSettingsMarkup,
  DEFAULT_BUFFER_SIZE,
  DEFAULT_SAMPLE_RATE,
  isBufferSize,
  isSampleRate,
  type BufferSize,
  type SampleRate,
} from './AppSettingsView';
import {
  createPadsEffectsMarkup,
  EFFECT_BANK_IDS,
  EFFECT_COUNT,
  EFFECT_PAD_COLORS,
  PAD_BANK_IDS,
  readPerformanceTrigger,
  type EffectBankId,
  type PadBankId,
  type PerformanceTrigger,
} from './PadsEffectsView';
import {
  createSoundCategoryContentMarkup,
  createSoundSelectionMarkup,
  findSoundLibraryFolder,
  type FavoriteSummary,
  type FavoritesKind,
  type LibraryLayout,
  type PresetFavoriteSummary,
  type SoundLibraryView,
  soundLibraryFolders,
  FAVORITES_CATEGORY,
  USER_SOUNDFONT_COLOR,
  LOCKED_USER_SOUNDFONT_LIMIT,
  LOCKED_USER_SOUNDFONT_MESSAGE,
  userSoundfontLimitReached,
  type SoundCategoryId,
} from './SoundSelectionView';
import { isSoundCategoryId } from '../sound-library/SoundCategories';
import { SoundLibraryStore } from '../sound-library/SoundLibraryStore';
import { SoundCatalog, type FixedSoundDefinition, type PerformanceAssetDefinition } from '../sound-library/SoundCatalog';
import { bundledSoundCatalog } from '../sound-library/BundledSoundCatalog';
import { HttpSoundAssetGateway } from '../sound-library/SoundAssetGateway';
import { SoundLibraryEngine } from '../sound-library/SoundLibraryEngine';
import { PresetBackupPlanner, type MissingUserSoundfont } from '../sound-library/PresetBackupPlanner';
import { TrackLibraryStore } from '../tracks/TrackLibraryStore';
import {
  createTracksPanelMarkup,
  createTracksSplitPanelMarkup,
  TracksPanelController,
  audioTypeForFileName,
} from '../tracks/TracksPanelController';
import { openOnScreenAccentOptions } from '../../shared/ui/OnScreenKeyboard';
import {
  createEqCurve,
  createEqShapeControl,
  cutoffFrequencyFromRatio,
  createModuleEqMarkup,
  createModuleModulationCardMarkup,
  DEFAULT_MODULE_MODULATION_RATE_HZ,
  createModuleSettingsMarkup,
  createModuleSettingsPageMarkup,
  formatModuleLowCut,
  formatModuleTuning,
  MODULE_LOW_CUT_OFF_HZ,
  MODULE_TUNING_RANGE,
  moduleLowCutFromPosition,
  moduleLowCutPosition,
  readModuleLowCutHz,
  readModuleTuning,
  isModuleSettingsPage,
  moduleSettingsPagePower,
  defaultModuleSettingsPage,
  moduleSettingsPages,
  modulePolyphony,
  createFilterVelocityCutoffMarkup,
  DEFAULT_FILTER_VELOCITY_CUTOFF_HZ,
  filterVelocityEnginePoints,
  readFilterVelocityCutoffHz,
  readFilterVelocityEnabled,
  updateFilterVelocityPowerMarkup,
  eqSpectrumPath,
  eqFrequencyFromRatio,
  eqGainFromRatio,
  eqXFromFrequency,
  eqYFromGain,
  eqHandlePosition,
  eqQualityFromRatio,
  eqQualityToRatio,
  formatEqFrequency,
  formatEqGain,
  formatCutoffFrequency,
  formatEnvelopeTime,
  isAllowedEqBandType,
  isEqCutType,
  MODULE_EQ_HEIGHT,
  MODULE_EQ_WIDTH,
  MODULE_ENVELOPE_DEFAULTS,
  MODULE_ENVELOPE_LIMITS,
  readModuleEqBands,
  readModuleCutoffFrequency,
  createCutoffControl,
  formatModuleGainDb,
  moduleModulationEngineMode,
  MODULE_GAIN_MAX_DB,
  MODULE_GAIN_MIN_DB,
  readModuleGainDb,
  formatModuleSustainDb,
  MODULE_SUSTAIN_MIN_DB,
  readModuleSustainDb,
  readModuleModulationIntensity,
  isModuleModulationIntensityMode,
  moduleModulationIntensityKey,
  readModuleModulationMode,
  readModuleModulationRate,
  type ModuleEqBand,
  type ModuleEnvelopeParameter,
  ORGAN_ENVELOPE,
  type ModuleModulationMode,
  type ModuleSettingsPage,
  renderVelocityRangeCard,
} from './ModuleSettingsView';
import {
  createModuleCompressorMarkup,
  createModuleDelayMarkup,
  createModuleReverbMarkup,
  isReverbSpace,
  readReverbSpace,
  readReverbSpaceMix,
  readReverbSpaceDecay,
  REVERB_SPACES,
  createModuleChorusMarkup,
  createModuleWahMarkup,
  createModulePhaserMarkup,
  createModuleAmpMarkup,
  createModuleLoFiMarkup,
  createModuleRotaryMarkup,
  createModuleEnvFilterMarkup,
  CUTOFF_FILTER_TYPES,
  DELAY_DIVISIONS,
  delayMillisecondsForBpm,
  formatModuleEffectValue,
  rangeInputProgress,
  rangeInputValueAt,
  effectRangeValue,
  readModuleCompressorSettings,
  readModuleDelaySettings,
  readModuleReverbSettings,
  FACTORY_MODULE_REVERB,
  readModuleChorusSettings,
  readModuleWahSettings,
  readModulePhaserSettings,
  readModuleAmpSettings,
  readModuleLoFiSettings,
  readModuleRotarySettings,
  readModuleCutoffEnvelopeSettings,
  readCutoffFilterType,
  readModuleEffectSettings,
  type ModuleEffectKind,
  type CutoffFilterType,
} from './ModuleEffectsView';
import {
  createVelocityCardMarkup,
  createVelocityCurveMarkup,
  DEFAULT_VELOCITY_CURVE,
  VELOCITY_CURVES,
  isVelocityCurveMode,
  readVelocityCurveSettings,
  readVelocityFloor,
  readVelocityLimit,
  updateVelocityCeilingMarkup,
  updateVelocityCurveMarkup,
  velocityCeilingFromClientY,
  velocityCurvePreset,
  velocityFromClientY,
  readGlobalVelocityCurve,
  readVelocityInputs,
  moveVelocityInput,
  VELOCITY_INPUT_GRID,
  type GlobalVelocityCurve,
  type VelocityCurveMode,
  type VelocityCurveSettings,
  type VelocityPoints,
} from './VelocityCurveView';
import {
  createStudioGlideMarkup,
  createStudioVelocityMarkup,
  isPerformanceSection,
  mountStudioPerformance,
  setStudioSliderFill,
  studioGraphValue,
  updateStudioGlideMarkup,
  updateStudioVelocityCurve,
  type PerformanceSection,
} from './StudioPerformance';
import {
  createAmpDepthMarkup,
  createModuleNoiseButtonsMarkup,
  feltAcceptsSound,
  formatNoiseDb,
  isModuleNoiseKind,
  moduleNoiseEngineConfig,
  NOISE_DB_MAX,
  NOISE_DB_MIN,
  moduleNoiseSettings,
  noiseAcceptsSound,
  SAME_KEY_MONO_ON_ITSELF,
  SAME_KEY_ORGAN_MODULE,
  readAmpCurve,
  readAmpDepth,
  setAmpDepth,
  setModuleNoiseDb,
  toggleModuleNoise,
  toggleRePedaling,
} from './ModuleNoiseAmp';
import {
  createOutputKnobMarkup,
  createMetronomeKnobMarkup,
  DEFAULT_OUTPUT_ENABLED,
  DEFAULT_OUTPUT_LEVELS,
  formatOutputDb,
  isOutputBus,
  MAX_OUTPUT_DB,
  OUTPUTS,
  OUTPUT_MIN_DB,
  outputDbFromPosition,
  outputPosition,
  type OutputBus,
  type OutputLevels,
  type OutputEnabledState,
} from './OutputControls';
import { createOutputFaderPanelMarkup, OutputFaderPanelController } from './OutputFaderPanel';
import {
  createTrackTransportMarkup,
  TrackTransportController,
  type TrackPlaybackSnapshot,
} from '../tracks/TrackTransport';
import type { LocalTrack } from '../tracks/TrackLibraryStore';
import { NativeTrackPlayer, trackFileExtension } from '../tracks/NativeTrackPlayer';
import { LongPressGesture } from '../../shared/gestures/LongPressGesture';
import { DoubleTapTracker } from '../../shared/gestures/DoubleTapTracker';
import { EffectAudioStore, isSupportedEffectFile } from '../effects/EffectAudioStore';
import { MetronomeEngine, type MetronomeClickSound } from '../metronome/MetronomeEngine';
import { TabletInputKeyboardController } from '../../shared/ui/TabletInputKeyboardController';
import {
  AudioOutputService,
  createAudioRouteOptions,
  DEFAULT_AUDIO_ROUTING,
  isAudioBusRoute,
  type AudioBusRoute,
  type AudioBusRouting,
  type AudioOutputDevice,
} from '../audio/AudioOutputService';
import { androidCatalogStorage, fetchCatalogLoop, hookKeysNative, type NativeAudioInputDevice } from '../../platform/native/HookKeysNative';
import {
  RecordingController,
  createRecordConfigMarkup,
  deleteRecording,
  exportRecording,
  recordSources,
  recordingAvailable,
  setRecordSource,
} from '../tracks/RecordingController';
import { CameraStage, cameraPreferences, restoreCameraPreferences } from './CameraStage';
import { backupSoundIDs, portableBackupName, readPortableBackup, restoreAvailablePresets, writePortableBackup } from '../account/PortablePlayerBackup';
import {
  presetTransferFileName, readPresetTransfer, transferSlot, transferSlotSounds, writePresetTransfer,
  type PresetTransferKind, type TransferSlot,
} from '../account/PresetTransfer';
import { LibraryUnlock, libraryTermsText } from '../account/LibraryUnlock';
import { isDesktopRuntime, setOrientationOverride } from '../../platform/runtime';
import { Capacitor } from '@capacitor/core';
import { ApiError } from '../../shared/api/ApiError';
import {
  createPerformanceKeyboardMarkup,
  createPerformanceKeyboardSettingsMarkup,
  FULL_KEYBOARD_RANGE,
  PerformanceKeyboardController,
  SPLIT_KEYBOARD_RANGE,
  type PerformanceKeyboardStyle,
  type PlayerBottomView,
} from './PerformanceKeyboard';
import { ComputerKeyboardController } from './ComputerKeyboardController';
import { paintStudioDial } from './StudioWidgets';
import { bronzeChordName, performanceNotesLabel } from './PerformanceChordDisplay';
import {
  createEditorKeyboardMarkup, createOrganMapKeyboardMarkup, createOrganMarkup, ORGAN_DRAWBAR_MAX, ORGAN_DRAWBARS,
  organDrawbarsMarkup, organRegistration, readOrganSettings,
} from './OrganView';
import moduleFactory from '../../../assets/ModuleFactory.json';
import { DrummerController } from '../drummer/DrummerController';
import { DrummerEditor } from '../drummer/DrummerEditor';
import { drummerPackMessage, runDrummerDownload } from '../drummer/DrummerDownload';
import { createTranceGateMarkup, formatTranceGateValue, readTranceGateSettings, tranceGateStepBeats } from './TranceGateView';
import {
  createSynthModuleMarkup,
  createSynthPresetAppearance,
  readSynthPresetColors,
  updateSynthPresetPreview,
  selectSynthPage,
  SYNTH_NAME,
  factorySynthBankSettings,
  restoreSynthBank,
  factorySynthPreset,
  formatSynthValue,
  patchValueAtProgress,
  readSynthSettings,
  synthFactoryNames,
  SYNTH_PRESET_COUNT,
  updateSynthRangeOutput,
  updateSynthEnvelopeGraph,
  writeSynthParameter,
  synthEnvelope,
  setSynthEnvelopeValue,
  type SynthModuleSettings,
  setSynthOscillator,
  synthEngineOptions,
  synthOscillatorOn,
} from './SynthModuleView';
import {
  ARPEGGIATOR_MODES,
  ARPEGGIATOR_DIVISIONS,
  autoFaderCycleBeats,
  createArpeggiatorMarkup,
  DEFAULT_ARPEGGIATOR_SETTINGS,
  formatAutoFaderDepth,
  readArpeggiatorSettings,
  readModuleAutoFaderSettings,
  updatePatternRangeOutput,
  type ArpeggiatorMode,
  type ArpeggiatorSettings,
  type PatternDivision,
} from './PatternModulesView';
import {
  arpeggiatorInputSlotForModule,
  PatternPlaybackController,
  type DetachedPatternNote,
  type PatternPlaybackSnapshot,
} from './PatternPlaybackController';

type LogoutCallback = () => Promise<void>;
type ModalKind = 'module-settings' | 'module-polyphony' | 'module-velocity' | 'module-filter-velocity' | 'module-env-filter' | 'glide-config' | 'module-voice-mode' | 'module-arpeggiator' | 'module-trance-gate' | 'module-synth' | 'synth-preset-name' | 'module-eq' | 'module-compressor' | 'module-reverb' | 'module-delay' | 'module-rotary' | 'module-chorus' | 'module-wah' | 'module-phaser' | 'module-amp' | 'module-lofi' | 'module-organ' | 'organ-map-keyboard' | 'module-power-learn-choice' | 'module-solo-learn-menu' | 'sound-selection' | 'library-unlock' | 'library-terms' | 'library-blocked' | 'sound-download' | 'performance-download' | 'backup-download' | 'about' | 'app-settings' | 'app-settings-midi' | 'app-settings-audio' | 'keyboard-settings' | 'password-reset' | 'preset-name' | 'bank-name' | 'effect-bank-name' | 'bank-advanced' | 'effect-pad' | 'user' | 'user-name' | 'tracks' | 'output-volume' | 'cc-learn' | 'cc-clear-confirm' | 'metronome' | 'tempo-edit' | 'compatibility-mode' | 'compatibility-preset-learn-blocked' | 'module-config-copy-confirm' | 'module-favorite-save' | 'appearance-background' | 'appearance-fader' | 'appearance-modules' | 'module-view' | 'app-settings-record' | 'module-amp-curve';
type BankId = 'A' | 'B' | 'C' | 'D' | 'E' | 'F';
const faderModeLabels = { default: 'Default', master: 'Master', bank2: 'Remap' } as const;
type FaderBehaviorMode = keyof typeof faderModeLabels;

function isFaderBehaviorMode(value: unknown): value is FaderBehaviorMode {
  return typeof value === 'string' && Object.hasOwn(faderModeLabels, value);
}

/** Reads a saved mode. The retired 'remap2' (Remap 2) opens as Remap. */
function storedFaderMode(value: unknown): FaderBehaviorMode {
  if (value === 'remap2') return 'bank2';
  return isFaderBehaviorMode(value) ? value : 'default';
}
type PlayerView = 'bank' | 'pads-effects';

function faderModeUsesPersistentVolumes(mode: FaderBehaviorMode): boolean {
  return mode === 'master';
}

function faderModeUsesPresetMappings(mode: FaderBehaviorMode): boolean {
  return mode === 'bank2';
}

function faderModeLabel(mode: FaderBehaviorMode): string {
  return faderModeLabels[mode];
}

function bankModeOptions(mode: FaderBehaviorMode): string {
  return Object.entries(faderModeLabels).map(([option, label]) =>
    `<button type="button" role="radio" data-bank-fader-mode="${option}" aria-checked="${mode === option}"
      class="${mode === option ? 'is-selected' : ''}">${label}</button>`
  ).join('');
}

interface ModalRoute {
  kind: ModalKind;
  moduleNumber: number | null;
  trigger: HTMLElement;
  draft?: { field: string; value: string; bankAdvanced: boolean };
  learnDraft?: { target: CcLearnTarget; controller: number | null; source: CcSource | null;
    options: CcMappingOptions; endpoint: 'minimum' | 'maximum' };
}

interface PresetFaderMapping {
  module: number;
  /** Controle de Settings/ON/SOLO do Remap (chave sem o prefixo remap:banco:preset). */
  key?: string;
  cc: number;
  options?: CcMappingOptions;
  source?: CcSource;
}

interface BankState {
  faderMode: FaderBehaviorMode;
  masterVolumes: number[];
  name: string;
  selectedPreset: number | null;
  presets: PresetState[];
}

interface PresetState {
  colorIndex: number;
  modules: ModulePresetState[];
  name: string;
}

interface ModulePresetState {
  category: SoundCategoryId;
  enabled: boolean;
  highNote: number;
  lowNote: number;
  modulationInputEnabled: boolean;
  // BEND (segurar o MOD): desligado, o módulo ignora a roda de pitch. Salvo no preset e no backup.
  pitchBendInputEnabled: boolean;
  midiInputId: string | null;
  octaveShift: number;
  // Trs: transposição em semitons (-12..+12), nos mesmos botões do Oct.
  transposeShift: number;
  sustainInputEnabled: boolean;
  timbreId: string | null;
  timbreName: string;
  timbreColor: string | null;
  volumeDb: number;
  settings: Record<string, unknown>;
}

/** A module saved in Favorites: its timbre with every setting made on it. */
interface ModuleFavorite {
  id: string;
  name: string;
  module: ModulePresetState;
}

const MODULE_FAVORITE_LIMIT = 512;

/** Preset inteiro salvo em Favorites › Presets, no mesmo formato dos presets salvos dos bancos. */
interface PresetFavorite {
  id: string;
  name: string;
  colorIndex: number;
  modules: Record<string, unknown>[];
}

type NoteRangeBound = 'low' | 'high';

interface PendingNoteLearn {
  bound: NoteRangeBound;
  moduleNumber: number;
}

interface PresetHoldGesture {
  button: HTMLButtonElement;
  pointerId: number;
  startX: number;
  startY: number;
  timer: number;
}

interface TracksHoldGesture {
  button: HTMLButtonElement;
  pointerId: number;
  startX: number;
  startY: number;
  timer: number;
}

interface ModuleSoloHoldGesture {
  button: HTMLButtonElement;
  pointerId: number;
  startX: number;
  startY: number;
  timer: number;
}

interface OutputFaderDrag {
  fader: HTMLElement;
  input: HTMLInputElement;
  pointerId: number;
  startX: number;
  startY: number;
  moved: boolean;
}

interface MetronomeFaderDrag {
  fader: HTMLElement;
  input: HTMLInputElement;
  pointerId: number;
  startX: number;
  startY: number;
  moved: boolean;
}

interface EqBandDrag {
  bandIndex: number;
  moduleNumber: number;
  plot: HTMLElement;
  pointerId: number;
  offsetX: number;
  offsetY: number;
  qualityPointer: number | null;
  lastQualityY: number;
  adjustingQuality: boolean;
}

interface KnobDrag {
  input: HTMLInputElement;
  captureElement: HTMLElement;
  pointerId: number;
  startY: number;
  startX: number;
  moved: boolean;
}

type CcLearnTarget =
  | { kind: 'module-volume'; moduleNumber: number }
  | { kind: 'module-control'; moduleNumber: number; control: string; label: string }
  | { kind: 'module-octave'; moduleNumber: number; direction: -1 | 1 }
  | { kind: 'module-power'; moduleNumber: number }
  | { kind: 'module-solo'; moduleNumber: number }
  | { kind: 'module-input'; moduleNumber: number; input: 'sustain' | 'modulation' }
  | { kind: 'output-volume'; bus: OutputBus }
  | { kind: 'pad-filter'; filter: 'low' | 'high' }
  | { kind: 'metronome-volume' }
  | { kind: 'metronome-toggle' }
  | { kind: 'tap-tempo' }
  // Botões Play/Stop e REC do transporte (clique direito ou toque longo abre o Learn).
  | { kind: 'track-play' }
  | { kind: 'track-rec' }
  | { kind: 'tempo-adjust'; direction: -1 | 1 }
  | { kind: 'synth-preset'; presetNumber: number }
  // Preset numbers share one mapping across the selected bank.
  | { kind: 'preset'; bank: BankId; presetNumber: number }
  | { kind: 'bank'; bank: BankId }
  | { kind: 'bank-step'; direction: -1 | 1 }
  | { kind: 'pad'; bank: PadBankId; note: string }
  | { kind: 'effect'; bank: EffectBankId; effectNumber: number };

interface CcSource {
  channel: number;
  device: string | null;
  /** Modo 2 · MX61: o banco (Bank Select MSB/LSB) que veio antes do Program Change aprendido. */
  bankMSB?: number;
  bankLSB?: number;
}

function matchingCcSources(first?: CcSource | null, second?: CcSource | null): boolean {
  return !first || !second || (first.channel === second.channel && first.device === second.device
    && first.bankMSB === second.bankMSB && first.bankLSB === second.bankLSB);
}

/** Texto do banco MX61 guardado no Learn (vazio quando o mapeamento não tem banco). */
function formatCcSourceBank(source?: CcSource | null): string {
  return source?.bankMSB === undefined ? '' : ` · Banco ${source.bankMSB}/${source.bankLSB ?? 0}`;
}

interface CcMappingOptions {
  inverted: boolean;
  minimumPercent: number;
  maximumPercent: number;
  /** Aprendido por Program Change (presets e bancos): o número salvo é o programa. */
  program?: boolean;
  /** Modo Learn Note: aprendido por Note On (presets); o número salvo é a nota. */
  note?: boolean;
}

// Presets e bancos também podem ser trocados por Program Change.
function acceptsProgramChange(target: CcLearnTarget | null): boolean {
  return target?.kind === 'preset' || target?.kind === 'bank';
}

function formatMidiMapping(controller: number, program: boolean | undefined): string {
  return program ? `PC ${controller + 1}` : `CC ${controller}`;
}

const DEFAULT_CC_MAPPING_OPTIONS: Readonly<CcMappingOptions> = {
  inverted: false,
  minimumPercent: 0,
  maximumPercent: 100,
};

function isContinuousCcTarget(target: CcLearnTarget): boolean {
  if (target.kind === 'module-volume' || target.kind === 'output-volume' || target.kind === 'pad-filter' ||
      target.kind === 'metronome-volume') return true;
  return target.kind === 'module-control' &&
    target.control !== 'delay:tap' && target.control !== 'rotary:toggle'
    && !target.control.startsWith('rotary:speed:');
}

function isPadNoteTarget(target: CcLearnTarget | null): target is Extract<CcLearnTarget, { kind: 'pad' | 'effect' }> {
  return target?.kind === 'pad' || target?.kind === 'effect';
}

function normalizeCcMappingOptions(value: unknown): CcMappingOptions {
  const record = isRecord(value) ? value : {};
  const minimumPercent = Math.round(boundedNumber(record.minimumPercent, 0, 100, 0) * 10) / 10;
  // limitPercent é o formato antigo e continua aceito na migração.
  const maximumPercent = Math.round(
    boundedNumber(record.maximumPercent ?? record.limitPercent, 0, 100, 100) * 10,
  ) / 10;
  return {
    inverted: record.inverted === true,
    minimumPercent: Math.min(minimumPercent, maximumPercent),
    maximumPercent: Math.max(minimumPercent, maximumPercent),
    ...(record.program === true ? { program: true } : {}),
    ...(record.note === true ? { note: true } : {}),
  };
}

// O limite continua salvo como uma fração neutra (para manter backups
// compatíveis), mas o músico vê o ponto final real do controle que mapeou.
function formatCcLimit(target: CcLearnTarget, limitPercent: number): string {
  const progress = Math.min(1, Math.max(0, limitPercent / 100));
  if (target.kind === 'module-volume') {
    return formatFaderDb(visualPositionToFaderDb(progress));
  }
  if (target.kind === 'output-volume' || target.kind === 'metronome-volume') {
    return formatOutputDb(outputDbFromPosition(progress * 100));
  }
  if (target.kind === 'pad-filter') return formatCutoffFrequency(cutoffFrequencyFromRatio(progress));
  if (target.kind !== 'module-control') return `${limitPercent}%`;

  const control = target.control;
  if (isModuleEnvelopeParameter(control)) {
    return formatEnvelopeTime(MODULE_ENVELOPE_LIMITS[control] * progress);
  }
  if (control === 'cutoff') return formatCutoffFrequency(cutoffFrequencyFromRatio(progress));
  if (control.startsWith('organ:drawbar:')) return String(Math.round(ORGAN_DRAWBAR_MAX * progress));

  if (control.startsWith('synth:')) {
    const key = control.slice(6);
    const value = patchValueAtProgress(key, progress);
    return value === undefined ? '' : formatSynthValue(key, value);
  }

  if (control.startsWith('arpeggiator:')) {
    const parameter = control.slice('arpeggiator:'.length);
    const ranges: Record<string, readonly [number, number]> = {
      octaves: [1, 4], gate: [10, 100], swing: [0, 75], rateMs: [20, 2_000], autoFaderDepthDb: [0, 40],
    };
    const range = ranges[parameter];
    if (!range) return `${limitPercent}%`;
    const value = range[0] + (range[1] - range[0]) * progress;
    if (parameter === 'rateMs') return `${Math.round(value)} ms`;
    if (parameter === 'autoFaderDepthDb') return formatAutoFaderDepth(Math.round(value * 2) / 2);
    return parameter === 'octaves' ? String(Math.round(value)) : `${Math.round(value)}%`;
  }

  if (control.startsWith('tranceGate:')) {
    const parameter = control.slice('tranceGate:'.length);
    const ranges: Record<string, readonly [number, number]> = {
      gate: [5, 100], depth: [0, 100], attackMs: [0.1, 100], releaseMs: [0.1, 100], swing: [0, 75], rateMs: [20, 2_000],
    };
    const range = ranges[parameter];
    if (!range) return `${limitPercent}%`;
    const value = parameter === 'attackMs' || parameter === 'releaseMs'
      ? range[0] * (range[1] / range[0]) ** progress
      : range[0] + (range[1] - range[0]) * progress;
    return formatTranceGateValue(parameter, value);
  }

  const separator = control.indexOf(':');
  const effectKind = control.slice(0, separator);
  const effectControl = control.slice(separator + 1);
  if (!isModuleEffectKind(effectKind) || !effectControl) return `${limitPercent}%`;
  const ranges: Record<string, readonly [number, number]> = {
    'compressor:thresholdDb': [-60, 0], 'compressor:ratio': [1, 20], 'compressor:gainDb': [-24, 24],
    'compressor:attackMs': [1, 250], 'compressor:releaseMs': [5, 3_000], 'compressor:mix': [0, 100],
    'reverb:decay': [10, 100], 'reverb:dampen': [0, 100], 'reverb:size': [0, 100], 'reverb:mix': [0, 100], 'reverb:mod': [0, 100],
    'reverb:lowCutHz': [20, 1_000],
    'delay:feedback': [0, 95], 'delay:mix': [0, 100], 'delay:milliseconds': [1, 2_000],
    'rotary:slowHz': [0.2, 2], 'rotary:fastHz': [2, 10], 'rotary:rampSeconds': [0.1, 10],
    'rotary:depth': [0, 100], 'rotary:mix': [0, 100],
    'chorus:rateHz': [0.05, 8], 'chorus:depth': [0, 100], 'chorus:mix': [0, 100],
    'wah:rateHz': [0.05, 8], 'wah:depth': [0, 100], 'wah:resonance': [0, 100], 'wah:envelope': [0, 100], 'wah:mix': [0, 100],
    'phaser:rateHz': [0.05, 8], 'phaser:depth': [0, 100], 'phaser:feedback': [0, 90], 'phaser:mix': [0, 100],
    'amp:drive': [0, 100], 'amp:tone': [0, 100], 'amp:levelDb': [-24, 12], 'amp:mix': [0, 100],
    'lofi:rateHz': [0.05, 8], 'lofi:amountSemitones': [0, 1], 'lofi:noiseDb': [-36, 0],
    'cutoffEnvelope:attackMs': [0, 5_000], 'cutoffEnvelope:decayMs': [0, 5_000],
    'cutoffEnvelope:sustain': [0, 100], 'cutoffEnvelope:releaseMs': [0, 5_000],
    'cutoffEnvelope:depthOctaves': [0, 8],
    ...VOCODER_EFFECT_RANGES,
  };
  const range = ranges[control];
  if (!range) return `${limitPercent}%`;
  return formatModuleEffectValue(
    effectKind,
    effectControl,
    effectRangeValue(control, range, progress),
  );
}

interface EffectEditHoldGesture {
  button: HTMLButtonElement;
  pointerId: number;
  startX: number;
  startY: number;
  timer: number;
}

interface EffectPadState {
  active: boolean;
  audioFileName: string | null;
  colorIndex: number;
  gateRelease: 'infinite' | 'continue-press';
  name: string;
  triggerMode: 'toggle' | 'gate';
  volumeDb: number;
}

const BUNDLED_FX_ONE = [
  { name: 'Kick', fileName: '01-kick.mp3' },
  { name: 'Bump', fileName: '02-bump.mp3' },
  { name: 'SineDrop', fileName: '03-sine-drop.mp3' },
  { name: 'BourineFx', fileName: '04-bourine-fx.mp3' },
  { name: 'ClapFx', fileName: '05-clap-fx.mp3' },
  { name: 'ClapVerb', fileName: '06-clap-verb.mp3' },
  { name: 'ClapBourine', fileName: '07-clap-bourine.mp3' },
  { name: 'PluckFx', fileName: '08-pluck-fx.mp3' },
  { name: 'ClipVerb', fileName: '09-clip-verb.mp3' },
  { name: 'Carillon', fileName: '10-carillon.mp3' },
  { name: 'DoupFx', fileName: '11-doup-fx.mp3' },
  { name: 'Reverse', fileName: '12-reverse.mp3' },
] as const;

function bundledFxOne(effectNumber: number): (typeof BUNDLED_FX_ONE)[number] | null {
  return BUNDLED_FX_ONE[effectNumber - 1] ?? null;
}

function bundledFxOneUrl(effectNumber: number): string | null {
  const effect = bundledFxOne(effectNumber);
  return effect ? new URL(`assets/fx/fx-1/${effect.fileName}`, document.baseURI).href : null;
}

interface AccountControls {
  listDevices: () => Promise<DeviceOverviewResponse>;
  getProfile: () => Promise<AccountProfile>;
  saveProfilePhoto: (imageDataUrl: string) => Promise<AccountProfile>;
  saveProfileName: (name: string) => Promise<AccountProfile>;
  confirmDeviceRemoval: (deviceId: string, password: string) => Promise<{ ok: true; currentDeviceRemoved: boolean }>;
  changePassword: (password: string, passwordConfirmation: string) => Promise<{ ok: true }>;
  finishCurrentDeviceRemoval: () => Promise<void>;
}

// Storage width stays compatible with saved Organ and Synth module IDs.
const MODULE_COUNT = moduleCount;
// Entradas do motor dos teclados das telas do B3 e do Synth (EngineTypes.hpp): só o módulo dono escuta.
const MODULE_SCREEN_INPUT = { organUpper: 14, organLower: 15, synth: 16 } as const;
// 0..2 are physical devices, 3 is the on-screen keyboard and 4..11 are
// generated arpeggiator inputs. 0xff is the engine's explicit "all physical
// inputs plus the on-screen keyboard" route for a module with no device set.
const ALL_MIDI_INPUTS = 0xff;
// Faixa completa padrão de um piano de 88 teclas. Nesta interface a nota MIDI
// 60 é C3, portanto MIDI 21..108 aparece como A-1..C7.
const DEFAULT_MODULE_LOW_NOTE = 21;
const DEFAULT_MODULE_HIGH_NOTE = 108;
const PADS_EFFECTS_LABEL = 'Pads - Efects';
const EFFECT_PAD_MIN_DB = -60;
// Longest a knob or button change waits before it reaches the audio engine.
const NATIVE_SYNC_INTERVAL_MS = 24;
const DESKTOP_MODULE_METER_INTERVAL_MS = 50;
// Evita dez travessias por segundo pela ponte do desktop enquanto mantém o
// percentual visualmente responsivo.
const DESKTOP_CPU_METER_INTERVAL_MS = 250;
// Todo <select> dos modais vira o seletor próprio do app; o do sistema abre
// uma roda/lista nativa diferente em cada plataforma.
const VOICE_INPUT_DEVICE_KEY = 'bronze.audio.inputDevice';
const VOICE_INPUT_CHANNEL_KEY = 'bronze.audio.inputChannel';

function readStoredText(key: string): string {
  try { return window.localStorage.getItem(key)?.slice(0, 500) ?? ''; } catch { return ''; }
}

function readVoiceInputChannel(): number {
  const saved = Number.parseInt(readStoredText(VOICE_INPUT_CHANNEL_KEY), 10);
  return Number.isInteger(saved) && saved >= 0 && saved < 32 ? saved : -1;
}

const APP_SELECT_QUERY = 'select[data-setting], select[data-module-setting]';
const MOBILE_MODULE_METER_INTERVAL_MS = 90;
const MOBILE_LITE_MODULE_METER_INTERVAL_MS = 180;
const EFFECT_PAD_MAX_DB = 0;
const KNOB_FOCUS_IDLE_MS = 2_000;
const BANK_IDS: readonly BankId[] = mobilePlayer || desktopPlayer ? ['A', 'B', 'C', 'D'] : ['A', 'B', 'C', 'D', 'E', 'F'];


const PRESET_COLORS = [
  ['#ff453a', '#e0251d'],
  ['#ff850a', '#e45e00'],
  ['#ffd60a', '#e4aa00'],
  ['#b9ed21', '#78c700'],
  ['#30e66b', '#16b94a'],
  ['#18e0c1', '#08af91'],
  ['#24d4ff', '#099fce'],
  ['#4b8dff', '#2f68d8'],
  ['#7478ff', '#5559d8'],
  ['#a866ff', '#8245d3'],
  ['#d14dff', '#a22dcd'],
  ['#ff45ce', '#d421aa'],
  ['#ff4f8f', '#da2765'],
  ['#ff6347', '#dc3a25'],
  ['#ffb51b', '#df8000'],
  ['#55e268', '#28b83c'],
] as const;

// Ordem embaralhada e estável: os cards parecem aleatórios sem trocar de cor
// sozinhos a cada abertura do app.
const DEFAULT_PRESET_COLOR_ORDER = [2, 7, 4, 12, 0, 9, 5, 14, 3, 11, 6, 15, 1, 10, 8, 13] as const;

function presetColorIndex(value: unknown, presetNumber: number): number {
  const requested = Number(value);
  if (Number.isInteger(requested) && PRESET_COLORS[requested]) return requested;
  return DEFAULT_PRESET_COLOR_ORDER[(presetNumber - 1) % DEFAULT_PRESET_COLOR_ORDER.length] ?? 0;
}

function ccMappingKey(target: CcLearnTarget): string {
  if (target.kind === 'module-volume') return `module:${target.moduleNumber}`;
  if (target.kind === 'module-control') return `module-control:${target.moduleNumber}:${target.control}`;
  if (target.kind === 'module-octave') return `octave:${target.moduleNumber}:${target.direction > 0 ? 'up' : 'down'}`;
  if (target.kind === 'module-power') return `power:${target.moduleNumber}`;
  if (target.kind === 'module-solo') return `solo:${target.moduleNumber}`;
  if (target.kind === 'module-input') return `input:${target.moduleNumber}:${target.input}`;
  if (target.kind === 'output-volume') return `output:${target.bus}`;
  if (target.kind === 'pad-filter') return `pads:${target.filter}-cutoff`;
  if (target.kind === 'metronome-volume') return 'metronome:volume';
  if (target.kind === 'metronome-toggle') return 'metronome:toggle';
  if (target.kind === 'tap-tempo') return 'metronome:tap';
  if (target.kind === 'track-play') return 'track:play';
  if (target.kind === 'track-rec') return 'track:rec';
  if (target.kind === 'tempo-adjust') return `metronome:${target.direction > 0 ? 'increase' : 'decrease'}`;
  if (target.kind === 'synth-preset') return `synth-preset:${target.presetNumber}`;
  if (target.kind === 'preset') return `preset:${target.presetNumber}`;
  if (target.kind === 'bank') return `bank:${target.bank}`;
  if (target.kind === 'bank-step') return `bank-step:${target.direction}`;
  if (target.kind === 'pad') return `pad:${target.bank}:${target.note}`;
  return `effect:${target.bank}:${target.effectNumber}`;
}

function ccLearnTargetLabel(target: CcLearnTarget): string {
  if (target.kind === 'module-volume') return `Volume do módulo ${moduleDisplayName(target.moduleNumber)}`;
  if (target.kind === 'module-control') return `Módulo ${moduleDisplayName(target.moduleNumber)} · ${target.label}`;
  if (target.kind === 'output-volume') {
    const label = target.bus === 'effects'
      ? 'Effects'
      : target.bus === 'music'
        ? 'Músicas'
        : `${target.bus[0]?.toUpperCase() ?? ''}${target.bus.slice(1)}`;
    return `Volume ${label}`;
  }
  if (target.kind === 'pad-filter') {
    return target.filter === 'low' ? 'Pads · Low (high-pass)' : 'Pads · High (low-pass)';
  }
  if (target.kind === 'module-octave') {
    return `Módulo ${moduleDisplayName(target.moduleNumber)} · OCT ${target.direction > 0 ? '+' : '-'}`;
  }
  if (target.kind === 'module-power') return `Módulo ${moduleDisplayName(target.moduleNumber)} · ON/OFF`;
  if (target.kind === 'module-solo') return `Módulo ${moduleDisplayName(target.moduleNumber)} · SOLO`;
  if (target.kind === 'module-input') {
    return `Módulo ${moduleDisplayName(target.moduleNumber)} · ${target.input === 'sustain' ? 'HLD' : 'MOD'}`;
  }
  if (target.kind === 'metronome-volume') return 'Volume do metrônomo';
  if (target.kind === 'metronome-toggle') return 'Ligar / desligar metrônomo';
  if (target.kind === 'tap-tempo') return 'Tap Tempo';
  if (target.kind === 'track-play') return 'Play / Stop';
  if (target.kind === 'track-rec') return 'REC';
  if (target.kind === 'tempo-adjust') return `${target.direction > 0 ? 'Aumentar' : 'Diminuir'} BPM em 0,5`;
  if (target.kind === 'synth-preset') return `Synth · Preset ${target.presetNumber}`;
  if (target.kind === 'preset') {
    return `Preset ${target.presetNumber.toString().padStart(2, '0')} · Banco selecionado`;
  }
  if (target.kind === 'bank') return `Banco ${target.bank}`;
  if (target.kind === 'bank-step') return target.direction < 0 ? 'Banco anterior' : 'Próximo banco';
  if (target.kind === 'pad') return `Pads ${PAD_BANK_IDS.indexOf(target.bank) + 1} · ${target.note}`;
  return `FX ${target.bank} · Efeito ${target.effectNumber}`;
}

// O texto do iOS/macOS nunca deixa uma palavra sozinha na última linha: o sistema
// leva a penúltima junto. Nos cartões do web, um espaço fixo entre as duas últimas
// palavras dos parágrafos faz a mesma quebra.
function keepLastWordsTogether(root: ParentNode): void {
  for (const element of root.querySelectorAll<HTMLElement>('.player-modal__body :is(p, small)')) {
    if (element.childElementCount > 0) continue;
    const text = element.textContent ?? '';
    const glued = text.replace(/ (\S+\s*)$/, '\u00a0$1');
    if (glued !== text) element.textContent = glued;
  }
}

// Título do BronzeMIDILearnDialog: o mesmo nome do alvo que o app Swift
// mostra (BronzeMIDITarget.name), para o Learn ficar igual em todas as plataformas.
function ccLearnDialogTitle(target: CcLearnTarget): string {
  const module = 'moduleNumber' in target ? `Módulo ${moduleDisplayName(target.moduleNumber)} · ` : '';
  if (target.kind === 'module-volume') return `${module}Volume`;
  if (target.kind === 'module-power') return `${module}ON/OFF`;
  if (target.kind === 'module-solo') return `${module}Solo`;
  if (target.kind === 'output-volume') {
    return `Volume · ${{ music: 'Playlist', pads: 'Pads', effects: 'Effects', master: 'Master' }[target.bus]}`;
  }
  if (target.kind === 'pad-filter') return target.filter === 'low' ? 'Pads · Low' : 'Pads · High';
  if (target.kind === 'metronome-volume') return 'Volume · Metrônomo';
  if (target.kind === 'metronome-toggle') return 'Metrônomo ON/OFF';
  if (target.kind === 'tempo-adjust') return target.direction > 0 ? 'BPM +0,5' : 'BPM −0,5';
  if (target.kind === 'preset') return `Preset ${target.presetNumber} · Banco selecionado`;
  return ccLearnTargetLabel(target);
}

// No Remap, tudo o que pertence a um módulo (ON/OFF, SOLO, OCT, HLD/MOD e os
// controles de Settings) ganha Learn próprio por preset, como o volume.
function isRemapScopedKey(value: string): boolean {
  return /^(module-control|octave|power|solo|input):/.test(value);
}

function remapKeyParts(value: string): RegExpExecArray | null {
  return /^remap:([A-F]):([1-9]|1[0-6]):(.+)$/.exec(value);
}

function isCcMappingKey(value: string): boolean {
  if (/^module-bank:[A-F]:([1-9]|1[0-6]):(?:[1-9]|10)$/.test(value)) return true;
  const remap = remapKeyParts(value);
  if (remap) return isRemapScopedKey(remap[3] ?? '') && isCcMappingKey(remap[3] ?? '');
  if (/^module-control:(?:[1-9]|10):tranceGate:(gate|depth|attackMs|releaseMs|swing|rateMs)$/.test(value)) return true;
  if (/^module-control:(?:[1-9]|10):synth:sustain$/.test(value)) return false;
  if (/^module:(?:[1-9]|10)$/.test(value)) return true;
  if (/^module-control:7:rotary:(slowHz|fastHz|rampSeconds|depth|mix|toggle|speed:(brake|slow|fast))$/.test(value)) return true;
  if (/^module-control:7:organ:drawbar:[0-8]$/.test(value)) return true;
  if (/^module-control:(?:[1-9]|10):(attackMs|releaseMs|holdMs|decayMs|cutoff|(compressor|reverb|delay|chorus|wah|phaser|amp|lofi|cutoffEnvelope|vocoder):[A-Za-z]+|synth:(?:cat[0-9]+|holdMs)|arpeggiator:(octaves|gate|swing|rateMs|autoFaderDepthDb))$/.test(value)) return true;
  if (/^octave:(?:[1-9]|10):(up|down)$/.test(value)) return true;
  if (/^power:(?:[1-9]|10)$/.test(value)) return true;
  if (/^solo:(?:[1-9]|10)$/.test(value)) return true;
  if (/^input:(?:[1-9]|10):(sustain|modulation)$/.test(value)) return true;
  if (/^output:(music|pads|effects|master)$/.test(value)) return true;
  if (value === 'pads:low-cutoff' || value === 'pads:high-cutoff') return true;
  if (value === 'track:play' || value === 'track:rec') return true;
  if (value === 'metronome:volume' || value === 'metronome:tap' || value === 'metronome:toggle'
      || value === 'metronome:increase' || value === 'metronome:decrease') return true;
  if (/^synth-preset:[1-8]$/.test(value)) return true;
  if (/^pad:[AB]:(C|C#|D|D#|E|F|F#|G|G#|A|A#|B)$/.test(value)) return true;
  if (/^effect:[1-8]:([1-9]|1[0-2])$/.test(value)) return true;
  return /^preset:([1-9]|1[0-6])$/.test(value) || /^bank:[A-F]$/.test(value) || /^bank-step:(-1|1)$/.test(value);
}

function ccMappingConflictScope(key: string): string {
  if (key.startsWith('pad:') || key.startsWith('effect:')) return 'notes';
  const bankFader = /^module-bank:([A-F]):([1-9]|1[0-6]):(?:[1-9]|10)$/.exec(key) ?? remapKeyParts(key);
  return bankFader ? `bank-faders:${bankFader[1]}:${bankFader[2]}` : 'global';
}

function createEffectPadStates(bank?: EffectBankId): EffectPadState[] {
  return Array.from({ length: EFFECT_COUNT }, (_, index) => ({
    active: false,
    audioFileName: null,
    colorIndex: index % EFFECT_PAD_COLORS.length,
    gateRelease: 'infinite',
    name: bank === '1'
      ? bundledFxOne(index + 1)?.name ?? `FX ${index + 1}`
      : `FX ${index + 1}`,
    triggerMode: bank === '1' ? 'gate' : 'toggle',
    volumeDb: EFFECT_PAD_MAX_DB,
  }));
}

let playerScreenSequence = 0;
// Organ, Synth e módulo vazio: o verde dos botões do módulo (BronzeModuleLook.noSound).
const MODULE_NO_SOUND_ACCENT = '#3ee07a';

function requiredElement<T extends Element>(parent: ParentNode, selector: string): T {
  const element = parent.querySelector<T>(selector);
  if (!element) throw new Error(`Elemento obrigatório não encontrado: ${selector}`);
  return element;
}

function createModuleMarkup(moduleNumber: number): string {
  const emptySoundName = moduleEmptySoundName(moduleNumber);
  const displayName = moduleDisplayName(moduleNumber);
  const synthModule = moduleNumber === 8;
  const organModule = moduleNumber === 7;
  return `
    <article class="player-module" data-module="${moduleNumber}" aria-label="Módulo ${displayName}">
      <span class="player-module__number" aria-hidden="true">${displayName}</span>
      <button
        class="player-module__settings-button"
        type="button"
        data-action="open-module-settings"
        data-module="${moduleNumber}"
        aria-label="Settings · Módulo ${displayName}"
      >Settings</button>

      <button
        class="player-module__sound-button"
        type="button"
        data-action="${synthModule ? 'open-synth' : organModule ? 'open-organ' : 'open-sound-selection'}"
        data-module="${moduleNumber}"
        aria-label="${synthModule ? 'Abrir editor do ' + SYNTH_NAME
          : organModule ? 'Abrir o Bronze B3'
          : `Escolher timbre do módulo ${displayName}. Atual: ${emptySoundName}`}"
      >
        <span class="player-module__sound-label${synthModule || organModule ? '' : ' is-empty'}">${
          synthModule ? SYNTH_NAME : organModule ? 'Bronze B3' : '+'}</span>
      </button>

      <div class="player-module__control-body">
        <div class="player-module__fader-stack">
          ${createModuleFaderMarkup(moduleNumber, displayName)}
          <button
            class="player-module__power-button is-on"
            type="button"
            data-action="toggle-module"
            data-module="${moduleNumber}"
            aria-pressed="true"
            aria-label="Desligar módulo ${displayName}"
          >ON</button>
        </div>
        <div class="player-module__actions" aria-label="Controles do módulo ${displayName}">
          <div class="player-module__action-pair">
            <button
              class="player-module__action-button player-module__range-button"
              type="button"
              data-action="learn-note-range"
              data-bound="low"
              data-module="${moduleNumber}"
              aria-pressed="false"
              aria-label="Definir nota inicial do módulo ${displayName}"
            >${formatMidiNote(DEFAULT_MODULE_LOW_NOTE)}</button>
            <button
              class="player-module__action-button player-module__range-button"
              type="button"
              data-action="learn-note-range"
              data-bound="high"
              data-module="${moduleNumber}"
              aria-pressed="false"
              aria-label="Definir nota final do módulo ${displayName}"
            >${formatMidiNote(DEFAULT_MODULE_HIGH_NOTE)}</button>
          </div>
          <div class="player-module__action-pair">
            <button
              class="player-module__action-button"
              type="button"
              data-action="octave-up"
              data-module="${moduleNumber}"
              aria-label="Subir uma oitava no módulo ${displayName}"
            >OCT +</button>
            <button
              class="player-module__action-button"
              type="button"
              data-action="octave-down"
              data-module="${moduleNumber}"
              aria-label="Descer uma oitava no módulo ${displayName}"
            >OCT −</button>
          </div>
          <div class="player-module__action-pair">
            <button
              class="player-module__action-button player-module__filter-button"
              type="button"
              data-action="toggle-sustain-input"
              data-module="${moduleNumber}"
              aria-pressed="false"
              aria-label="Desativar pedal sustain no módulo ${displayName}"
            >HLD</button>
            <button
              class="player-module__action-button player-module__filter-button"
              type="button"
              data-action="toggle-modulation-input"
              data-module="${moduleNumber}"
              aria-pressed="false"
              aria-label="Desativar modulation CC1 no módulo ${displayName}"
            >MOD</button>
          </div>
        </div>
      </div>
    </article>
  `;
}

function createPresetMarkup(
  presetNumber: number,
  isSelected: boolean,
  presetName = 'Preset',
): string {
  const colors = PRESET_COLORS[presetColorIndex(undefined, presetNumber)] ?? PRESET_COLORS[0];
  return `
    <button
      class="player-preset-button${isSelected ? ' is-selected' : ''}"
      type="button"
      data-action="select-preset"
      data-preset="${presetNumber}"
      aria-label="Preset ${presetNumber}: ${presetName}"
      aria-pressed="${isSelected}"
      style="--preset-accent: ${colors[0]}; --preset-dark: ${colors[1]}"
    >
      <span class="player-preset-button__number">${presetNumber.toString().padStart(2, '0')}</span>
      <span class="player-preset-button__label">${presetName}</span>
    </button>
  `;
}

function createPresetRowsMarkup(selectedPreset: number | null): string {
  return Array.from({ length: PRESET_COUNT / PRESETS_PER_ROW }, (_, rowIndex) => {
    const firstPreset = rowIndex * PRESETS_PER_ROW + 1;
    const row = Array.from(
      { length: PRESETS_PER_ROW },
      (_, index) => {
        const presetNumber = firstPreset + index;
        return createPresetMarkup(presetNumber, presetNumber === selectedPreset);
      },
    ).join('');

    return `<div class="player-presets__row">${row}</div>`;
  }).join('');
}

function createNewPasswordMarkup(useTabletKeyboard: boolean): string {
  const tabletInputAttributes = useTabletKeyboard ? ' readonly inputmode="none"' : '';
  return `
    <section class="user-password-reset">
      <strong>Crie uma nova senha</strong>
      <p>Use pelo menos 8 caracteres.</p>
      <label>
        <span>Nova senha</span>
        <input type="password" minlength="8" maxlength="128" autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false" aria-label="Nova senha" data-new-password${tabletInputAttributes}>
      </label>
      <label>
        <span>Confirme a senha</span>
        <input type="password" minlength="8" maxlength="128" autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false" aria-label="Confirmar nova senha" data-confirm-new-password${tabletInputAttributes}>
      </label>
      <p class="user-device-message is-error" role="alert" aria-live="polite"></p>
      <button type="button" data-modal-action="save-password-reset" disabled>Salvar senha</button>
    </section>
  `;
}

// Desktop: mesma janela do Mac (BronzeCatalogSoundSheet): faixa colorida, nome, tamanho e Baixar ou Selecionar/Apagar.
function createLibrarySoundSheetMarkup(
  sound: FixedSoundDefinition,
  installed: boolean,
  downloadState: 'queued' | 'downloading' | null,
  error: string,
): string {
  const color = escapeMarkup(sound.color || '#f0ad66');
  const size = sound.byteSize ? `<p class="library-sound-sheet__size">${formatAppleBytes(sound.byteSize)}</p>` : '';
  const actions = installed
    ? `<button type="button" class="library-sound-sheet__button" data-sheet-action="select">Selecionar</button>
       <button type="button" class="library-sound-sheet__button library-sound-sheet__button--danger" data-sheet-action="remove">Apagar</button>`
    : `<button type="button" class="library-sound-sheet__button" data-sheet-action="download"${downloadState ? ' disabled' : ''}>${downloadState === 'downloading' ? 'Baixando…' : downloadState === 'queued' ? 'Na fila' : 'Baixar'}</button>`;
  return `
    <div class="library-sound-sheet__card" role="dialog" aria-modal="true" aria-label="${escapeMarkup(sound.name)}">
      <div class="library-sound-sheet__head">
        <span class="library-sound-sheet__capsule" style="--sheet-color:${color}"></span>
        <div>
          <p class="library-sound-sheet__state">${installed ? 'Salvo neste dispositivo' : 'Disponível para download'}</p>
          <h3 class="library-sound-sheet__name">${escapeMarkup(sound.name)}</h3>
        </div>
      </div>
      ${size}
      <div class="library-sound-sheet__actions">${actions}</div>
      <div data-sheet-status hidden></div>
      ${error ? `<p class="library-sound-sheet__error">${escapeMarkup(error)}</p>` : ''}
      <button type="button" class="library-sound-sheet__back" data-sheet-action="back">Voltar</button>
    </div>
  `;
}

// Tamanho como o ByteCountFormatter do Mac em pt-BR: base 1000 e vírgula ("322,3 MB").
function formatAppleBytes(bytes: number): string {
  if (bytes < 1000) return `${bytes} bytes`;
  const units = ['KB', 'MB', 'GB', 'TB'];
  let value = bytes / 1000;
  let unit = 0;
  while (value >= 1000 && unit < units.length - 1) {
    value /= 1000;
    unit += 1;
  }
  const digits = unit === 0 ? 0 : 1;
  return `${value.toLocaleString('pt-BR', { minimumFractionDigits: digits, maximumFractionDigits: digits })} ${units[unit]}`;
}

function createSoundDownloadMarkup(sound: FixedSoundDefinition | null, installed: boolean, downloading = false): string {
  if (!sound) {
    return '<section class="sound-download"><p>Este timbre não está mais disponível na biblioteca.</p></section>';
  }
  const sizeLabel = sound.byteSize ? formatBytes(sound.byteSize) : null;
  const dateLabel = formatPublishedDate(sound.publishedAt);
  return `
    <section class="sound-download" style="--sound-button-color:${escapeMarkup(sound.color)}">
      <div class="sound-download__identity">
        <span aria-hidden="true"></span>
        <div><small>${installed ? 'Salvo neste dispositivo' : 'Disponível para download'}</small><strong>${escapeMarkup(sound.name)}</strong></div>
      </div>
      ${sizeLabel || dateLabel ? `
        <div class="sound-download__meta">
          ${sizeLabel ? `<span data-sound-download-size>${sizeLabel}</span>` : ''}
          ${dateLabel ? `<span data-sound-download-date>${dateLabel}</span>` : ''}
        </div>
      ` : ''}
      ${installed ? `
        <div class="sound-download__buttons">
          <button class="sound-download__install" type="button" data-modal-action="select-installed-sound">Selecionar</button>
          <button class="sound-download__remove" type="button" data-modal-action="uninstall-sound">Apagar</button>
        </div>
      ` : `
        <div class="sound-download__buttons">
          ${mobilePlayer ? '' : `<button class="sound-download__preview" type="button" data-modal-action="preview-sound"${sound.previewObjectKey ? '' : ' disabled'}><b aria-hidden="true">▶</b><span>Ouvir preview</span></button>`}
          <button class="sound-download__install" type="button" data-modal-action="download-sound"${sound.sf2ObjectKey && !downloading ? '' : ' disabled'}>${downloading ? 'Baixando…' : 'Baixar'}</button>
        </div>
        <div class="sound-download__progress" data-sound-download-progress aria-hidden="true"><i></i></div>
      `}
      <p class="sound-download__message" data-sound-download-message role="status" aria-live="polite">${
        !sound.sf2ObjectKey && !sound.previewObjectKey
          ? 'Arquivos ainda não publicados'
          : !sound.sf2ObjectKey
            ? 'SF2 ainda não publicado'
            : !mobilePlayer && !installed && !sound.previewObjectKey
              ? 'Preview ainda não publicado'
              : downloading
                ? 'Baixando… acompanhe o progresso no topo da tela.'
                : ''
      }</p>
    </section>
  `;
}

function createPerformanceDownloadMarkup(asset: PerformanceAssetDefinition | null): string {
  if (!asset) return '<section class="sound-download"><p>Este som não está mais disponível.</p></section>';
  return `
    <section class="sound-download">
      <div class="sound-download__identity">
        <span aria-hidden="true"></span>
        <div><small>${asset.kind === 'pad' ? `Pads ${asset.bank}` : `FX ${asset.bank}`}</small><strong>${escapeMarkup(asset.name)}</strong></div>
      </div>
      <button class="sound-download__install" type="button" data-modal-action="download-performance"${asset.assetUrl ? '' : ' disabled'}>Baixar</button>
      <div class="sound-download__progress" data-sound-download-progress aria-hidden="true"><i></i></div>
      <p class="sound-download__message" data-sound-download-message role="status" aria-live="polite">${asset.assetUrl ? (asset.byteSize ? formatBytes(asset.byteSize) : 'Pronto para baixar') : 'Arquivo ainda não publicado'}</p>
    </section>
  `;
}

function cutoffConfigTabsMarkup(active: 'velocity' | 'env-filter'): string {
  return `
    <div class="cutoff-config-tabs" role="tablist" aria-label="Settings do Cutoff">
      <button type="button" data-cutoff-config-tab="velocity" class="${active === 'velocity' ? 'is-selected' : ''}" role="tab" aria-selected="${active === 'velocity'}">Velocity</button>
      <button type="button" data-cutoff-config-tab="env-filter" class="${active === 'env-filter' ? 'is-selected' : ''}" role="tab" aria-selected="${active === 'env-filter'}">Env-Filter</button>
    </div>
  `;
}

function createBackupDownloadMarkup(sounds: readonly FixedSoundDefinition[]): string {
  const knownBytes = sounds.reduce((total, sound) => total + (sound.byteSize ?? 0), 0);
  return `
    <section class="backup-download">
      <p data-backup-download-message>
        As configurações já foram aplicadas. ${sounds.length} timbre(s) usado(s) no backup ainda não estão neste dispositivo.
        ${knownBytes > 0 ? `Download estimado: ${formatBytes(knownBytes)}.` : ''}
      </p>
      <div class="backup-download__list">
        ${sounds.map((sound) => `<span style="--sound-button-color:${escapeMarkup(sound.color)}"><i></i>${escapeMarkup(sound.name)}</span>`).join('')}
      </div>
    </section>
  `;
}

function createBankState(selectedPreset: number | null = null): BankState {
  return {
    faderMode: 'default',
    masterVolumes: Array.from({ length: MODULE_COUNT }, () => 0),
    name: '',
    selectedPreset,
    presets: Array.from({ length: PRESET_COUNT }, (_, presetIndex) => ({
      colorIndex: presetColorIndex(undefined, presetIndex + 1),
      name: 'Preset',
      modules: Array.from({ length: MODULE_COUNT }, (_, moduleIndex) => ({
        category: '',
        // Todo módulo nasce desligado: o usuário liga o que for usar.
        enabled: false,
        highNote: DEFAULT_MODULE_HIGH_NOTE,
        lowNote: DEFAULT_MODULE_LOW_NOTE,
        modulationInputEnabled: true,
        pitchBendInputEnabled: true,
        midiInputId: null,
        octaveShift: 0,
        transposeShift: 0,
        sustainInputEnabled: true,
        timbreId: null,
        timbreName: moduleEmptySoundName(moduleIndex + 1),
        timbreColor: null,
        volumeDb: 0,
        settings: createDefaultModuleSettings(moduleIndex),
      })),
    })),
  };
}

// Uma linha só: Copy/Paste, os bancos e, no app, o botão que troca os
// presets pelo Keyboard. No desktop o Keyboard fica sempre à mostra, então lá
// esse botão não existe.
function createBankNavigationMarkup(withViewToggle: boolean): string {
  const banks = BANK_IDS.map((bank) => `
    <button
      class="player-navigation__button player-navigation__bank-button${bank === 'A' ? ' is-selected' : ''}"
      type="button"
      data-action="show-bank"
      data-bank="${bank}"
      data-bank-mode-label="Default"
      aria-label="Banco ${bank}"
      aria-pressed="${bank === 'A'}"
    >${bank}</button>
  `).join('');
  return `
    <button
      class="player-navigation__button player-navigation__bank-button player-preset-copy-button"
      type="button"
      data-action="copy-preset"
      data-copy-state="idle"
      aria-label="Copiar o preset selecionado"
    >Copy</button>
    ${banks}
    ${mobilePlayer || desktopPlayer ? '' : `<button class="player-navigation__button player-navigation__bank-step" type="button" data-action="step-bank" data-direction="-1" aria-label="Banco anterior">‹</button>
    <button class="player-navigation__button player-navigation__bank-step" type="button" data-action="step-bank" data-direction="1" aria-label="Próximo banco">›</button>`}
    ${withViewToggle ? `
      <button
        class="player-navigation__button player-presets__view-button"
        type="button"
        data-action="toggle-bottom-view"
        data-bottom-view="presets"
        aria-label="Mostrando os presets. Tocar para mostrar o Keyboard"
      >Keyboard</button>
    ` : ''}
  `;
}

export function isCellularPlayerViewport(width: number, height: number, desktopRuntime: boolean): boolean {
  // O player nativo abre em paisagem. Usar o menor lado separa celulares de
  // tablets e continua correto durante a transicao de orientacao do login.
  return !desktopRuntime && Math.min(width, height) <= 520;
}

type CurveSettingKey = 'velocityCurve' | 'filterVelocityCurve' | 'ampCurve';

// Velocity, Velocity do filtro e a curva do Amp usam o mesmo editor.
function curveSettingKey(kind: ModalKind | null): CurveSettingKey {
  return kind === 'module-filter-velocity' ? 'filterVelocityCurve' : kind === 'module-amp-curve' ? 'ampCurve' : 'velocityCurve';
}

function readCurveSetting(key: CurveSettingKey, value: unknown): VelocityCurveSettings {
  return key === 'filterVelocityCurve' ? readFilterVelocityCurve(value)
    : key === 'ampCurve' ? readAmpCurve(value) : readVelocityCurveSettings(value);
}

function appearanceTarget(kind: ModalKind): AppearanceTarget {
  return kind === 'appearance-background' ? 'background' : kind === 'appearance-modules' ? 'modules' : 'fader';
}

export class PlayerScreen {
  private readonly instanceId = ++playerScreenSequence;
  private readonly desktopRuntime = isDesktopRuntime();
  private readonly cellularLayout = isCellularPlayerViewport(window.innerWidth, window.innerHeight, this.desktopRuntime);
  private readonly iosRuntime = Capacitor.isNativePlatform() && Capacitor.getPlatform() === 'ios';
  private readonly handleRootClick = (event: Event) => this.onRootClick(event);
  private readonly handleRootPointerDown = (event: PointerEvent) => this.onRootPointerDown(event);
  private readonly handleRootPointerMove = (event: PointerEvent) => this.onRootPointerMove(event);
  private readonly handleRootPointerEnd = (event: PointerEvent) => this.onRootPointerEnd(event);
  private readonly handleKnobFocusOutsidePointerDown = (event: PointerEvent) => {
    const overlay = this.root.querySelector<HTMLElement>('[data-knob-focus]');
    if (!overlay?.classList.contains('is-visible')) return;
    const target = event.target;
    if (target instanceof Element && target.closest('.knob-focus__card')) return;
    this.hideKnobFocus();
  };
  private readonly handleRootContextMenu = (event: Event) => this.onRootContextMenu(event);
  private readonly handleRootInput = (event: Event) => this.onRootInput(event);
  private readonly handlePageHide = () => this.flushPlayerStateSave(true);
  private readonly handleVisibilityChange = () => {
    if (document.visibilityState === 'hidden') {
      this.flushPlayerStateSave(true);
      return;
    }
    // iOS/Android podem suspender a rota enquanto o app fica em segundo plano.
    // Ao voltar, valide e recupere antes do próximo toque do músico.
    this.nativeEngineReady = false;
    void this.ensureNativeAudioReady().catch(() => undefined);
    void this.verifyLibraryAccess();
    // Microfone liberado nos Ajustes: o Vocoder volta a ouvir sem reabrir o app.
    if (this.voiceInputDenied) void this.updateVoiceInput();
  };
  private readonly handleModalKeydown = (event: KeyboardEvent) => this.onModalKeydown(event);
  private readonly handleDesktopPlaylistKeydown = (event: KeyboardEvent) => this.onDesktopPlaylistKeydown(event);
  private modal: HTMLElement | null = null;
  private modalTrigger: HTMLElement | null = null;
  private userPhotoCrop: {
    image: HTMLImageElement;
    canvas: HTMLCanvasElement;
    zoom: number;
    offsetX: number;
    offsetY: number;
    drag: { pointerId: number; x: number; y: number } | null;
  } | null = null;
  private tracksPanelController: TracksPanelController | null = null;
  private tabletInputKeyboardController: TabletInputKeyboardController | null = null;
  private splitTracksController: TracksPanelController | null = null;
  private outputFaderController: OutputFaderPanelController | null = null;
  private trackTransport: TrackTransportController | null = null;
  private recordingController: RecordingController | null = null;
  private cameraStage: CameraStage | null = null;
  private tracksAutoEnabled = false;
  private loopPlaylistSelected = false;
  private loopClickEnabled = true;
  private tracksLoopEnabled = false;
  private tracksActivePlaylistId: string | null = null;
  private visibleTrackSequence: LocalTrack[] = [];
  private renderedQueuedTrackName = '';
  private readonly displayedPerformanceNotes = new Map<string, number>();
  private readonly pendingKeyboardNoteStates = new Map<number, boolean>();
  private performanceDisplayFrame: number | null = null;
  private trackPlaybackSnapshot: TrackPlaybackSnapshot = {
    progress: 0,
    queueProgress: 0,
    queuedTrackId: null,
    queuedTrackName: null,
    queueSource: null,
    selectedTrackId: null,
    playingTrackId: null,
    loopPlaying: false,
    state: 'empty',
  };
  private readonly faders = new Map<number, ModuleFader>();
  private readonly soundLibrary: SoundLibraryStore;
  private readonly soundCatalog = bundledSoundCatalog;
  private readonly libraryUnlock = new LibraryUnlock();
  private libraryTermsLimit = 6;
  private libraryBlockedMessage = '';
  private soundLibraryEngine: SoundLibraryEngine;
  private installedFixedSoundIds = new Set<string>();
  // Timbres que o usuário já abriu ao menos uma vez: perdem a faixa RGB e o
  // rótulo "new". Sincroniza com a conta, então some em todos os aparelhos.
  private seenSoundIds = new Set<string>();
  private selectedCatalogSoundId: string | null = null;
  private selectedPerformanceAsset: PerformanceAssetDefinition | null = null;
  private pendingBackupDownloads: FixedSoundDefinition[] = [];
  private soundDownloadAbort: AbortController | null = null;
  // Downloads individuais entram numa fila única. Só o primeiro usa rede e
  // atualiza o banner; os demais aguardam sem fazer o nome do topo oscilar.
  private readonly activeSoundDownloads = new Map<string, {
    sound: FixedSoundDefinition;
    percentage: number | null;
    abort: AbortController;
    state: 'queued' | 'downloading';
    source: 'manual' | 'batch';
    received?: number;
    total?: number | null;
    saving?: boolean;
  }>();
  private soundDownloadQueueRunning = false;
  // Desktop: a janela do timbre abre por cima da biblioteca, como no Mac.
  private librarySoundSheetId: string | null = null;
  // Desktop: aba para onde o Voltar da janela Config devolve.
  private readonly moduleConfigReturnPages = new Map<number, ModuleSettingsPage>();
  private librarySoundSheetError = '';
  private soundDownloadBatchIds: Set<string> | null = null;
  private recentManualDownloadSoundId: string | null = null;
  private readonly fixedSoundHoldGesture = new LongPressGesture(700, 10);
  private readonly userSoundfontHoldGesture = new LongPressGesture(700, 10);
  private readonly synthPresetHoldGesture = new LongPressGesture(700, 10);
  private readonly bankHoldGesture = new LongPressGesture(560, 10);
  private readonly transportHoldGesture = new LongPressGesture(560, 10);
  private suppressTransportClickUntil = 0;
  // Segurar o Keyboard (clique direito no desktop) abre e fecha os Pads + FX no
  // lugar da playlist lateral. Só no desktop e no tablet; o toque normal
  // continua alternando Presets/Keyboard.
  private readonly keyboardHoldGesture = new LongPressGesture(560, 10);
  private suppressBottomViewClickUntil = 0;
  private padsSplitOpen = false;
  private padsViewHome: { parent: Element; next: Node | null } | null = null;
  private readonly handleTransportClickCapture = (event: Event) => {
    // Depois do toque longo que abriu o Learn, o clique que sobra não toca nem arma o REC.
    if (performance.now() < this.suppressTransportClickUntil && event.target instanceof Element
        && event.target.closest('.track-transport')) {
      event.stopPropagation();
      event.preventDefault();
    }
  };
  private readonly moduleConfigHoldGesture = new LongPressGesture(560, 10);
  private readonly noteRangeHoldGesture = new LongPressGesture(560, 10);
  private readonly moduleModulationIntensityHoldGesture = new LongPressGesture(560, 10);
  private readonly arpeggiatorRateMenuHoldGesture = new LongPressGesture(560, 10);
  private studioContextMenuCleanup: (() => void) | null = null;
  private suppressNextArpeggiatorDivisionClick = false;
  private suppressNextFixedSoundClick = false;
  private suppressNextUserSoundfontClick = false;
  private suppressNextSynthPresetClick = 0;
  private missingUserSoundfonts: MissingUserSoundfont[] = [];
  private readonly trackLibrary: TrackLibraryStore;
  private readonly effectAudioLibrary: EffectAudioStore;
  // Cada pad reaproveita a URL do arquivo, mas pode ter várias vozes tocando
  // juntas no Gate + Infinite Release.
  private readonly effectPadAudio = new Map<string, {
    url: string;
    objectUrl: boolean;
    voices: Set<HTMLAudioElement>;
  }>();
  private readonly effectAudioBaseGain = new WeakMap<HTMLAudioElement, number>();
  private effectAudioContext: AudioContext | null = null;
  private effectMeterSilentTap: GainNode | null = null;
  private readonly effectAudioAnalysers = new Map<HTMLAudioElement, {
    source: MediaElementAudioSourceNode;
    splitter: ChannelSplitterNode;
    analysers: [AnalyserNode, AnalyserNode];
  }>();
  private readonly effectMeterBuffers: [Float32Array<ArrayBuffer>, Float32Array<ArrayBuffer>] = [
    new Float32Array(2048), new Float32Array(2048),
  ];
  private readonly metronome = new MetronomeEngine(() => this.renderMetronomeState());
  private readonly patternPlayback = new PatternPlaybackController(
    (moduleNumber) => this.createPatternPlaybackSnapshot(moduleNumber),
    (_moduleNumber, slot, status, note, velocity) => this.sendNativeMidi(slot, status, note, velocity),
    (moduleNumber, step) => this.renderPatternPulse(moduleNumber, step),
  );
  private readonly midiInput = new MidiInputService((input) => {
    this.handleMidiNote(input);
  }, (input) => {
    this.handleMidiControlChange(input);
  }, () => {
    this.syncKeyboardExpressionInput();
    if (this.currentModalKind === 'app-settings-midi' && this.modal) {
      this.refreshMidiDeviceOptions(this.modal);
    } else if (this.currentModalKind === 'module-settings' && this.modal) {
      this.refreshModuleMidiOptions(this.modal, this.currentModalModuleNumber);
    }
  }, (input) => {
    this.handleMidiPitchBend(input);
  }, (input) => {
    // Modo 2 · MX61: os presets não vêm mais mapeados; cada um é aprendido no Learn
    // com o Program Change e o banco que o MX61 envia (receiveProgramChange).
    this.receiveProgramChange(input);
  });
  private mounted = false;
  private logoutBusy = false;
  private pendingNoteLearn: PendingNoteLearn | null = null;
  private pendingBankEdit: BankId | null = null;
  private pendingEffectBankEdit: EffectBankId | null = null;
  private moduleConfigCopySource: number | null = null;
  private moduleFavorites: ModuleFavorite[] = [];
  private presetFavorites: PresetFavorite[] = [];
  /** Biblioteca: categoria escolhida na segunda coluna (null = a do timbre do módulo) e Timbres/Presets em Favorites. */
  private librarySection: number | null = null;
  private favoritesKind: FavoritesKind = 'timbres';
  /** Botão View da biblioteca: verde = coluna de categorias; amarelo = faixas (o jeito antigo). Vai no backup. */
  private libraryLayout: LibraryLayout = 'split';
  private suppressNextBankClick = false;
  private suppressNextModuleConfigClick = false;
  private suppressNextNoteRangeClick = false;
  private suppressNextModuleModulationClick: HTMLButtonElement | null = null;
  private suppressNextNoiseClick: HTMLButtonElement | null = null;
  private presetHoldGesture: PresetHoldGesture | null = null;
  private tracksHoldGesture: TracksHoldGesture | null = null;
  private capturedTracksPointer: { button: HTMLButtonElement; pointerId: number } | null = null;
  private outputFaderDrag: OutputFaderDrag | null = null;
  private metronomeFaderDrag: MetronomeFaderDrag | null = null;
  private eqBandDrag: EqBandDrag | null = null;
  private knobDrag: KnobDrag | null = null;
  // Um por dedo: no Hammond de verdade dá pra puxar vários drawbars ao mesmo
  // tempo, então isPrimary não vale aqui — cada ponteiro tem sua própria entrada.
  private readonly organDrawbarDrags = new Map<number, { track: HTMLElement; moduleNumber: number }>();
  // Página aberta no Config. O topo e o rodapé do painel não mudam; só o miolo.
  // Cada módulo lembra a própria página; abrir outro módulo começa na primeira.
  private synthPage = 0;
  private moduleConfigPage: ModuleSettingsPage = 'envelope';
  private readonly moduleConfigPages = new Map<number, ModuleSettingsPage>();
  // Página de performance aberta no lugar do workspace (Velocity, Amp ou Glide), como no Mac.
  private modulePerformanceSection: PerformanceSection | null = null;
  // Config aberto por cima de uma página de performance: o Voltar dele volta para ela.
  private modulePerformanceBeforeConfig: PerformanceSection | null = null;
  // O visor flutuante do knob fica mais um instante depois que o dedo sai:
  // dá para soltar e voltar a arrastar sem recomeçar o gesto.
  private knobFocusHideTimer: number | null = null;
  private knobFocusInput: HTMLInputElement | null = null;
  private tempoDrag: { button: HTMLButtonElement; pointerId: number; startY: number; startX: number;
    startBpm: number; moved: boolean; held: boolean } | null = null;
  private lastDelayTapAt: number | null = null;
  private performanceKeyboard: PerformanceKeyboardController | null = null;
  // Teclados das telas do B3 e do Synth; `midi`: acende as notas do controlador (manual de cima e o do Synth).
  private editorKeyboards: { controller: PerformanceKeyboardController; midi: boolean }[] = [];
  // Abas UPPER/LOWER do B3: só trocam quais drawbars aparecem; voltam ao UPPER ao abrir o órgão.
  private organEditingLower = false;
  private computerKeyboard: ComputerKeyboardController | null = null;
  private keyboardMidiRouter: KeyboardMidiRouter | null = null;
  private keyboardExpression: KeyboardExpressionController | null = null;
  private keyboardExpressionRouteKey = '';
  private readonly keyboardSettingsHoldGesture = new LongPressGesture();
  // Toque longo no botão Mono/Poly: abre Legato + tempo do Portamento.
  private readonly voiceModeHoldGesture = new LongPressGesture();
  private suppressNextVoiceModeClick = false;
  private suppressNextKeyboardViewClick = false;
  private readonly outputFaderLearnGesture = new LongPressGesture(2_000);
  private readonly metronomeFaderLearnGesture = new LongPressGesture(2_000);
  private readonly ccControlHoldGesture = new LongPressGesture();
  // Módulos cujos botões Oct estão na página Trs (toque longo alterna).
  private readonly transposePages = new Set<number>();
  // Módulos com o MOD virado para BEND (segurar o MOD vira a página e segurar de novo volta).
  private readonly bendPages = new Set<number>();
  private readonly knobCcLearnGesture = new LongPressGesture(2_000, 8);
  private readonly faderDoubleTap = new DoubleTapTracker();
  private bankClipboard: { source: BankId; bank: BankState; mappings: PresetFaderMapping[][] } | null = null;
  private presetClipboard: {
    preset: PresetState;
    mappings: PresetFaderMapping[];
    bank: BankId;
    presetNumber: number;
  } | null = null;
  private readonly metronomeHoldGesture = new LongPressGesture();
  private readonly tempoHoldGesture = new LongPressGesture();
  private readonly keyboardAccentGesture = new LongPressGesture(520, 8);
  private pendingCcLearn: CcLearnTarget | null = null;
  private pendingCcController: number | null = null;
  private pendingCcSource: CcSource | null = null;
  private pendingCcProgram = false;
  private pendingCcNote = false;
  private lastBlockedNotesKey = '';
  private pendingCcInverted = false;
  private pendingCcMinimumPercent = 0;
  private pendingCcMaximumPercent = 100;
  private pendingCcLimitEndpoint: 'minimum' | 'maximum' = 'maximum';
  private pendingCcClear: CcLearnTarget | null = null;
  private readonly ccMappings = new Map<string, number>();
  private appleSettings?: Record<string, unknown>;
  private appleMidi?: Record<string, unknown>;
  private appleDrummer?: Record<string, unknown>;
  // Bronze Drummer (Windows/macOS antigo): kits por módulo (índice do motor = módulo - 1).
  private readonly drummer: DrummerController | null = desktopPlayer && DrummerController.available()
    ? new DrummerController({
      libraryUnlocked: () => this.libraryUnlock.unlocked,
      moduleReceives: (index) => this.drummerModuleReceives(index),
    })
    : null;
  private drummerEditor: DrummerEditor | null = null;
  private drummerStateReady = false;
  private readonly ccMappingOptions = new Map<string, CcMappingOptions>();
  private readonly ccMappingSources = new Map<string, CcSource>();
  private readonly lastCcValues = new Map<string, { value: number; receivedAt: number }>();
  private effectEditHoldGesture: EffectEditHoldGesture | null = null;
  private effectEditMode = false;
  private pressedKeyboardKey: { button: HTMLButtonElement; pointerId: number } | null = null;
  // Toque longo no botão que abre a biblioteca/organ/synth de um módulo:
  // solo único, o módulo soado ganha contorno RGB e os outros ficam P&B.
  private moduleSoloHoldGesture: ModuleSoloHoldGesture | null = null;
  private soloedModuleNumber: number | null = null;
  private suppressNextModuleSoundClick = false;
  private suppressNextPresetClick = false;
  private suppressNextEffectBankClick = false;
  private suppressNextMetronomeClick = false;
  private suppressNextTempoClick = false;
  private suppressNextCcControlClick: HTMLElement | null = null;
  private modalHistory: ModalRoute[] = [];
  /** Android celular: a janela de desbloquear a biblioteca gira a tela para vertical (o teclado em paisagem cobre tudo). */
  private unlockPortrait = false;
  private unlockOrientationTimer: number | null = null;
  private currentModalKind: ModalKind | null = null;
  private currentModalModuleNumber: number | null = null;
  private stateChangedBeforeRestore = false;
  private nativeSyncTimer: number | null = null;
  private nativeSyncInFlight = false;
  private nativeSyncRequested = false;
  private audioDeviceMonitorTimer: number | null = null;
  private effectAudioRecoveryTimer: number | null = null;
  private selectedAudioDeviceMissCount = 0;
  private moduleMeterTimer: number | null = null;
  private ramMeterTimer: number | null = null;
  private readonly moduleMeterDb = Array.from({ length: MODULE_COUNT }, () => [MODULE_FADER_MIN_DB, MODULE_FADER_MIN_DB]);
  private readonly outputMeterFills = new Map<string, HTMLElement[]>();
  private readonly outputMeterDb: Record<string, number[]> = {
    music: [-60, -60], pads: [-60, -60], effects: [-60, -60], click: [-60, -60], modules: [-60, -60],
  };
  private readonly compressorMeterDb = [-60, -60];
  private renderedAnalysisModuleIndex: number | null = null;
  private playerStateSaveTimer: number | null = null;
  private playerStateDirty = false;
  private nativeEngineSyncQueue: Promise<void> = Promise.resolve();
  private liveMidiEnabled = false;
  private nativeRecoveryPromise: Promise<void> | null = null;
  private nativeSoundfontSyncQueue: Promise<void> = Promise.resolve();
  private soundfontSelectionRevision = 0;
  private nativeBootPromise: Promise<void> = Promise.resolve();
  private catalogReady: Promise<void> = Promise.resolve();
  private nativeEngineReady = false;
  private nativeEngineSyncError: unknown = null;
  private nativeAudioOutputSync: Promise<void> = Promise.resolve();
  private audioRestartOverlay: HTMLElement | null = null;
  private audioRestartFeedbackDepth = 0;
  private readonly nativeLoadedTimbres: (string | null)[] = Array.from({ length: MODULE_COUNT }, () => null);
  private nativePresetTransitionPending = false;
  private nativePresetTransitionInFlight = false;
  private readonly pendingPatternTransitionReleases = new Map<string, DetachedPatternNote>();
  private selectedMidiInputIds: (string | null)[] = [null, null, null];
  // Display de acordes na área da logo (clique direito liga/desliga, como no Mac):
  // só o MIDI 1; soltar as teclas mantém o último acorde e o sustain segura as notas.
  private showChords = readChordDisplayPreference();
  private readonly chordNotes = new Map<number, number>();
  private readonly chordSustained = new Set<number>();
  private chordPedal = false;
  private readonly audioOutput = new AudioOutputService();
  private audioDevices: AudioOutputDevice[] = [];
  private selectedAudioDeviceId = '';
  // Entrada de voz do Vocoder: escolha do aparelho (não vai no preset nem no backup). Vazio = padrão, -1 = todos os canais.
  private audioInputDevices: NativeAudioInputDevice[] = [];
  private selectedAudioInputId = readStoredText(VOICE_INPUT_DEVICE_KEY);
  private selectedAudioInputChannel = readVoiceInputChannel();
  private voiceInputOpen = false;
  private voiceInputDenied = false;
  private voiceInputAsked = false;
  private voiceInputBusy = false;
  private voiceInputStale = false;
  /** Timbre de cada módulo na última vez que os SF2 terminaram de carregar (achado ou não). */
  private readonly settledTimbres: (string | null)[] = [];
  private vocoderLibrarySection: string | null = null;
  private openedAudioDevice: { id: string; channels: number } | null = null;
  private audioRouting: AudioBusRouting = { ...DEFAULT_AUDIO_ROUTING };
  private bufferSize: BufferSize = DEFAULT_BUFFER_SIZE;
  private sampleRate: SampleRate = DEFAULT_SAMPLE_RATE;
  private lastProcessCpuReadAt = 0;
  private compatibilityMode: PresetCompatibilityMode = 0;
  private seamlessPresetSwitching = false;
  // Modo Lite: as teclas do teclado param de acender ao toque. É o que pesa
  // num iPad antigo, e ele não convive com a troca de preset sem corte.
  private liteMode = false;
  private bottomView: PlayerBottomView = 'presets';
  private keyboardMidiSlot = 1;
  private keyboardStyle: PerformanceKeyboardStyle = mobilePlayer ? 'black' : 'standard';
  private pendingCompatibilityMode: PresetCompatibilityMode | null = null;
  // Controles de entrada globais: são somados antes da distribuição para os
  // módulos e nunca alteram o Oct particular salvo em cada um.
  private globalOctaveShift = 0;
  private globalTransposeSemitones = 0;
  // Somente os oito módulos: Mono soma L+R e duplica a soma em cada canal da
  // rota escolhida. Playlist, pads, efeitos e metrônomo não usam este estado.
  private moduleOutputMono = false;
  // Velocity Global (como o workspace.globalVelocity do Swift): fora dos presets.
  private globalVelocityCurve: GlobalVelocityCurve | null = null;
  private outputLevels: OutputLevels = { ...DEFAULT_OUTPUT_LEVELS };
  private outputEnabled: OutputEnabledState = { ...DEFAULT_OUTPUT_ENABLED };
  private activeView: PlayerView = 'bank';
  private activeBank: BankId = 'A';
  private activePadBank: PadBankId = 'A';
  private padLowCutHz = 20;
  private padHighCutHz = 20_000;
  private activeEffectBank: EffectBankId = '1';
  private readonly padBankSelections = new Map<PadBankId, string | null>(
    PAD_BANK_IDS.map((bank) => [bank, null]),
  );
  private readonly effectPadStates = new Map<EffectBankId, EffectPadState[]>(
    EFFECT_BANK_IDS.map((bank) => [bank, createEffectPadStates(bank)]),
  );
  private readonly effectBankNames = new Map<EffectBankId, string>(
    EFFECT_BANK_IDS.map((bank) => [bank, bank === '1' ? 'Church' : `FX ${bank}`]),
  );
  // A configuração sonora do Organ pertence ao instrumento, não ao preset.
  // Os estados do módulo (ON/OFF, volume, oitava, MIDI e faixa de notas)
  // continuam nos presets; drawbars, rotary e os demais parâmetros internos
  // compartilham esta única configuração em todos os bancos.
  private organGlobalSettings: Record<string, unknown> = createDefaultModuleSettings(6);
  private readonly bankStates = new Map<BankId, BankState>(
    BANK_IDS.map((bank) => [bank, createBankState(bank === 'A' ? 1 : null)]),
  );

  constructor(
    private readonly root: HTMLElement,
    private readonly account: HookKeysAccount,
    private readonly onLogout: LogoutCallback,
    private readonly accountControls: AccountControls | null,
    private readonly playerState: PlayerStateService,
    private readonly playerBackup: PlayerBackupService,
    private readonly storageOwner = account.email,
  ) {
    this.soundLibrary = new SoundLibraryStore(storageOwner);
    this.soundLibraryEngine = this.createSoundLibraryEngine(this.soundCatalog);
    this.trackLibrary = new TrackLibraryStore(storageOwner);
    this.effectAudioLibrary = new EffectAudioStore(storageOwner);
    this.linkOrganSettingsToGlobal();
    applyAppearance();
  }

  /** Config › Background / Fader: grava a cor, aplica na hora e marca a escolhida. */
  private chooseAppearanceColor(modal: HTMLElement, target: AppearanceTarget, color: string): void {
    setAppearanceColor(target, color);
    const chosen = color.toLowerCase();
    for (const swatch of modal.querySelectorAll<HTMLButtonElement>('.appearance-swatch')) {
      const selected = swatch.dataset.appearanceColor === chosen;
      swatch.classList.toggle('is-selected', selected);
      swatch.setAttribute('aria-pressed', String(selected));
    }
    const custom = modal.querySelector<HTMLInputElement>('[data-appearance-custom]');
    if (custom && custom.value.toLowerCase() !== chosen) custom.value = chosen;
  }

  mount(): void {
    if (this.mounted) return;
    this.mounted = true;

    const moduleDivider = mobilePlayer ? '<span class="player-module-divider" aria-hidden="true"></span>' : '';
    const modules = moduleNumbers.map(createModuleMarkup).join(moduleDivider);
    const stereoControl = `<button
                class="player-global-pitch__button player-global-pitch__output-mode${this.moduleOutputMono ? ' is-mono' : ''}"
                type="button"
                data-action="toggle-module-output-mode"
                aria-pressed="${this.moduleOutputMono}"
                aria-label="Saída dos módulos em ${this.moduleOutputMono ? 'Mono dual' : 'Stereo'}. Alternar para ${this.moduleOutputMono ? 'Stereo' : 'Mono dual'}"
              >${this.moduleOutputMono ? 'MONO' : 'STEREO'}</button>`;
    const settingsControl = `<button
                class="player-navigation__button player-navigation__settings-button"
                type="button"
                data-action="open-app-settings"
                aria-label="Settings do aplicativo"
              ><svg class="player-header-icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M9.88 4.60 L10.32 1.94 L13.68 1.94 L14.12 4.60 L15.73 5.27 L17.92 3.70 L20.30 6.08 L18.73 8.27 L19.40 9.88 L22.06 10.32 L22.06 13.68 L19.40 14.12 L18.73 15.73 L20.30 17.92 L17.92 20.30 L15.73 18.73 L14.12 19.40 L13.68 22.06 L10.32 22.06 L9.88 19.40 L8.27 18.73 L6.08 20.30 L3.70 17.92 L5.27 15.73 L4.60 14.12 L1.94 13.68 L1.94 10.32 L4.60 9.88 L5.27 8.27 L3.70 6.08 L6.08 3.70 L8.27 5.27Z"/><circle cx="12" cy="12" r="3.2"/></svg></button>`;

    this.root.innerHTML = `
      <main class="app-screen player-screen player-screen--tablet${this.cellularLayout ? ' player-screen--cellular' : ''} is-bank-view" data-player-screen="${this.instanceId}">
        <div class="player-primary">
          <div class="player-top-transport">
            <div class="player-top-brand-actions">
              <button
                class="player-brand${this.showChords ? ' is-chords' : ''}"
                type="button"
                data-action="open-about"
                aria-label="Mostrar ou ocultar playlist lateral"
              >
                <img class="player-brand__image" src="/assets/icons/256x256.png" alt="">
                <span class="player-brand__name"><strong>Bronze</strong> Keys</span>
                <output class="player-brand__chord" data-brand-chord aria-label="Display de acordes">–</output>
              </button>
            </div>
            ${createTrackTransportMarkup()}
            <section class="track-download" data-track-download role="status" aria-live="polite" hidden>
              <strong>Baixando pacote</strong>
              <span data-track-download-name></span>
              <div class="track-download__progress" aria-hidden="true"><i></i></div>
              <output data-track-download-percent>0%</output>
            </section>
            <div class="player-global-pitch" role="group" aria-label="Oitava e transpose gerais">
              ${this.cellularLayout ? `
              <button
                class="player-global-pitch__button player-global-pitch__menu-button${this.globalOctaveShift || this.globalTransposeSemitones ? ' is-octave-active' : ''}"
                type="button"
                data-action="global-pitch-menu"
                aria-haspopup="dialog"
                aria-label="OCT/TRS: Oct ${this.globalOctaveShift}, Trs ${this.globalTransposeSemitones}"
              >OCT/TRS</button>` : `
              <div class="player-global-pitch__group" aria-label="Oitava geral">
                <button
                  class="player-global-pitch__button"
                  type="button"
                  data-action="global-octave-down"
                  aria-label="Descer uma oitava na entrada geral. Ajuste atual: ${this.globalOctaveShift}"
                >${this.globalOctaveShift < 0 ? `OCT −${Math.abs(this.globalOctaveShift)}` : 'OCT −'}</button>
                <button
                  class="player-global-pitch__button"
                  type="button"
                  data-action="global-octave-up"
                  aria-label="Subir uma oitava na entrada geral. Ajuste atual: ${this.globalOctaveShift}"
                >${this.globalOctaveShift > 0 ? `OCT +${this.globalOctaveShift}` : 'OCT +'}</button>
              </div>
              <span class="player-global-pitch__separator" aria-hidden="true">|</span>
              <div class="player-global-pitch__group" aria-label="Transpose geral">
                <button
                  class="player-global-pitch__button"
                  type="button"
                  data-action="global-transpose-down"
                  aria-label="Descer um semitom o transpose geral. Ajuste atual: ${this.globalTransposeSemitones}"
                >${this.globalTransposeSemitones < 0 ? `TRS −${Math.abs(this.globalTransposeSemitones)}` : 'TRS −'}</button>
                <button
                  class="player-global-pitch__button"
                  type="button"
                  data-action="global-transpose-up"
                  aria-label="Subir um semitom o transpose geral. Ajuste atual: ${this.globalTransposeSemitones}"
                >${this.globalTransposeSemitones > 0 ? `TRS +${this.globalTransposeSemitones}` : 'TRS +'}</button>
              </div>
              `}
              <span class="player-global-pitch__separator" aria-hidden="true">|</span>
              ${mobilePlayer || desktopPlayer ? '' : `${stereoControl}
              <span class="player-global-pitch__separator" aria-hidden="true">|</span>`}
              <button
                class="player-global-pitch__button player-panic-button"
                type="button"
                data-action="panic"
                aria-label="Panic: interromper imediatamente todas as notas"
              >PANIC</button>
            </div>
            <div class="player-top-actions">
              ${mobilePlayer || desktopPlayer ? '' : settingsControl}
              ${this.desktopRuntime ? `
              <div class="player-cpu-meter" role="status" data-cpu-meter
                title="Uso de CPU somente do processo Bronze Keys">
                <small>CPU</small>
                <strong data-cpu-meter-value>--</strong>
              </div>` : ''}
              ${this.desktopRuntime || Capacitor.isNativePlatform() ? `
              <div class="player-cpu-meter player-ram-meter" role="status" data-ram-meter
                title="Memória usada no aparelho">
                <small>RAM</small>
                <strong data-ram-meter-value>--</strong>
              </div>` : ''}
            </div>
          </div>

          <header class="player-header">
          <nav class="player-navigation" aria-label="Áreas e bancos">
            <button
              class="player-navigation__button player-navigation__pads-button"
              type="button"
              data-action="show-pads-effects"
              data-default-label="${PADS_EFFECTS_LABEL}"
              aria-pressed="false"
            ><span class="player-navigation__pads-label">${PADS_EFFECTS_LABEL}</span></button>
            ${mobilePlayer || desktopPlayer ? stereoControl : ''}
            <section class="player-header-knobs" aria-label="Volumes principais">
              ${createOutputKnobMarkup('music', 'Playlist', this.outputLevels.music)}
              ${createOutputKnobMarkup('pads', 'Pads', this.outputLevels.pads)}
              ${createOutputKnobMarkup('effects', 'Efects', this.outputLevels.effects)}
              ${createMetronomeKnobMarkup(this.metronome.getVolume())}
              ${createOutputKnobMarkup('master', 'Módulos', this.outputLevels.master)}
            </section>
          </nav>

          <div class="player-account">
            ${mobilePlayer || desktopPlayer ? `<div class="player-transport-signature">
              <span>Compasso</span>
              <div>
                <select data-transport-signature="numerator" aria-label="Numerador do compasso">
                  ${Array.from({ length: 16 }, (_, index) => `<option>${index + 1}</option>`).join('')}
                </select>
                <span aria-hidden="true">/</span>
                <select data-transport-signature="denominator" aria-label="Denominador do compasso">
                  ${Array.from({ length: 16 }, (_, index) => `<option>${index + 1}</option>`).join('')}
                </select>
              </div>
            </div>` : ''}
            <button class="player-metronome-button" type="button" data-action="toggle-metronome" aria-pressed="false" aria-label="Ligar metrônomo">
              <svg viewBox="0 0 36 27" fill="none" stroke="currentColor" stroke-width="2.9" stroke-linejoin="round" stroke-linecap="round" aria-hidden="true">
                <path d="M7.4 19.6 16.2 2.6a2 2 0 0 1 3.6 0l8.8 17"/>
                <rect x="1.4" y="19.4" width="33.2" height="6.2" rx="3.1"/>
                <path d="M18 6.6v6.8M23.6 19.4 3.4 5.4"/>
              </svg>
            </button>
            <div class="player-tempo-stepper" aria-label="Controle de BPM">
              <button class="player-tempo-step" type="button" data-action="adjust-tempo" data-tempo-step="-0.5" aria-label="Diminuir BPM em 0,5">−</button>
              <button class="player-tempo-button" type="button" data-action="tap-tempo" aria-label="Tap Tempo. 120 BPM">
                <strong data-metronome-bpm>120</strong><span>BPM</span>
              </button>
              <button class="player-tempo-step" type="button" data-action="adjust-tempo" data-tempo-step="0.5" aria-label="Aumentar BPM em 0,5">+</button>
            </div>
            ${mobilePlayer || desktopPlayer ? settingsControl : ''}
          </div>
          </header>

          <div class="player-bank-view player-bank-view--combined${this.cellularLayout ? ' player-bank-view--cellular' : ''}" data-player-view="bank">
            <section class="player-workspace" aria-label="Módulos de timbre do Banco A">
              <div class="player-modules-row">${modules}</div>
            </section>

            <section class="player-presets player-presets--combined${this.cellularLayout ? ' player-presets--cellular' : ''}" data-player-bottom-panel aria-label="${this.cellularLayout ? 'Presets' : 'Presets e Keyboard'}">
              <nav class="player-presets__header" aria-label="Bancos e presets">
                ${createBankNavigationMarkup(true)}
              </nav>
              <div class="player-presets__grid">${createPresetRowsMarkup(1)}</div>
              ${createPerformanceKeyboardMarkup(this.keyboardStyle)}
            </section>
          </div>

          ${createPadsEffectsMarkup()}

        </div>

        <p class="player-screen__status" role="status" aria-live="polite"></p>
      </main>
      <div class="knob-focus" data-knob-focus aria-hidden="true">
        <div class="knob-focus__card">
          <strong data-knob-focus-label></strong>
          <div class="knob-focus__controls">
            <div class="knob-focus__stepper" aria-label="Ajuste fino do parâmetro">
              <button type="button" data-knob-focus-step="1" aria-label="Aumentar um passo">+</button>
              <button type="button" data-knob-focus-step="-1" aria-label="Diminuir um passo">−</button>
            </div>
            <canvas class="knob-focus__dial" data-knob-focus-dial aria-hidden="true"></canvas>
            <div class="knob-focus__fader" aria-label="Ajuste vertical do parâmetro">
              <input type="range" min="0" max="100" step="1" value="0" data-knob-focus-fader>
            </div>
          </div>
          <output data-knob-focus-value></output>
        </div>
      </div>
    `;
    // Settings e nome do timbre encolhem para caber, como no Mac (minimumScaleFactor).
    watchModuleLabels(this.root);
    for (const meter of this.root.querySelectorAll<HTMLElement>('[data-output-meter]')) {
      const bus = meter.dataset.outputMeter!;
      this.outputMeterFills.set(bus, Array.from(meter.querySelectorAll<HTMLElement>('[data-output-meter-channel]')));
      this.outputMeterDb[bus] = [-60, -60];
    }
    for (const faderRoot of this.root.querySelectorAll<HTMLElement>('[data-module-fader]')) {
      const moduleNumber = Number.parseInt(faderRoot.dataset.moduleFader ?? '', 10);
      if (!Number.isInteger(moduleNumber)) continue;
      const fader = new ModuleFader(
        faderRoot,
        moduleNumber,
        (valueDb) => {
          this.saveActivePresetState();
          this.markPlayerStateChanged(false);
          if (this.nativePresetTransitionPending || this.nativePresetTransitionInFlight) {
            this.scheduleNativeEngineSync();
            return;
          }
          void hookKeysNative.setModuleGain(moduleNumber - 1, valueDb).catch(() => {
            this.scheduleNativeEngineSync();
          });
        },
        (targetModuleNumber, trigger) => {
          this.openCcLearn({ kind: 'module-volume', moduleNumber: targetModuleNumber }, trigger);
        },
      );
      fader.setLite(this.liteMode);
      fader.mount();
      this.faders.set(moduleNumber, fader);
    }
    this.keyboardMidiRouter = new KeyboardMidiRouter(
      () => keyboardMidiRoute(this.keyboardMidiSlot, this.selectedMidiInputIds, this.midiInput.getInputDevices().length),
      (slot, status, note, velocity) => {
        this.sendNativeMidi(slot, status, note, velocity);
        if ((status & 0xf0) === 0xb0 && note === 1) {
          this.receiveRotaryModulation(velocity, slot === 3 ? null : this.selectedMidiInputIds[slot] ?? null);
        }
      },
    );
    const keyboardRoot = this.root.querySelector<HTMLElement>('[data-performance-keyboard]');
    if (keyboardRoot) {
      this.performanceKeyboard = new PerformanceKeyboardController(
        keyboardRoot,
        () => this.selectBottomView('presets'),
        this.screenKeyboardNote,
      );
      this.performanceKeyboard.mount();
      this.keyboardExpression = new KeyboardExpressionController(keyboardRoot, (kind, value, active) => {
        if (kind === 'pitch') this.keyboardMidiRouter?.pitchBend(value, active);
        else this.keyboardMidiRouter?.modulation(value, active);
      });
      this.keyboardExpression.mount();
      this.syncKeyboardExpressionInput();
    }
    if (this.desktopRuntime) {
      this.computerKeyboard = new ComputerKeyboardController((noteNumber, pressed, velocity) => {
        const inputId = this.keyboardMidiRouter?.note(noteNumber, pressed, velocity) ?? null;
        this.updatePerformanceNoteDisplay(`computer:${noteNumber}`, noteNumber, pressed);
        const detail = { channel: 1, inputId, noteNumber, pressed, velocity };
        this.patternPlayback.handleInput(detail);
        window.dispatchEvent(new CustomEvent('hookkeys:performance-note', { detail }));
      });
      this.computerKeyboard.mount();
    }
    this.trackTransport = new TrackTransportController(
      this.root,
      this.trackLibrary,
      (snapshot) => this.handleTrackPlaybackSnapshot(snapshot),
      (message) => this.setStatus(message),
      hookKeysNative.tracksAvailable() ? new NativeTrackPlayer(hookKeysNative.trackBridge) : null,
      async () => {
        this.metronome.stop();
        await this.metronome.syncNativeState();
      },
      (trigger) => this.openModal('tracks', null, trigger),
    );
    this.trackTransport.setLoopClickEnabled(this.loopClickEnabled);
    this.trackTransport.mount();
    this.mountCameraButton();
    this.syncRecordingAvailability();
    if (this.desktopRuntime) {
      document.addEventListener('keydown', this.handleDesktopPlaylistKeydown);
    }
    this.applyMusicOutput();
    this.root.addEventListener('click', this.handleRootClick);
    this.root.addEventListener('pointerdown', this.handleRootPointerDown);
    this.root.addEventListener('pointermove', this.handleRootPointerMove);
    this.root.addEventListener('pointerup', this.handleRootPointerEnd);
    this.root.addEventListener('pointercancel', this.handleRootPointerEnd);
    document.addEventListener('pointerdown', this.handleKnobFocusOutsidePointerDown, true);
    this.root.addEventListener('contextmenu', this.handleRootContextMenu);
    this.root.addEventListener('click', this.handleTransportClickCapture, true);
    this.root.addEventListener('input', this.handleRootInput);
    window.addEventListener('pagehide', this.handlePageHide);
    document.addEventListener('visibilitychange', this.handleVisibilityChange);
    this.midiInput.mount();
    this.catalogReady = this.refreshSoundCatalog();
    void this.catalogReady.then(() => this.verifyLibraryAccess());
    void this.catalogReady.catch(() => undefined);
    this.renderMetronomeState();
    this.renderBottomView();
    const restorePromise = this.restoreSavedPlayerState();
    void restorePromise.finally(() => {
      this.playerBackup.start(() => this.createBackupState());
    });
    const initializePromise = restorePromise.then(async () => {
      await hookKeysNative.setLiteMode(this.liteMode);
      return hookKeysNative.initialize(this.bufferSize, this.sampleRate);
    });
    this.nativeBootPromise = Promise.all([
      initializePromise,
      restorePromise.catch(() => undefined),
    ]).then(async ([ready]) => {
      if (!ready || !this.mounted) {
        if (this.mounted && hookKeysNative.isAvailable()) {
          this.setStatus('A saída de áudio ainda não ficou disponível. Tentando recuperar...');
        }
        return;
      }
      await this.applyNativeAudioOutput();
      if (!this.mounted) return;
      this.applySelectedMidiInputs();
      await this.syncNativeEngine();
    });
    this.scheduleAudioDeviceMonitor();
    this.scheduleModuleMeters();
    this.scheduleRamMeter(0);
  }

  // A RAM muda devagar (carregar SF2, músicas): uma leitura a cada 2 s basta e
  // não disputa a thread com os medidores de nível.
  private scheduleRamMeter(delay = 2_000): void {
    if (!this.mounted || (!this.desktopRuntime && !Capacitor.isNativePlatform())) return;
    if (this.ramMeterTimer !== null) window.clearTimeout(this.ramMeterTimer);
    this.ramMeterTimer = window.setTimeout(async () => {
      this.ramMeterTimer = null;
      if (document.visibilityState !== 'hidden') {
        const usage = await hookKeysNative.memoryUsage();
        if (!this.mounted) return;
        if (usage) this.renderRamMeter(usage);
      }
      this.scheduleRamMeter(this.liteMode && !this.desktopRuntime ? 5_000 : 2_000);
    }, delay);
  }

  // A RAM do aparelho vive alta (o sistema usa de sobra o que está livre), por
  // isso o amarelo e o vermelho só aparecem bem no fim.
  private renderRamMeter(usage: { percent: number; usedBytes: number; limitBytes: number }): void {
    const meter = this.root.querySelector<HTMLElement>('[data-ram-meter]');
    const value = meter?.querySelector<HTMLElement>('[data-ram-meter-value]');
    if (!meter || !value) return;
    const percent = Math.min(100, Math.max(0, usage.percent));
    const text = `${Math.round(percent)}%`;
    if (value.textContent !== text) value.textContent = text;
    const label = usage.limitBytes > 0
      ? `Memória usada no aparelho: ${formatGigabytes(usage.usedBytes)} de ${formatGigabytes(usage.limitBytes)}`
      : 'Memória usada no aparelho';
    meter.title = label;
    meter.setAttribute('aria-label', `${label} (${text})`);
    // Barrinha embaixo do valor, com as mesmas faixas de cor do Mac (âmbar > 65%, vermelho > 85%).
    meter.style.setProperty('--usage', (percent / 100).toFixed(3));
    meter.classList.toggle('is-critical', percent > 85);
    meter.classList.toggle('is-warning', percent > 65 && percent <= 85);
  }

  private scheduleModuleMeters(): void {
    if (!this.mounted || !hookKeysNative.isAvailable()) return;
    this.moduleMeterTimer = window.setTimeout(async () => {
      this.moduleMeterTimer = null;
      try {
        if (document.visibilityState !== 'hidden' && this.nativeEngineReady) {
          const analysisModuleIndex = this.getCompressorAnalysisModuleIndex();
          const [peaks, analysis] = await Promise.all([
            hookKeysNative.moduleMeterLevels(),
            analysisModuleIndex === null
              ? Promise.resolve<number[]>([])
              : hookKeysNative.moduleAnalysis(analysisModuleIndex),
          ]);
          if (!this.mounted) return;
          for (const index of moduleIndices) {
            const displayed = [0, 1].map((channel) => {
              // Os módulos 9 e 10 (posições 8 e 9) vêm depois dos outros níveis do motor.
              const peak = peaks[(index < 8 ? index * 2 : 24 + (index - 8) * 2) + channel] ?? 0;
              // O preenchimento é limitado a 0 dB no fader, mas o valor bruto
              // precisa continuar disponível para detectar clipping real.
              const db = peak > 0 ? Math.max(MODULE_FADER_MIN_DB, 20 * Math.log10(peak)) : MODULE_FADER_MIN_DB;
              // Fast attack, smooth release; only the UI is smoothed.
              const previous = this.moduleMeterDb[index]?.[channel] ?? MODULE_FADER_MIN_DB;
              return Math.max(db, previous - 3);
            });
            this.moduleMeterDb[index] = displayed;
            this.setModuleMeterLevel(index + 1, displayed[0] ?? MODULE_FADER_MIN_DB, displayed[1] ?? MODULE_FADER_MIN_DB);
          }
          this.renderOutputMeter('modules', peaks.slice(16, 18));
          this.renderOutputMeter('music', hookKeysNative.tracksAvailable()
            ? peaks.slice(18, 20) : this.trackTransport?.getOutputPeaks() ?? [0, 0]);
          this.renderOutputMeter('click', peaks.slice(20, 22));
          this.renderOutputMeter('effects', this.effectMeterPeaks());
          this.renderOutputMeter('pads', peaks.slice(22, 24));
          if (analysisModuleIndex === this.getCompressorAnalysisModuleIndex()) {
            this.renderModuleAnalysis(analysis);
          } else if (this.getCompressorAnalysisModuleIndex() === null) {
            this.renderModuleAnalysis([]);
          }
          if (this.desktopRuntime
              && performance.now() - this.lastProcessCpuReadAt >= DESKTOP_CPU_METER_INTERVAL_MS) {
            this.lastProcessCpuReadAt = performance.now();
            const percent = await hookKeysNative.processCpuUsage();
            if (percent !== null && this.mounted) this.renderProcessCpuUsage(percent);
          }
        }
        } catch {
        for (const index of moduleIndices) {
          this.moduleMeterDb[index] = [MODULE_FADER_MIN_DB, MODULE_FADER_MIN_DB];
          this.setModuleMeterLevel(index + 1, MODULE_FADER_MIN_DB, MODULE_FADER_MIN_DB);
        }
        for (const bus of Object.keys(this.outputMeterDb)) this.renderOutputMeter(bus, [0, 0]);
      } finally {
        this.scheduleModuleMeters();
      }
    }, this.desktopRuntime
      ? DESKTOP_MODULE_METER_INTERVAL_MS
      : this.liteMode ? MOBILE_LITE_MODULE_METER_INTERVAL_MS : MOBILE_MODULE_METER_INTERVAL_MS);
  }

  // Uso real do executável Hook Keys, na mesma escala de CPU total mostrada
  // pelo sistema. Atualiza direto: não segura pico antigo nem mistura outros
  // programas do computador.
  private renderProcessCpuUsage(processPercent: number): void {
    const meter = this.root.querySelector<HTMLElement>('[data-cpu-meter]');
    const value = meter?.querySelector<HTMLElement>('[data-cpu-meter-value]');
    if (!meter || !value) return;
    const percent = Math.min(100, Math.max(0, processPercent));
    const text = `${Math.round(percent)}%`;
    if (value.textContent !== text) value.textContent = text;
    meter.setAttribute('aria-label', `CPU usada pelo Bronze Keys: ${text}`);
    meter.style.setProperty('--usage', (percent / 100).toFixed(3));
    meter.classList.toggle('is-critical', percent > 85);
    meter.classList.toggle('is-warning', percent > 65 && percent <= 85);
  }

  setModuleMeterLevel(moduleNumber: number, leftDb: number, rightDb = leftDb): void {
    this.faders.get(moduleNumber)?.setMeterLevels(leftDb, rightDb);
  }

  private renderOutputMeter(bus: string, peaks: readonly number[]): void {
    const fills = this.outputMeterFills.get(bus);
    if (!fills) return;
    const held = this.outputMeterDb[bus] ?? (this.outputMeterDb[bus] = [-60, -60]);
    for (let channel = 0; channel < 2; channel += 1) {
      const peak = peaks[channel] ?? 0;
      const db = peak > 0 ? Math.max(-60, Math.min(0, 20 * Math.log10(peak))) : -60;
      const displayed = Math.max(db, (held[channel] ?? -60) - 4);
      if (displayed === held[channel]) continue;
      held[channel] = displayed;
      fills[channel]?.style.setProperty('--output-meter-level', `${(displayed + 60) / 60 * 100}%`);
    }
  }

  private effectMeterPeaks(): [number, number] {
    if (!this.desktopRuntime) {
      // O medidor nativo mantém o comportamento anterior até os pads de áudio
      // passarem por um barramento medido pelo motor da plataforma.
      let level = 0;
      for (const pool of this.effectPadAudio.values()) {
        for (const audio of pool.voices) {
          if (!audio.paused && !audio.ended) level = Math.max(level, audio.volume);
        }
      }
      return [level, level];
    }
    const peaks: [number, number] = [0, 0];
    for (const [audio, { analysers }] of this.effectAudioAnalysers) {
      if (audio.paused || audio.ended) continue;
      analysers.forEach((analyser, channel) => {
        const samples = this.effectMeterBuffers[channel]!;
        analyser.getFloatTimeDomainData(samples);
        for (const sample of samples) peaks[channel] = Math.max(peaks[channel] ?? 0, Math.abs(sample));
      });
    }
    return peaks;
  }

  private async attachEffectMeter(audio: HTMLAudioElement): Promise<void> {
    if (!this.desktopRuntime) return;
    try {
      if (!this.effectAudioContext) {
        this.effectAudioContext = new AudioContext();
        this.effectMeterSilentTap = this.effectAudioContext.createGain();
        this.effectMeterSilentTap.gain.value = 0;
        this.effectMeterSilentTap.connect(this.effectAudioContext.destination);
      }
      if (this.effectAudioContext.state === 'suspended') await this.effectAudioContext.resume();
      const source = this.effectAudioContext.createMediaElementSource(audio);
      const splitter = this.effectAudioContext.createChannelSplitter(2);
      const left = this.effectAudioContext.createAnalyser();
      const right = this.effectAudioContext.createAnalyser();
      left.fftSize = right.fftSize = 2048;
      source.connect(this.effectAudioContext.destination);
      source.connect(splitter);
      splitter.connect(left, 0);
      splitter.connect(right, 1);
      left.connect(this.effectMeterSilentTap!);
      right.connect(this.effectMeterSilentTap!);
      this.effectAudioAnalysers.set(audio, { source, splitter, analysers: [left, right] });
    } catch {
      // Sem WebAudio, o efeito continua reproduzindo pelo elemento original.
    }
  }

  private detachEffectMeter(audio: HTMLAudioElement): void {
    const graph = this.effectAudioAnalysers.get(audio);
    if (!graph) return;
    graph.source.disconnect();
    graph.splitter.disconnect();
    for (const analyser of graph.analysers) analyser.disconnect();
    this.effectAudioAnalysers.delete(audio);
  }

  private startEqSpectrum(modal: HTMLElement, moduleNumber: number): void {
    const input = modal.querySelector<SVGPathElement>('[data-module-eq-rta-input]');
    const output = modal.querySelector<SVGPathElement>('[data-module-eq-rta]');
    const fill = modal.querySelector<SVGPathElement>('[data-module-eq-rta-fill]');
    if (!input || !output || !fill || !hookKeysNative.isAvailable()) return;
    const firstX = eqXFromFrequency(20);
    const visible = () => this.modal === modal && output.isConnected;
    let previous: ArrayLike<number> = [];
    const poll = async (): Promise<void> => {
      if (!visible()) return;
      const start = performance.now();
      if (document.visibilityState !== 'hidden') {
        try {
          const levels = await hookKeysNative.eqSpectrum(moduleNumber - 1);
          if (!visible()) return;
          const count = levels.length / 2;
          if (count >= 2 && Number.isInteger(count) &&
              (levels.length !== previous.length || levels.some((v, i) => v !== previous[i]))) {
            previous = levels;
            for (const [trace, path] of [input, output].entries()) {
              const offset = trace * count;
              const audible = levels.some((v, i) => i >= offset && i < offset + count && v > 0.1 / 102);
              const line = audible ? eqSpectrumPath(levels, offset, count, firstX) : '';
              path.setAttribute('d', line);
              if (trace === 1) fill.setAttribute('d', line ? line + 'L' + MODULE_EQ_WIDTH + ' ' + MODULE_EQ_HEIGHT + 'L' + firstX + ' ' + MODULE_EQ_HEIGHT + 'Z' : '');
            }
          }
        } catch { /* Retry the next frame when the audio engine is available. */ }
      }
      if (visible()) {
        const interval = document.visibilityState === 'hidden' ? 250 : 1000 / 30;
        window.setTimeout(() => { void poll(); }, Math.max(0, interval - (performance.now() - start)));
      }
    };
    void poll();
  }

  private getCompressorAnalysisModuleIndex(): number | null {
    const moduleNumber = this.currentModalModuleNumber;
    if (moduleNumber === null || !this.modal?.querySelector('[data-compressor-meter]')) return null;
    const module = this.getActivePresetState()?.modules[moduleNumber - 1];
    return module?.enabled && readModuleCompressorSettings(module.settings.compressor).enabled
      ? moduleNumber - 1 : null;
  }

  private renderModuleAnalysis(values: readonly number[]): void {
    if (!this.modal) return;
    const enabled = this.getCompressorAnalysisModuleIndex() !== null;
    const moduleIndex = this.currentModalModuleNumber === null
      ? null : this.currentModalModuleNumber - 1;
    if (!enabled || moduleIndex !== this.renderedAnalysisModuleIndex) {
      this.compressorMeterDb.fill(-60);
      this.renderedAnalysisModuleIndex = moduleIndex;
    }
    [enabled ? values[0] ?? 0 : 0, enabled ? values[1] ?? 0 : 0].forEach((linear, index) => {
      const db = linear > 0 ? Math.max(-60, Math.min(6, 20 * Math.log10(linear))) : -60;
      const displayed = Math.max(db, (this.compressorMeterDb[index] ?? -60) - 3);
      this.compressorMeterDb[index] = displayed;
      const meterName = index === 0 ? 'input' : 'output';
      const meter = this.modal?.querySelector<HTMLElement>(`[data-compressor-meter="${meterName}"]`);
      const fill = meter?.querySelector<HTMLElement>('i > b');
      const output = meter?.querySelector<HTMLElement>('small');
      if (fill) fill.style.height = `${Math.max(0, Math.min(100, (displayed + 60) / 66 * 100))}%`;
      if (output) output.textContent = displayed <= -59.9 ? '−∞ dB' : `${displayed.toFixed(1)} dB`;
    });
  }

  async waitUntilReady(): Promise<void> {
    await Promise.all([this.nativeBootPromise, this.catalogReady]);
    if (!this.mounted) return;
    if (!hookKeysNative.isAvailable()) return;
    await this.ensureNativeAudioReady();
    // Configuração enviada não equivale a callback de áudio funcionando.
    for (let attempt = 0; attempt < 20; attempt += 1) {
      if ((await hookKeysNative.audioOutputStatus()).ready) return;
      await new Promise(resolve => window.setTimeout(resolve, 100));
    }
    throw new Error('A saída de áudio não iniciou. Verifique o dispositivo de áudio e tente novamente.');
  }

  async activateLiveMidi(): Promise<void> {
    if (!this.mounted) return;
    this.pendingPatternTransitionReleases.clear();
    this.patternPlayback.reset();
    await hookKeysNative.setMidiInputEnabled(true);
    if (this.mounted) this.liveMidiEnabled = true;
  }

  async suspendLiveMidi(): Promise<void> {
    this.liveMidiEnabled = false;
    this.pendingPatternTransitionReleases.clear();
    this.patternPlayback.reset();
    this.clearPerformanceNoteDisplay();
    await hookKeysNative.setMidiInputEnabled(false);
  }

  receiveMidiNote(
    noteNumber: number,
    velocity = 127,
    channel = 1,
    inputId: string | null = null,
  ): void {
    this.midiInput.receiveNativeNote(noteNumber, velocity, channel, inputId);
  }

  receiveMidiControlChange(
    controller: number,
    value: number,
    channel = 1,
    inputId: string | null = null,
  ): void {
    this.midiInput.receiveNativeControlChange(controller, value, channel, inputId);
  }

  destroy(): void {
    if (!this.mounted) return;
    this.liveMidiEnabled = false;
    this.clearPerformanceNoteDisplay();
    this.soundfontSelectionRevision += 1;
    void hookKeysNative.setMidiInputEnabled(false);
    this.closeModal(false);
    this.drummerEditor?.close();
    this.closeTracksSplitView();
    this.closePadsSplitView();
    this.performanceKeyboard?.destroy();
    this.keyboardExpression?.destroy();
    this.keyboardExpression = null;
    this.keyboardMidiRouter?.resetExpression();
    this.keyboardExpressionRouteKey = '';
    this.performanceKeyboard = null;
    this.computerKeyboard?.destroy();
    this.computerKeyboard = null;
    this.keyboardMidiRouter = null;
    this.patternPlayback.destroy();
    this.keyboardSettingsHoldGesture.cancel();
    this.clearPresetHoldGesture();
    this.clearTracksHoldGesture();
    this.releaseCapturedTracksPointer();
    this.clearEffectEditHoldGesture();
    this.clearModuleSoloHoldGesture();
    this.outputFaderLearnGesture.cancel();
    this.metronomeFaderLearnGesture.cancel();
    this.ccControlHoldGesture.cancel();
    this.knobCcLearnGesture.cancel();
    this.metronomeHoldGesture.cancel();
    this.tempoHoldGesture.cancel();
    this.keyboardAccentGesture.cancel();
    this.fixedSoundHoldGesture.cancel();
    this.userSoundfontHoldGesture.cancel();
    this.synthPresetHoldGesture.cancel();
    this.voiceModeHoldGesture.cancel();
    this.bankHoldGesture.cancel();
    this.transportHoldGesture.cancel();
    this.keyboardHoldGesture.cancel();
    this.moduleConfigHoldGesture.cancel();
    this.noteRangeHoldGesture.cancel();
    this.soundDownloadAbort?.abort();
    this.soundDownloadAbort = null;
    for (const { abort } of this.activeSoundDownloads.values()) abort.abort();
    this.activeSoundDownloads.clear();
    this.soundLibraryEngine.destroy();
    this.outputFaderDrag = null;
    this.metronomeFaderDrag = null;
    if (this.tempoDrag?.button.hasPointerCapture(this.tempoDrag.pointerId)) {
      this.tempoDrag.button.releasePointerCapture(this.tempoDrag.pointerId);
    }
    this.tempoDrag = null;
    this.faderDoubleTap.reset();
    this.releasePressedKeyboardKey();
    this.cancelNoteLearn();
    this.midiInput.destroy();
    if (this.nativeSyncTimer !== null) window.clearTimeout(this.nativeSyncTimer);
    this.nativeSyncTimer = null;
    if (this.audioDeviceMonitorTimer !== null) window.clearTimeout(this.audioDeviceMonitorTimer);
    this.audioDeviceMonitorTimer = null;
    if (this.effectAudioRecoveryTimer !== null) window.clearTimeout(this.effectAudioRecoveryTimer);
    this.effectAudioRecoveryTimer = null;
    if (this.moduleMeterTimer !== null) window.clearTimeout(this.moduleMeterTimer);
    this.moduleMeterTimer = null;
    if (this.ramMeterTimer !== null) window.clearTimeout(this.ramMeterTimer);
    this.ramMeterTimer = null;
    window.removeEventListener('pagehide', this.handlePageHide);
    document.removeEventListener('visibilitychange', this.handleVisibilityChange);
    document.removeEventListener('keydown', this.handleDesktopPlaylistKeydown);
    this.flushPlayerStateSave(true);
    void hookKeysNative.stopAllNotes();
    this.metronome.destroy();
    this.playerState.destroy();
    this.playerBackup.destroy();
    this.cameraStage?.close();
    this.cameraStage = null;
    this.recordingController?.destroy();
    this.recordingController = null;
    this.trackTransport?.destroy();
    this.trackTransport = null;
    for (const key of [...this.effectPadAudio.keys()]) this.disposeEffectPadAudio(key);
    for (const audio of this.effectAudioAnalysers.keys()) this.detachEffectMeter(audio);
    void this.effectAudioContext?.close();
    this.effectAudioContext = null;
    this.effectMeterSilentTap = null;
    for (const fader of this.faders.values()) fader.destroy();
    this.faders.clear();
    this.outputMeterFills.clear();
    this.root.removeEventListener('click', this.handleRootClick);
    this.root.removeEventListener('pointerdown', this.handleRootPointerDown);
    this.root.removeEventListener('pointermove', this.handleRootPointerMove);
    this.root.removeEventListener('pointerup', this.handleRootPointerEnd);
    this.root.removeEventListener('pointercancel', this.handleRootPointerEnd);
    document.removeEventListener('pointerdown', this.handleKnobFocusOutsidePointerDown, true);
    this.root.removeEventListener('contextmenu', this.handleRootContextMenu);
    this.root.removeEventListener('click', this.handleTransportClickCapture, true);
    this.root.removeEventListener('input', this.handleRootInput);
    this.root.classList.remove('hook-keys-lite');
    this.root.replaceChildren();
    this.mounted = false;
  }

  private onDesktopPlaylistKeydown(event: KeyboardEvent): void {
    if (
      !this.desktopRuntime
      || event.code !== 'Space'
      || event.repeat
      || event.defaultPrevented
      || event.ctrlKey
      || event.metaKey
      || event.altKey
      || this.modal
      || document.querySelector('.desktop-close-confirmation')
    ) return;

    // Range knobs can keep focus after a modal closes; Space is still the
    // transport shortcut there. Only controls that actually receive typed text
    // retain the character instead of controlling the playlist.
    const editableSelector = 'input:not([type="range"]), textarea, select, [contenteditable="true"]';
    const target = event.target;
    const activeElement = document.activeElement;
    if (
      (target instanceof Element && target.closest(editableSelector))
      || (activeElement instanceof Element && activeElement.closest(editableSelector))
    ) return;

    event.preventDefault();
    event.stopPropagation();
    void this.trackTransport?.togglePlayStop();
  }

  private onlineAccount(): AccountControls {
    if (!this.accountControls) throw new Error('É preciso acessar a biblioteca online para baixar este timbre.');
    return this.accountControls;
  }

  private createSoundLibraryEngine(catalog: SoundCatalog): SoundLibraryEngine {
    return new SoundLibraryEngine(
      catalog,
      this.soundLibrary,
      new HttpSoundAssetGateway(),
    );
  }

  private soundCategoriesForModule(moduleNumber: number | null) {
    const categories = this.soundCatalog.categoriesForModule(moduleNumber);
    if (this.libraryUnlock.unlocked) return categories;
    return categories.map(category => {
      const demo = category.sounds.find(sound => sound.sf2ObjectKey) ?? category.sounds[0];
      return { ...category, sounds: demo ? [demo] : [] };
    });
  }

  /** Timbres da biblioteca que aparecem com cadeado enquanto ela está bloqueada. */
  private lockedLibrarySoundIds(moduleNumber: number | null): Set<string> {
    if (this.libraryUnlock.unlocked) return new Set();
    const allowed = new Set(this.soundCategoriesForModule(moduleNumber).flatMap(category => category.sounds.map(sound => sound.id)));
    return new Set(this.soundCatalog.categoriesForModule(moduleNumber)
      .flatMap(category => category.sounds.map(sound => sound.id))
      .filter(id => !allowed.has(id)));
  }

  private isLockedLibrarySound(soundId: string): boolean {
    return !this.libraryUnlock.unlocked && !this.availableOfficialSounds.some(sound => sound.id === soundId);
  }

  // Mesmo com a biblioteca bloqueada, o cabeçalho mostra quantos timbres ela tem.
  private get libraryTotalSounds(): number {
    return this.soundCatalog.categoriesForModule(null).reduce((total, category) => total + category.sounds.length, 0);
  }

  private get availableOfficialSounds(): readonly FixedSoundDefinition[] {
    return this.soundCategoriesForModule(null).flatMap(category => category.sounds);
  }

  private moduleDefaultSoundCategory(moduleNumber: number): SoundCategoryId {
    return this.soundCategoriesForModule(moduleNumber)[0]?.id ?? '';
  }

  private async refreshSoundCatalog(): Promise<void> {
    const installed = await this.soundLibrary.listInstalledFixedIds().catch(() => new Set<string>());
    if (!this.mounted) return;
    this.installedFixedSoundIds = installed;
    this.applyCatalogPerformanceLabels();
    if (this.currentModalKind === 'sound-selection' && this.currentModalModuleNumber !== null && this.modalTrigger) {
      this.openModal('sound-selection', this.currentModalModuleNumber, this.modalTrigger);
    }
  }

  private applyCatalogPerformanceLabels(): void {
    this.renderActivePadBank();
    this.renderActiveEffectBank();
  }

  private onRootClick(event: Event): void {
    const eventTarget = event.target;
    if (!(eventTarget instanceof Element)) return;
    if (this.suppressNextCcControlClick?.contains(eventTarget)) {
      this.suppressNextCcControlClick = null;
      return;
    }
    const performanceButton = eventTarget.closest<HTMLButtonElement>('button[data-performance-kind]');
    if (
      performanceButton &&
      this.root.contains(performanceButton) &&
      event instanceof MouseEvent &&
      event.detail === 0
    ) {
      if (this.effectEditMode && performanceButton.dataset.performanceKind === 'effect') {
        this.openEffectPadEditor(performanceButton);
        return;
      }
      if (this.openPerformanceDownloadIfNeeded(performanceButton)) return;
      this.activatePerformanceButton(performanceButton);
      return;
    }

    const actionButton = eventTarget.closest<HTMLButtonElement>('button[data-action]');
    if (!actionButton || !this.root.contains(actionButton)) return;

    const action = actionButton.dataset.action;
    if (action === 'toggle-metronome') {
      if (this.suppressNextMetronomeClick) {
        this.suppressNextMetronomeClick = false;
        return;
      }
      this.toggleMetronome();
      return;
    }

    if (action === 'tap-tempo') {
      if (this.suppressNextTempoClick) {
        this.suppressNextTempoClick = false;
      }
      return;
    }

    if (action === 'adjust-tempo') {
      const step = Number(actionButton.dataset.tempoStep);
      if (step === -0.5 || step === 0.5) {
        this.metronome.setBpm(this.metronome.getBpm() + step);
        this.markPlayerStateChanged();
      }
      return;
    }

    if (action === 'show-pads-effects') {
      // Com os Pads + FX na lateral, o botão fecha a lateral e abre a página cheia.
      this.closePadsSplitView();
      this.showPadsEffects();
      return;
    }

    if (action === 'toggle-output') {
      const outputBus = actionButton.dataset.outputBus;
      if (!isOutputBus(outputBus)) return;
      this.outputEnabled[outputBus] = !this.outputEnabled[outputBus];
      this.renderOutputLevels();
      this.applyMusicOutput();
      this.markPlayerStateChanged();
      return;
    }

    if (action === 'toggle-bottom-view') {
      // O clique que sobra do toque longo não troca Presets/Keyboard.
      if (performance.now() < this.suppressBottomViewClickUntil) return;
      this.selectBottomView(this.bottomView === 'keyboard' ? 'presets' : 'keyboard');
      return;
    }

    if (action === 'step-effect-bank') {
      const direction = Number(actionButton.dataset.direction) < 0 ? -1 : 1;
      const index = EFFECT_BANK_IDS.indexOf(this.activeEffectBank);
      // Giro infinito: depois do último banco volta para o primeiro.
      const next = EFFECT_BANK_IDS[(index + direction + EFFECT_BANK_IDS.length) % EFFECT_BANK_IDS.length];
      if (next) {
        this.releaseHeldEffectPads();
        this.selectEffectBank(next);
      }
      return;
    }

    // Copy fica indisponível enquanto o teclado ocupa a área de presets.
    if (actionButton.getAttribute('aria-disabled') === 'true') return;

    if (action === 'step-bank') {
      if (this.suppressNextBankClick) { this.suppressNextBankClick = false; return; }
      this.stepBank(Number(actionButton.dataset.direction) < 0 ? -1 : 1);
      return;
    }

    if (action === 'show-bank') {
      if (this.suppressNextBankClick) {
        this.suppressNextBankClick = false;
        return;
      }
      const bank = actionButton.dataset.bank;
      if (this.isBankId(bank)) this.showBank(bank);
      return;
    }

    if (action === 'copy-preset') {
      this.pressPresetCopyButton();
      return;
    }

    if (action === 'select-pad-bank') {
      const bank = actionButton.dataset.padBank;
      if (this.isPadBankId(bank)) this.selectPadBank(bank);
      return;
    }

    if (action === 'toggle-effect-edit') {
      this.toggleEffectPadEditing();
      return;
    }

    if (action === 'open-pad-filter' && performance.now() < this.suppressBottomViewClickUntil) return;
    if (action === 'open-pad-filter' || action === 'close-pad-filter') {
      this.setPadFilterModalOpen(action === 'open-pad-filter');
      return;
    }

    if (action === 'select-effect-bank') {
      if (this.suppressNextEffectBankClick) {
        this.suppressNextEffectBankClick = false;
        return;
      }
      const bank = actionButton.dataset.effectBank;
      if (this.isEffectBankId(bank)) {
        if (this.effectEditMode) {
          // Como no Mac: na edição a aba só troca o banco; o nome muda em "Renomear banco" no editor do efeito.
          this.activeEffectBank = bank;
          this.renderActiveEffectBank();
        } else {
          this.selectEffectBank(bank);
        }
      }
      return;
    }

    if (action === 'select-preset') {
      this.selectPreset(actionButton);
      return;
    }

    if (action === 'toggle-module') {
      const moduleNumber = Number.parseInt(actionButton.dataset.module ?? '', 10);
      if (Number.isInteger(moduleNumber)) this.toggleModule(moduleNumber, actionButton);
      return;
    }

    if (action === 'open-synth' || action === 'open-organ') {
      if (action === 'open-organ' && this.liteMode) return;
      // Toque longo nesse mesmo botão soa/tira o solo do módulo; o clique que
      // vem junto não deve abrir o editor por cima.
      if (this.suppressNextModuleSoundClick) {
        this.suppressNextModuleSoundClick = false;
        return;
      }
      if (action === 'open-organ') this.organEditingLower = false;
      this.openModal(action === 'open-synth' ? 'module-synth' : 'module-organ', action === 'open-synth' ? 8 : 7, actionButton);
      return;
    }

    if (action === 'learn-note-range') {
      if (this.suppressNextNoteRangeClick) {
        this.suppressNextNoteRangeClick = false;
        return;
      }
      const moduleNumber = Number.parseInt(actionButton.dataset.module ?? '', 10);
      const bound = actionButton.dataset.bound;
      if (Number.isInteger(moduleNumber) && (bound === 'low' || bound === 'high')) {
        this.toggleNoteLearn(moduleNumber, bound);
      }
      return;
    }

    if (action === 'octave-up' || action === 'octave-down') {
      const moduleNumber = Number.parseInt(actionButton.dataset.module ?? '', 10);
      if (Number.isInteger(moduleNumber)) {
        if (this.transposePages.has(moduleNumber)) {
          this.shiftModuleTranspose(moduleNumber, action === 'octave-up' ? 1 : -1);
        } else {
          this.shiftModuleOctave(moduleNumber, action === 'octave-up' ? 1 : -1);
        }
      }
      return;
    }

    if (action === 'global-octave-up' || action === 'global-octave-down') {
      this.shiftGlobalOctave(action === 'global-octave-up' ? 1 : -1);
      return;
    }

    // Celular: um botão só, OCT/TRS, abre o menu flutuante do Oct e do Trs global (como no iPhone).
    if (action === 'global-pitch-menu') {
      this.togglePitchMenu();
      return;
    }

    if (action === 'global-pitch-step') {
      const direction = actionButton.dataset.pitchDirection === '-1' ? -1 : 1;
      if (actionButton.dataset.pitchKind === 'octave') this.shiftGlobalOctave(direction);
      else this.shiftGlobalTranspose(direction);
      return;
    }

    if (action === 'close-pitch-menu') {
      this.togglePitchMenu(false);
      return;
    }

    if (action === 'global-transpose-up' || action === 'global-transpose-down') {
      this.shiftGlobalTranspose(action === 'global-transpose-up' ? 1 : -1);
      return;
    }

    if (action === 'toggle-module-output-mode') {
      this.toggleModuleOutputMode();
      return;
    }

    if (action === 'toggle-sustain-input' || action === 'toggle-modulation-input') {
      const moduleNumber = Number.parseInt(actionButton.dataset.module ?? '', 10);
      if (Number.isInteger(moduleNumber)) {
        this.toggleModuleInput(
          moduleNumber,
          action === 'toggle-sustain-input' ? 'sustain'
            : this.bendPages.has(moduleNumber) ? 'pitchBend' : 'modulation',
        );
      }
      return;
    }

    if (action === 'open-about') {
      if (this.splitTracksController) this.closeTracksSplitView();
      else this.openTracksSplitView();
      return;
    }

    if (action === 'open-app-settings') {
      this.openModal('app-settings', null, actionButton);
      return;
    }

    if (action === 'panic') {
      this.triggerPanic();
      return;
    }

    if (action === 'open-user') {
      this.openModal('user', null, actionButton);
      return;
    }

    if (action === 'open-module-settings' || action === 'open-sound-selection') {
      if (action === 'open-module-settings' && this.suppressNextModuleConfigClick) {
        this.suppressNextModuleConfigClick = false;
        return;
      }
      // Toque longo no botão de abrir a biblioteca soa/tira o solo do módulo;
      // o clique que vem junto não deve abrir a biblioteca por cima.
      if (action === 'open-sound-selection' && this.suppressNextModuleSoundClick) {
        this.suppressNextModuleSoundClick = false;
        return;
      }
      const moduleNumber = Number.parseInt(actionButton.dataset.module ?? '', 10);
      if (!Number.isInteger(moduleNumber)) return;

      if (action === 'open-module-settings' && this.moduleConfigCopySource !== null) {
        if (moduleNumber === this.moduleConfigCopySource) {
          this.cancelModuleConfigCopy('Cópia cancelada.');
        } else if (isTimbreModuleNumber(moduleNumber)) {
          this.openModal('module-config-copy-confirm', moduleNumber, actionButton);
        } else {
          this.setStatus(desktopPlayer ? 'Você pode copiar os ajustes entre os módulos de timbre.' : 'Você pode copiar os ajustes entre os módulos 1 a 6.');
        }
        return;
      }

      // Módulo com o Bronze Drummer: o Settings abre a tela dele.
      if (action === 'open-module-settings' && this.drummer?.isDrummer(moduleNumber - 1)) {
        this.openDrummerEditor(moduleNumber - 1);
        return;
      }
      const kind: ModalKind =
        action === 'open-module-settings' ? 'module-settings' : 'sound-selection';
      this.openModal(kind, moduleNumber, actionButton);
      return;
    }

    if (action === 'logout') {
      this.showLogoutConfirmation();
      return;
    }

    if (action === 'cancel-logout') {
      this.modal?.querySelector('[data-logout-confirmation]')?.remove();
      return;
    }

    if (action === 'confirm-logout') {
      const logoutButton = this.modal?.querySelector<HTMLButtonElement>('[data-action="logout"]');
      this.modal?.querySelector('[data-logout-confirmation]')?.remove();
      if (logoutButton) void this.logout(logoutButton);
    }
  }

  private onRootInput(event: Event): void {
    const input = event.target;
    if (input instanceof HTMLSelectElement && input.hasAttribute('data-transport-signature')) {
      const numerator = input.dataset.transportSignature === 'numerator'
        ? Number(input.value) : this.metronome.getTimeSignatureNumerator();
      const denominator = input.dataset.transportSignature === 'denominator'
        ? Number(input.value) : this.metronome.getTimeSignatureDenominator();
      this.setMetronomeSignature(numerator, denominator);
      return;
    }
    if (!(input instanceof HTMLInputElement)) return;
    if (input.matches('[data-effect-inline-volume]')) {
      const number = Number(input.dataset.effectInlineVolume);
      const state = this.effectPadStates.get(this.activeEffectBank)?.[number - 1];
      if (!state || !Number.isFinite(Number(input.value))) return;
      state.volumeDb = boundedNumber(input.value, EFFECT_PAD_MIN_DB, EFFECT_PAD_MAX_DB, state.volumeDb);
      const baseGain = Math.pow(10, state.volumeDb / 20);
      const busGain = this.outputEnabled.effects ? Math.pow(10, this.outputLevels.effects / 20) : 0;
      for (const audio of this.effectPadAudio.get(`${this.activeEffectBank}:${number}`)?.voices ?? []) {
        this.effectAudioBaseGain.set(audio, baseGain);
        audio.volume = Math.min(1, Math.max(0, baseGain * busGain));
      }
      this.updateEffectVolumeLabel(input, state.volumeDb);
      this.markPlayerStateChanged();
      return;
    }
    if (input.matches('[data-knob-focus-fader]')) {
      const source = this.knobFocusInput;
      if (!source?.isConnected || source.disabled) return;
      // Em escala log o fader anda em posição (0–1), como o normalized do Swift.
      source.value = source.dataset.scale === 'log'
        ? String(rangeInputValueAt(source, Number(input.value)))
        : input.value;
      source.dispatchEvent(new Event('input', { bubbles: true }));
      this.syncKnobFocus(source);
      return;
    }
    if (input.matches('[data-metronome-output-volume]')) {
      const position = Math.min(100, Math.max(0, Number(input.value)));
      if (!Number.isFinite(position)) return;
      const levelDb = outputDbFromPosition(position);
      this.metronome.setVolume(position <= 0 ? 0 : 10 ** (levelDb / 20));
      input.parentElement?.style.setProperty('--output-position', `${position}%`);
      input.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-angle', `${-135 + (position / 100) * 270}deg`);
      input.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-progress', String(position / 100));
      input.setAttribute('aria-valuetext', formatOutputDb(levelDb));
      const output = this.root.querySelector<HTMLOutputElement>('[data-metronome-output-value]');
      if (output) output.value = formatOutputDb(levelDb);
      this.markPlayerStateChanged();
      return;
    }
    if (input.matches('[data-pad-low-cut], [data-pad-high-cut]')) {
      const ratio = Math.min(1, Math.max(0, Number(input.value) / 100));
      if (!Number.isFinite(ratio)) return;
      if (input.matches('[data-pad-low-cut]')) this.padLowCutHz = cutoffFrequencyFromRatio(ratio);
      else this.padHighCutHz = cutoffFrequencyFromRatio(ratio);
      this.renderPadFilters();
      this.markPlayerStateChanged();
      return;
    }
    if (!input.matches('[data-output-level]')) return;
    const outputBus = input.dataset.outputLevel;
    if (!isOutputBus(outputBus)) return;
    const position = Number(input.value);
    if (!Number.isFinite(position)) return;
    const value = outputDbFromPosition(position);
    this.outputLevels[outputBus] = value;
    input.parentElement?.style.setProperty('--output-position', `${outputPosition(value)}%`);
    input.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-angle', `${-135 + (outputPosition(value) / 100) * 270}deg`);
    input.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-progress', String(outputPosition(value) / 100));
    input.setAttribute('aria-valuetext', formatOutputDb(value));
    const output = this.root.querySelector<HTMLOutputElement>(`[data-output-value="${outputBus}"]`);
    if (output) output.value = formatOutputDb(value);
    this.applyMusicOutput();
    this.markPlayerStateChanged();
  }

  private renderOutputLevels(): void {
    for (const outputBus of ['music', 'pads', 'effects', 'master'] as const) {
      const value = Math.min(MAX_OUTPUT_DB, this.outputLevels[outputBus]);
      this.outputLevels[outputBus] = value;
      const input = this.root.querySelector<HTMLInputElement>(`[data-output-level="${outputBus}"]`);
      const output = this.root.querySelector<HTMLOutputElement>(`[data-output-value="${outputBus}"]`);
      const power = this.root.querySelector<HTMLButtonElement>(
        `[data-action="toggle-output"][data-output-bus="${outputBus}"]`,
      );
      if (input) {
        input.value = String(outputPosition(value));
        input.parentElement?.style.setProperty('--output-position', `${outputPosition(value)}%`);
        input.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-angle', `${-135 + (outputPosition(value) / 100) * 270}deg`);
        input.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-progress', String(outputPosition(value) / 100));
        input.setAttribute('aria-valuetext', formatOutputDb(value));
      }
      if (output) output.value = formatOutputDb(value);
      if (power) {
        const enabled = this.outputEnabled[outputBus];
        power.classList.toggle('is-on', enabled);
        power.classList.toggle('is-off', !enabled);
        power.textContent = enabled ? 'ON' : 'OFF';
        power.setAttribute('aria-pressed', String(enabled));
      }
    }
  }

  private applyMusicOutput(): void {
    this.trackTransport?.setOutputLevel(this.outputLevels.music, this.outputEnabled.music);
    const effectsGain = this.outputEnabled.effects ? Math.pow(10, this.outputLevels.effects / 20) : 0;
    for (const pool of this.effectPadAudio.values()) {
      for (const audio of pool.voices) {
        audio.volume = Math.min(1, Math.max(0, (this.effectAudioBaseGain.get(audio) ?? 1) * effectsGain));
      }
    }
    // Arrastar o fader manda um comando por sincronização, não um por pixel.
    if (hookKeysNative.tracksAvailable()) this.scheduleNativeEngineSync();
  }

  private applyNativeMusicOutput(): Promise<void> {
    const route = parseAudioBusRoute(this.audioRouting.music);
    if (!hookKeysNative.tracksAvailable()) {
      this.trackTransport?.setOutputRoute(route.start, route.count);
      return Promise.resolve();
    }
    return hookKeysNative.configureTrackOutput(route.start, route.count, this.outputLevels.music, this.outputEnabled.music)
      .catch(() => undefined);
  }

  private setMetronomeSignature(numerator: number, denominator: number): void {
    this.metronome.setTimeSignature(numerator, denominator);
    this.patternPlayback.settingsChanged();
    this.scheduleNativeEngineSync();
    this.markPlayerStateChanged();
  }

  private renderMetronomeState(): void {
    const numerator = this.root.querySelector<HTMLSelectElement>('[data-transport-signature="numerator"]');
    const denominator = this.root.querySelector<HTMLSelectElement>('[data-transport-signature="denominator"]');
    if (numerator) numerator.value = String(this.metronome.getTimeSignatureNumerator());
    if (denominator) denominator.value = String(this.metronome.getTimeSignatureDenominator());
    // Quantos dígitos o número tem: o CSS centraliza número + setinha como no Mac.
    for (const select of [numerator, denominator]) select?.style.setProperty('--sig-chars', String(select.value.length));
    const tempoButton = this.root.querySelector<HTMLButtonElement>('[data-action="tap-tempo"]');
    const bpm = this.metronome.getBpm();
    // Somente faixas marcadas como loop usam este BPM; o transporte mantém
    // músicas normais em playbackRate 1.
    this.trackTransport?.setTempoBpm(bpm);
    const bpmLabel = tempoButton?.querySelector<HTMLElement>('[data-metronome-bpm]');
    if (bpmLabel) bpmLabel.textContent = formatBpm(bpm);
    if (tempoButton) tempoButton.setAttribute('aria-label', `Tap Tempo. ${bpm} BPM`);
    const running = this.metronome.isRunning();
    for (const metronomeButton of this.root.querySelectorAll<HTMLButtonElement>('[data-action="toggle-metronome"]')) {
      metronomeButton.hidden = false;
      metronomeButton.disabled = false;
      metronomeButton.classList.toggle('is-loop-blocked', this.loopPlaylistSelected || this.trackPlaybackSnapshot.loopPlaying);
      metronomeButton.classList.toggle('is-active', running);
      metronomeButton.setAttribute('aria-pressed', String(running));
      metronomeButton.setAttribute('aria-label', `${running ? 'Desligar' : 'Ligar'} metrônomo`);
      if (metronomeButton.matches('.player-output-control__power')) {
        metronomeButton.classList.toggle('is-on', running);
        metronomeButton.classList.toggle('is-off', !running);
        metronomeButton.textContent = running ? 'ON' : 'OFF';
      }
    }
    const linearVolume = this.metronome.getVolume();
    const levelDb = linearVolume <= 0 ? OUTPUT_MIN_DB : Math.max(OUTPUT_MIN_DB, Math.min(MAX_OUTPUT_DB, 20 * Math.log10(linearVolume)));
    const volume = outputPosition(levelDb);
    const volumeInput = this.root.querySelector<HTMLInputElement>('[data-metronome-output-volume]');
    const volumeOutput = this.root.querySelector<HTMLOutputElement>('[data-metronome-output-value]');
    if (volumeInput) {
      volumeInput.value = String(volume);
      volumeInput.parentElement?.style.setProperty('--output-position', `${volume}%`);
      volumeInput.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-angle', `${-135 + (volume / 100) * 270}deg`);
      volumeInput.closest<HTMLElement>('.player-output-knob')?.style.setProperty('--knob-progress', String(volume / 100));
      volumeInput.setAttribute('aria-valuetext', formatOutputDb(levelDb));
    }
    if (volumeOutput) volumeOutput.value = formatOutputDb(levelDb);
    if (this.currentModalKind === 'module-delay' && this.currentModalModuleNumber !== null && this.modal) {
      this.renderModuleDelaySyncState(this.modal, this.currentModalModuleNumber);
    }
    if ((this.currentModalKind === 'module-settings' || this.currentModalKind === 'module-synth')
        && this.currentModalModuleNumber !== null && this.modal
        && this.modal.querySelector('[data-glide-sync][aria-pressed="true"]')) {
      this.renderGlideCard(this.modal, this.currentModalModuleNumber);
    }
  }

  private commitTempo(modal: HTMLElement): boolean {
    const input = modal.querySelector<HTMLInputElement>('[data-tempo-input]');
    if (!input || !input.value.trim()) return false;
    const value = Number(input.value.replace(',', '.'));
    if (!Number.isFinite(value)) return false;
    this.metronome.setBpm(value);
    this.markPlayerStateChanged();
    return true;
  }

  private setLoopPlaylistSelected(isLoop: boolean): void {
    this.loopPlaylistSelected = isLoop;
    if (isLoop) this.metronome.stop();
    this.renderMetronomeState();
  }

  private toggleMetronome(): void {
    if (this.loopPlaylistSelected || this.trackPlaybackSnapshot.loopPlaying) {
      this.root.querySelector('[data-metronome-notice]')?.remove();
      const notice = document.createElement('div');
      notice.dataset.metronomeNotice = '';
      notice.className = 'metronome-notice';
      notice.setAttribute('role', 'alert');
      notice.textContent = this.loopPlaylistSelected
        ? 'Saia da playlist de loops para usar o metrônomo.'
        : 'Pare o loop para usar o metrônomo.';
      this.root.append(notice);
      window.setTimeout(() => notice.remove(), 5000);
      return;
    }
    this.metronome.toggle();
    this.markPlayerStateChanged();
    if (this.metronome.isRunning()) {
      void this.ensureNativeAudioReady()
        .then(() => this.metronome.syncNativeState())
        .catch(() => this.setStatus('Não foi possível iniciar a saída de áudio.'));
    }
  }

  private commitModulePolyphony(modal: HTMLElement, moduleNumber: number): void {
    const input = modal.querySelector<HTMLInputElement>('[data-module-polyphony-input]');
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!input || !moduleState) return;
    const polyphony = modulePolyphony(input.value, moduleNumber === 7, moduleNumber === 8);
    input.value = String(polyphony);
    moduleState.settings.polyphony = polyphony;
    this.markPlayerStateChanged();
  }

  private selectModuleVelocityMode(
    modal: HTMLElement,
    moduleNumber: number,
    mode: VelocityCurveMode,
    settingKey: CurveSettingKey = 'velocityCurve',
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const editor = modal.querySelector<HTMLElement>('.velocity-curve-editor');
    if (!editor) return;
    const current = readCurveSetting(settingKey, moduleState?.settings[settingKey]);
    const next = velocityCurvePreset(mode, current);
    updateVelocityCurveMarkup(editor, next);
    if (!moduleState) return;
    moduleState.settings[settingKey] = next;
    this.markPlayerStateChanged();
  }

  private setModuleVelocityPoint(
    modal: HTMLElement,
    moduleNumber: number,
    pointIndex: number,
    clientY: number,
    persist: boolean,
    settingKey: CurveSettingKey = 'velocityCurve',
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const editor = modal.querySelector<HTMLElement>('.velocity-curve-editor');
    const plot = modal.querySelector<HTMLElement>('[data-velocity-curve-plot]');
    if (!moduleState || !editor || !plot || pointIndex < 0 || pointIndex > 4) return;
    const current = readCurveSetting(settingKey, moduleState.settings[settingKey]);
    if (current.mode === 'fixed') {
      // Fixed: arrastar qualquer ponto move a linha inteira, sem sair do Fixed.
      this.setFixedModuleVelocity(modal, moduleNumber, velocityFromClientY(plot, clientY), settingKey);
      if (persist) this.markPlayerStateChanged();
      return;
    }
    if (current.mode !== 'user') return;
    current.points[pointIndex] = velocityFromClientY(plot, clientY);
    current.userPoints = [...current.points];
    moduleState.settings[settingKey] = current;
    updateVelocityCurveMarkup(editor, current);
    this.scheduleNativeEngineSync();
    if (persist) this.markPlayerStateChanged();
  }

  private setFixedModuleVelocity(
    modal: HTMLElement,
    moduleNumber: number,
    value: number,
    settingKey: CurveSettingKey = 'velocityCurve',
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const editor = modal.querySelector<HTMLElement>('.velocity-curve-editor');
    if (!moduleState || !editor) return;
    const current = readCurveSetting(settingKey, moduleState.settings[settingKey]);
    if (current.mode !== 'fixed' || editor.dataset.velocityMode !== 'fixed') return;
    const fixed = Math.round(Math.min(127, Math.max(0, value)));
    const next = {
      ...current,
      mode: 'fixed' as const,
      points: [fixed, fixed, fixed, fixed, fixed] as [number, number, number, number, number],
      fixedValue: fixed,
    };
    moduleState.settings[settingKey] = next;
    updateVelocityCurveMarkup(editor, next);
    this.scheduleNativeEngineSync();
  }

  private onRootPointerDown(event: PointerEvent): void {
    if (event.pointerType === 'mouse' && event.button !== 0) return;
    const eventTarget = event.target;
    if (!(eventTarget instanceof Element)) return;

    // Volume dos efeitos em LEDs (BronzeLEDFader): arrastar para os lados ajusta a partir
    // de onde está, sem pular para o ponto do toque.
    const ledFader = eventTarget.closest<HTMLElement>('[data-effect-led-fader]');
    if (ledFader) {
      this.startEffectLedDrag(event, ledFader);
      return;
    }

    // Toque longo no Play/Stop ou no REC abre o Learn (no desktop é o clique direito).
    const transportLearn = this.desktopRuntime ? null : this.transportLearnTargetAt(event);
    if (transportLearn) {
      this.transportHoldGesture.start(event, () => {
        this.suppressTransportClickUntil = performance.now() + 900;
        this.openCcLearn(transportLearn.target, transportLearn.button);
      });
      return;
    }

    const keyboardButton = this.desktopRuntime || this.cellularLayout
      ? null : eventTarget.closest<HTMLElement>('[data-action="toggle-bottom-view"]');
    const padSplitKnob = this.desktopRuntime ? null : eventTarget.closest<HTMLElement>('[data-pad-split-knob]');
    if (padSplitKnob && this.root.contains(padSplitKnob)) {
      this.keyboardHoldGesture.start(event, () => {
        this.suppressBottomViewClickUntil = performance.now() + 900;
        this.openCcLearn({ kind: 'pad-filter', filter: padSplitKnob.dataset.padSplitKnob === 'high' ? 'high' : 'low' }, padSplitKnob);
      });
      return;
    }
    if (keyboardButton && this.root.contains(keyboardButton)) {
      this.keyboardHoldGesture.start(event, () => {
        this.suppressBottomViewClickUntil = performance.now() + 900;
        this.togglePadsSplitView();
      });
      return;
    }

    const outputKnob = eventTarget.closest('.player-output-knob') ? this.knobInputForTarget(eventTarget) : null;
    if (outputKnob && this.root.contains(outputKnob)) {
      this.startKnobDrag(event, null);
      return;
    }

    const inputButton = eventTarget.closest<HTMLButtonElement>(
      '[data-action="toggle-sustain-input"], [data-action="toggle-modulation-input"]',
    );
    if (inputButton && this.root.contains(inputButton)) {
      const moduleNumber = Number.parseInt(inputButton.dataset.module ?? '', 10);
      const input = inputButton.dataset.action === 'toggle-sustain-input' ? 'sustain' : 'modulation';
      if (Number.isInteger(moduleNumber) && input === 'modulation') {
        // Segurar o MOD vira a página: MOD ⇄ BEND (igual ao iPad/Mac).
        if (!this.desktopRuntime) {
          this.ccControlHoldGesture.start(event, () => {
            this.suppressNextCcControlClick = inputButton;
            window.setTimeout(() => {
              if (this.suppressNextCcControlClick === inputButton) this.suppressNextCcControlClick = null;
            }, 900);
            this.toggleModuleBendPage(moduleNumber);
          });
        }
        return;
      }
      if (Number.isInteger(moduleNumber)) {
        this.startCcControlLearn(event, inputButton, { kind: 'module-input', moduleNumber, input });
      }
      return;
    }

    const padsEffectsButton = eventTarget.closest<HTMLButtonElement>('[data-action="show-pads-effects"]');
    if (padsEffectsButton && this.root.contains(padsEffectsButton)) {
      this.startModuleSoloLearnMenu(event, padsEffectsButton);
      return;
    }

    const powerButton = eventTarget.closest<HTMLButtonElement>('[data-action="toggle-module"]');
    if (powerButton && this.root.contains(powerButton)) {
      const moduleNumber = Number.parseInt(powerButton.dataset.module ?? '', 10);
      if (Number.isInteger(moduleNumber)) {
        this.startModulePowerLearnChoice(event, powerButton, moduleNumber);
      }
      return;
    }

    const tempoStepButton = eventTarget.closest<HTMLButtonElement>('[data-action="adjust-tempo"]');
    if (tempoStepButton && this.root.contains(tempoStepButton)) {
      const direction = Number(tempoStepButton.dataset.tempoStep) > 0 ? 1 : -1;
      this.startCcControlLearn(event, tempoStepButton, { kind: 'tempo-adjust', direction });
      return;
    }

    const octaveButton = eventTarget.closest<HTMLButtonElement>('[data-action="octave-up"], [data-action="octave-down"]');
    if (octaveButton && this.root.contains(octaveButton)) {
      const moduleNumber = Number.parseInt(octaveButton.dataset.module ?? '', 10);
      if (Number.isInteger(moduleNumber)) {
        // Segurar Oct+ ou Oct- vira a página: OCT ⇄ TRS. O MIDI learn dos
        // botões continua no menu de learn (clique direito no computador).
        this.ccControlHoldGesture.start(event, () => {
          this.suppressNextCcControlClick = octaveButton;
          window.setTimeout(() => {
            if (this.suppressNextCcControlClick === octaveButton) this.suppressNextCcControlClick = null;
          }, 900);
          this.toggleModuleTransposePage(moduleNumber);
        });
      }
      return;
    }

    const keyboardKey = eventTarget.closest<HTMLButtonElement>('[data-on-screen-key]');
    if (keyboardKey && this.root.contains(keyboardKey)) {
      this.releasePressedKeyboardKey();
      keyboardKey.classList.add('is-pressed');
      this.pressedKeyboardKey = { button: keyboardKey, pointerId: event.pointerId };
      if (keyboardKey.dataset.onScreenCharacter) {
        this.keyboardAccentGesture.start(event, () => {
          if (!openOnScreenAccentOptions(keyboardKey)) return;
          const blockClick = (clickEvent: Event) => {
            clickEvent.preventDefault();
            clickEvent.stopImmediatePropagation();
          };
          keyboardKey.addEventListener('click', blockClick, { capture: true, once: true });
          window.setTimeout(() => keyboardKey.removeEventListener('click', blockClick, true), 900);
        });
      }
    }

    const metronomeButton = eventTarget.closest<HTMLButtonElement>('.player-metronome-button[data-action="toggle-metronome"]');
    if (metronomeButton) {
      if (!this.desktopRuntime) {
        this.metronomeHoldGesture.start(event, () => {
          this.suppressNextMetronomeClick = true;
          window.setTimeout(() => { this.suppressNextMetronomeClick = false; }, 900);
          this.openModal('metronome', null, metronomeButton);
        });
      }
      return;
    }

    const tempoButton = eventTarget.closest<HTMLButtonElement>('[data-action="tap-tempo"]');
    if (tempoButton) {
      event.preventDefault();
      tempoButton.setPointerCapture(event.pointerId);
      this.tempoDrag = { button: tempoButton, pointerId: event.pointerId, startY: event.clientY,
        startX: event.clientX, startBpm: this.metronome.getBpm(), moved: false, held: false };
      if (!this.desktopRuntime) {
        this.tempoHoldGesture.start(event, () => {
          if (this.tempoDrag) this.tempoDrag.held = true;
          this.suppressNextTempoClick = true;
          window.setTimeout(() => { this.suppressNextTempoClick = false; }, 900);
          this.openModal('tempo-edit', null, tempoButton);
        });
      }
      return;
    }

    const outputFader = eventTarget.closest<HTMLElement>('[data-horizontal-output-fader]');
    if (outputFader && this.root.contains(outputFader)) {
      const input = outputFader.querySelector<HTMLInputElement>('[data-output-level]');
      if (!input) return;
      event.preventDefault();
      this.outputFaderDrag = {
        fader: outputFader,
        input,
        pointerId: event.pointerId,
        startX: event.clientX,
        startY: event.clientY,
        moved: false,
      };
      outputFader.setPointerCapture(event.pointerId);
      input.focus({ preventScroll: true });
      const outputBus = input.dataset.outputLevel;
      if (!this.desktopRuntime && isOutputBus(outputBus)) {
        this.outputFaderLearnGesture.start(event, () => {
          if (outputFader.hasPointerCapture(event.pointerId)) outputFader.releasePointerCapture(event.pointerId);
          this.outputFaderDrag = null;
          this.openCcLearn({ kind: 'output-volume', bus: outputBus }, outputFader);
        });
      }
      this.updateOutputFaderFromPointer(this.outputFaderDrag, event.clientX);
      return;
    }

    const metronomeFader = eventTarget.closest<HTMLElement>('[data-metronome-output-fader]');
    if (metronomeFader && this.root.contains(metronomeFader)) {
      const input = metronomeFader.querySelector<HTMLInputElement>('[data-metronome-output-volume]');
      if (!input) return;
      event.preventDefault();
      this.metronomeFaderDrag = {
        fader: metronomeFader,
        input,
        pointerId: event.pointerId,
        startX: event.clientX,
        startY: event.clientY,
        moved: false,
      };
      metronomeFader.setPointerCapture(event.pointerId);
      input.focus({ preventScroll: true });
      if (!this.desktopRuntime) {
        this.metronomeFaderLearnGesture.start(event, () => {
          if (metronomeFader.hasPointerCapture(event.pointerId)) metronomeFader.releasePointerCapture(event.pointerId);
          this.metronomeFaderDrag = null;
          this.openCcLearn({ kind: 'metronome-volume' }, metronomeFader);
        });
      }
      this.updateMetronomeFaderFromPointer(this.metronomeFaderDrag, event.clientX);
      return;
    }

    const effectBankButton = eventTarget.closest<HTMLButtonElement>('[data-action="select-effect-bank"]');
    if (effectBankButton && this.root.contains(effectBankButton)) {
      this.startEffectEditHoldGesture(effectBankButton, event);
      return;
    }

    const bankStep = eventTarget.closest<HTMLButtonElement>('[data-action="step-bank"]');
    if (bankStep && this.root.contains(bankStep)) {
      if (!this.desktopRuntime) this.bankHoldGesture.start(event, () => {
        this.suppressNextBankClick = true;
        window.setTimeout(() => { this.suppressNextBankClick = false; }, 900);
        this.openCcLearn({ kind: 'bank-step', direction: Number(bankStep.dataset.direction) < 0 ? -1 : 1 }, bankStep);
      });
      return;
    }

    const bankButton = eventTarget.closest<HTMLButtonElement>('[data-action="show-bank"]');
    if (bankButton && this.root.contains(bankButton)) {
      const bank = bankButton.dataset.bank;
      if (this.isBankId(bank)) {
        this.bankHoldGesture.start(event, () => {
          this.suppressNextBankClick = true;
          window.setTimeout(() => { this.suppressNextBankClick = false; }, 900);
          this.openBankNameEditor(bank, bankButton);
        });
      }
      return;
    }

    const configButton = eventTarget.closest<HTMLButtonElement>('[data-action="open-module-settings"]');
    if (configButton && this.root.contains(configButton)) {
      const moduleNumber = Number(configButton.dataset.module);
      if (Number.isInteger(moduleNumber) && !this.desktopRuntime) {
        this.moduleConfigHoldGesture.start(event, () => {
          this.suppressNextModuleConfigClick = true;
          window.setTimeout(() => { this.suppressNextModuleConfigClick = false; }, 900);
          this.openModuleFavoriteSave(moduleNumber, configButton);
        });
      }
      return;
    }

    // Toque longo num limitador de Key Range volta a faixa para A-1..C7.
    const rangeButton = eventTarget.closest<HTMLButtonElement>('[data-action="learn-note-range"]');
    if (rangeButton && this.root.contains(rangeButton)) {
      const moduleNumber = Number(rangeButton.dataset.module);
      if (Number.isInteger(moduleNumber) && !this.desktopRuntime) {
        this.noteRangeHoldGesture.start(event, () => {
          this.suppressNextNoteRangeClick = true;
          window.setTimeout(() => { this.suppressNextNoteRangeClick = false; }, 900);
          this.resetModuleNoteRange(moduleNumber);
        });
      }
      return;
    }

    const presetButton = eventTarget.closest<HTMLButtonElement>('.player-preset-button');
    if (presetButton && this.root.contains(presetButton)) {
      this.startPresetHoldGesture(presetButton, event);
      return;
    }

    const moduleSoundButton = eventTarget.closest<HTMLButtonElement>('.player-module__sound-button');
    if (moduleSoundButton && this.root.contains(moduleSoundButton)) {
      if (!this.desktopRuntime) event.preventDefault();
      this.startModuleSoloHoldGesture(moduleSoundButton, event);
      return;
    }

    const triggerButton = eventTarget.closest<HTMLButtonElement>('button[data-performance-kind]');
    if (!triggerButton || !this.root.contains(triggerButton)) return;

    if (this.effectEditMode && triggerButton.dataset.performanceKind === 'effect') {
      this.openEffectPadEditor(triggerButton);
      return;
    }

    if (this.openPerformanceDownloadIfNeeded(triggerButton)) {
      event.preventDefault();
      return;
    }

    this.activatePerformanceButton(triggerButton);
  }

  private onRootPointerMove(event: PointerEvent): void {
    this.keyboardAccentGesture.move(event);
    this.metronomeHoldGesture.move(event);
    this.tempoHoldGesture.move(event);
    this.ccControlHoldGesture.move(event);
    this.bankHoldGesture.move(event);
    this.transportHoldGesture.move(event);
    this.keyboardHoldGesture.move(event);
    this.moduleConfigHoldGesture.move(event);
    this.noteRangeHoldGesture.move(event);
    if (this.tempoDrag?.pointerId === event.pointerId) {
      const drag = this.tempoDrag;
      if (Math.hypot(event.clientX - drag.startX, event.clientY - drag.startY) >= (this.desktopRuntime ? 3 : 8)) {
        drag.moved = true;
        this.tempoHoldGesture.cancel();
      }
      if (drag.moved && this.desktopRuntime) {
        event.preventDefault();
        this.metronome.setBpm(drag.startBpm + Math.round((drag.startY - event.clientY) / 3) * 0.5);
        this.markPlayerStateChanged();
      }
      return;
    }
    if (this.knobDrag?.pointerId === event.pointerId) {
      this.knobCcLearnGesture.move(event);
      this.moveKnobDrag(event);
      return;
    }
    if (this.outputFaderDrag?.pointerId === event.pointerId) {
      event.preventDefault();
      if (Math.hypot(event.clientX - this.outputFaderDrag.startX, event.clientY - this.outputFaderDrag.startY) > 8) {
        this.outputFaderDrag.moved = true;
      }
      this.outputFaderLearnGesture.move(event);
      this.updateOutputFaderFromPointer(this.outputFaderDrag, event.clientX);
      return;
    }
    if (this.metronomeFaderDrag?.pointerId === event.pointerId) {
      event.preventDefault();
      if (Math.hypot(event.clientX - this.metronomeFaderDrag.startX, event.clientY - this.metronomeFaderDrag.startY) > 8) {
        this.metronomeFaderDrag.moved = true;
      }
      this.metronomeFaderLearnGesture.move(event);
      this.updateMetronomeFaderFromPointer(this.metronomeFaderDrag, event.clientX);
      return;
    }
    const tracksGesture = this.tracksHoldGesture;
    if (tracksGesture?.pointerId === event.pointerId) {
      if (Math.hypot(event.clientX - tracksGesture.startX, event.clientY - tracksGesture.startY) > 10) {
        this.clearTracksHoldGesture();
      }
      return;
    }
    const effectEditGesture = this.effectEditHoldGesture;
    if (effectEditGesture?.pointerId === event.pointerId) {
      if (Math.hypot(event.clientX - effectEditGesture.startX, event.clientY - effectEditGesture.startY) > 10) {
        this.clearEffectEditHoldGesture();
      }
      return;
    }
    const soloGesture = this.moduleSoloHoldGesture;
    if (soloGesture?.pointerId === event.pointerId) {
      if (Math.hypot(event.clientX - soloGesture.startX, event.clientY - soloGesture.startY) > 10) {
        this.clearModuleSoloHoldGesture();
      }
      return;
    }
    const gesture = this.presetHoldGesture;
    if (!gesture || gesture.pointerId !== event.pointerId) return;
    if (Math.hypot(event.clientX - gesture.startX, event.clientY - gesture.startY) > 10) {
      this.clearPresetHoldGesture();
    }
  }

  private onRootPointerEnd(event: PointerEvent): void {
    // Pad de efeito em Gate com Continue Press: sai o dedo, para o som.
    this.releaseHeldEffectPads();
    this.keyboardAccentGesture.end(event);
    if (this.pressedKeyboardKey?.pointerId === event.pointerId) this.releasePressedKeyboardKey();
    this.metronomeHoldGesture.end(event);
    this.tempoHoldGesture.end(event);
    this.ccControlHoldGesture.end(event);
    this.bankHoldGesture.end(event);
    this.transportHoldGesture.end(event);
    this.keyboardHoldGesture.end(event);
    this.moduleConfigHoldGesture.end(event);
    this.noteRangeHoldGesture.end(event);
    if (this.tempoDrag?.pointerId === event.pointerId) {
      const drag = this.tempoDrag;
      this.tempoDrag = null;
      if (drag.button.hasPointerCapture(event.pointerId)) drag.button.releasePointerCapture(event.pointerId);
      if (event.type === 'pointerup' && !drag.moved && !drag.held && !this.suppressNextTempoClick) {
        this.metronome.tap(event.timeStamp);
        this.markPlayerStateChanged();
      }
      this.suppressNextTempoClick = false;
      return;
    }
    if (this.knobDrag?.pointerId === event.pointerId) {
      this.knobCcLearnGesture.end(event);
      this.endKnobDrag(event);
      return;
    }
    if (this.outputFaderDrag?.pointerId === event.pointerId) {
      this.outputFaderLearnGesture.end(event);
      const drag = this.outputFaderDrag;
      const { fader } = drag;
      if (fader.hasPointerCapture(event.pointerId)) fader.releasePointerCapture(event.pointerId);
      const outputBus = drag.input.dataset.outputLevel;
      if (
        !drag.moved
        && isOutputBus(outputBus)
        && this.faderDoubleTap.register(`output:${outputBus}`, event.timeStamp)
      ) {
        this.outputLevels[outputBus] = 0;
        this.renderOutputLevels();
        this.applyMusicOutput();
      }
      this.outputFaderDrag = null;
      this.markPlayerStateChanged();
    }
    if (this.metronomeFaderDrag?.pointerId === event.pointerId) {
      this.metronomeFaderLearnGesture.end(event);
      const drag = this.metronomeFaderDrag;
      const { fader } = drag;
      if (fader.hasPointerCapture(event.pointerId)) fader.releasePointerCapture(event.pointerId);
      if (!drag.moved && this.faderDoubleTap.register('metronome', event.timeStamp)) {
        this.metronome.setVolume(1);
        this.renderMetronomeState();
      }
      this.metronomeFaderDrag = null;
      this.markPlayerStateChanged();
    }
    if (this.tracksHoldGesture?.pointerId === event.pointerId) this.clearTracksHoldGesture();
    if (this.capturedTracksPointer?.pointerId === event.pointerId) {
      this.releaseCapturedTracksPointer();
    }
    if (this.effectEditHoldGesture?.pointerId === event.pointerId) this.clearEffectEditHoldGesture();
    if (this.presetHoldGesture?.pointerId === event.pointerId) this.clearPresetHoldGesture();
    if (this.moduleSoloHoldGesture?.pointerId === event.pointerId) this.clearModuleSoloHoldGesture();
  }

  private startCcControlLearn(
    event: PointerEvent,
    trigger: HTMLElement,
    target: CcLearnTarget,
    suppressClick = true,
  ): void {
    if (this.desktopRuntime) return;
    this.ccControlHoldGesture.start(event, () => {
      if (suppressClick) {
        this.suppressNextCcControlClick = trigger;
        window.setTimeout(() => {
          if (this.suppressNextCcControlClick === trigger) this.suppressNextCcControlClick = null;
        }, 900);
      }
      this.openCcLearn(target, trigger);
    });
  }

  private startModulePowerLearnChoice(
    event: PointerEvent,
    trigger: HTMLButtonElement,
    moduleNumber: number,
  ): void {
    if (this.desktopRuntime) return;
    this.ccControlHoldGesture.start(event, () => {
      this.suppressNextCcControlClick = trigger;
      window.setTimeout(() => {
        if (this.suppressNextCcControlClick === trigger) this.suppressNextCcControlClick = null;
      }, 900);
      if (mobilePlayer || desktopPlayer) this.openCcLearn({ kind: 'module-power', moduleNumber }, trigger);
      else this.openModal('module-power-learn-choice', moduleNumber, trigger);
    });
  }

  // Toque longo no botão Pads/Effects abre o menu que mapeia o SOLO de cada
  // módulo por MIDI. No computador o mesmo menu abre com o clique direito.
  private startModuleSoloLearnMenu(event: PointerEvent, trigger: HTMLButtonElement): void {
    if (this.desktopRuntime) return;
    this.ccControlHoldGesture.start(event, () => {
      this.suppressNextCcControlClick = trigger;
      window.setTimeout(() => {
        if (this.suppressNextCcControlClick === trigger) this.suppressNextCcControlClick = null;
      }, 900);
      this.openModal('module-solo-learn-menu', null, trigger);
    });
  }

  private releasePressedKeyboardKey(): void {
    this.pressedKeyboardKey?.button.classList.remove('is-pressed');
    this.pressedKeyboardKey = null;
  }

  private updateOutputFaderFromPointer(drag: OutputFaderDrag, clientX: number): void {
    const outputBus = drag.input.dataset.outputLevel;
    const bounds = drag.fader.getBoundingClientRect();
    if (!isOutputBus(outputBus) || bounds.width <= 0) return;
    const position = Math.min(100, Math.max(0, ((clientX - bounds.left) / bounds.width) * 100));
    const value = outputDbFromPosition(position);
    this.outputLevels[outputBus] = value;
    drag.input.value = String(outputPosition(value));
    drag.input.setAttribute('aria-valuetext', formatOutputDb(value));
    drag.fader.style.setProperty('--output-position', `${outputPosition(value)}%`);
    const output = drag.fader.parentElement?.querySelector<HTMLOutputElement>('[data-output-value]');
    if (output) output.value = formatOutputDb(value);
    if (outputBus === 'music' || outputBus === 'effects') this.applyMusicOutput();
  }

  private updateMetronomeFaderFromPointer(drag: MetronomeFaderDrag, clientX: number): void {
    const bounds = drag.fader.getBoundingClientRect();
    if (bounds.width <= 0) return;
    const volume = Math.min(100, Math.max(0, ((clientX - bounds.left) / bounds.width) * 100));
    const db = outputDbFromPosition(volume);
    this.metronome.setVolume(volume <= 0 ? 0 : 10 ** (db / 20));
    drag.input.value = String(volume);
    drag.input.setAttribute('aria-valuetext', formatOutputDb(db));
    drag.fader.style.setProperty('--output-position', `${volume}%`);
    const output = drag.fader.parentElement?.querySelector<HTMLOutputElement>('[data-metronome-output-value]');
    if (output) output.value = formatOutputDb(db);
  }

  /** Play/Stop ou REC sob o ponteiro (pelo retângulo: o Play fica desativado sem música). */
  private transportLearnTargetAt(event: MouseEvent): { target: CcLearnTarget; button: HTMLElement } | null {
    const inside = (button: HTMLElement | null) => {
      if (!button) return false;
      const box = button.getBoundingClientRect();
      return box.width > 0 && event.clientX >= box.left && event.clientX <= box.right
        && event.clientY >= box.top && event.clientY <= box.bottom;
    };
    const play = this.root.querySelector<HTMLElement>('.player-top-transport [data-transport-action="play-stop"]');
    if (inside(play)) return { target: { kind: 'track-play' }, button: play! };
    const rec = this.root.querySelector<HTMLElement>('.player-top-transport [data-record-action="toggle"]');
    if (inside(rec)) return { target: { kind: 'track-rec' }, button: rec! };
    return null;
  }

  private onRootContextMenu(event: Event): void {
    const target = event.target;
    if (!this.desktopRuntime || !(target instanceof Element)) return;
    event.preventDefault();

    const transportLearn = typeof (event as MouseEvent).clientX === 'number' ? this.transportLearnTargetAt(event as MouseEvent) : null;
    if (transportLearn) {
      this.openCcLearn(transportLearn.target, transportLearn.button);
      return;
    }

    // Knobs do filtro na lateral de Pads + FX: clique direito abre o Learn (toque abre o modal).
    const padSplitKnob = target.closest<HTMLElement>('[data-pad-split-knob]');
    if (padSplitKnob) {
      this.openCcLearn({ kind: 'pad-filter', filter: padSplitKnob.dataset.padSplitKnob === 'high' ? 'high' : 'low' }, padSplitKnob);
      return;
    }

    if (target.closest('[data-action="toggle-bottom-view"]') && !this.cellularLayout) {
      this.togglePadsSplitView();
      return;
    }

    // O Mac não tem o Legato no Modo: lá o clique direito não abre nada.
    const voiceModeButton = target.closest<HTMLButtonElement>('button[data-module-setting-action="toggle-voice-mode"]');
    if (voiceModeButton && !desktopPlayer && this.modal && this.currentModalKind === 'module-settings' && this.currentModalModuleNumber !== null) {
      this.openChildModal('module-voice-mode', this.currentModalModuleNumber, voiceModeButton);
      return;
    }

    const bankStep = target.closest<HTMLButtonElement>('[data-action="step-bank"]');
    if (bankStep) {
      this.openCcLearn({ kind: 'bank-step', direction: Number(bankStep.dataset.direction) < 0 ? -1 : 1 }, bankStep);
      return;
    }

    // Clique direito em LFO, Tremolo ou Pan do card Mod abre a intensidade do modo.
    const modulationModeButton = target.closest<HTMLButtonElement>('[data-module-modulation-mode]');
    const modulationMode = modulationModeButton?.dataset.moduleModulationMode;
    if (modulationModeButton && this.modal && this.currentModalKind === 'module-settings'
        && isModuleModulationIntensityMode(modulationMode)) {
      const input = this.modal.querySelector<HTMLInputElement>(`[data-module-modulation-intensity="${modulationMode}"]`);
      if (input) this.showKnobFocus(input);
      return;
    }

    const padsEffectsButton = target.closest<HTMLButtonElement>('[data-action="show-pads-effects"]');
    if (padsEffectsButton) {
      this.openModal('module-solo-learn-menu', null, padsEffectsButton);
      return;
    }

    const bankButton = target.closest<HTMLButtonElement>('[data-action="show-bank"]');
    const bank = bankButton?.dataset.bank;
    if (bankButton && this.isBankId(bank)) {
      this.openBankNameEditor(bank, bankButton);
      return;
    }

    const configButton = target.closest<HTMLButtonElement>('[data-action="open-module-settings"]');
    if (configButton) {
      const moduleNumber = Number(configButton.dataset.module);
      if (Number.isInteger(moduleNumber)) this.openModuleFavoriteSave(moduleNumber, configButton);
      return;
    }

    const rangeButton = target.closest<HTMLButtonElement>('[data-action="learn-note-range"]');
    if (rangeButton) {
      const moduleNumber = Number(rangeButton.dataset.module);
      if (Number.isInteger(moduleNumber)) this.resetModuleNoteRange(moduleNumber);
      return;
    }

    const moduleSoundButton = target.closest<HTMLButtonElement>('.player-module__sound-button');
    if (moduleSoundButton) {
      const soloModuleNumber = Number.parseInt(moduleSoundButton.dataset.module ?? '', 10);
      if (Number.isInteger(soloModuleNumber)) this.toggleModuleSolo(soloModuleNumber);
      return;
    }

    const synthPresetButton = target.closest<HTMLButtonElement>('[data-synth-preset]');
    const synthPresetSlot = Number(synthPresetButton?.dataset.synthPreset);
    if (synthPresetButton && Number.isInteger(synthPresetSlot)
        && this.modal && this.currentModalKind === 'module-synth') {
      this.openChildModal('synth-preset-name', synthPresetSlot, synthPresetButton);
      return;
    }

    const presetFavorite = target.closest<HTMLButtonElement>('[data-preset-favorite-id]');
    if (presetFavorite && this.modal && this.currentModalKind === 'sound-selection') {
      this.showPresetFavoriteRemoveConfirmation(this.modal, presetFavorite);
      return;
    }

    const favorite = target.closest<HTMLButtonElement>('[data-module-favorite-id]');
    if (favorite && this.modal && this.currentModalKind === 'sound-selection') {
      this.showModuleFavoriteRemoveConfirmation(this.modal, favorite);
      return;
    }

    const userSoundfont = target.closest<HTMLButtonElement>('[data-user-soundfont-id]');
    if (userSoundfont && this.modal && this.currentModalKind === 'sound-selection') {
      this.showUserSoundfontRemoveConfirmation(this.modal, userSoundfont);
      return;
    }

    const fixedSound = target.closest<HTMLButtonElement>('[data-fixed-sound-id]');
    const fixedSoundId = fixedSound?.dataset.fixedSoundId;
    if (
      fixedSound
      && fixedSoundId
      && !this.isLockedLibrarySound(fixedSoundId)
      && this.modal
      && this.showingSoundLibrary()
    ) {
      this.openLibrarySoundSheet(fixedSoundId);
      return;
    }
    if (
      fixedSound
      && fixedSoundId
      && this.installedFixedSoundIds.has(fixedSoundId)
      && !this.isLockedLibrarySound(fixedSoundId)
      && this.modal
      && this.showingSoundLibrary()
    ) {
      this.selectedCatalogSoundId = fixedSoundId;
      this.openChildModal('sound-download', this.currentModalModuleNumber, fixedSound);
      return;
    }

    const organDrawbar = target.closest<HTMLElement>('[data-organ-drawbar-track]');
    if (organDrawbar && this.currentModalKind === 'module-organ' && this.currentModalModuleNumber === 7) {
      const learnTarget = this.ccLearnTargetForOrganDrawbar(organDrawbar, this.currentModalModuleNumber);
      if (learnTarget) this.openCcLearn(learnTarget, organDrawbar);
      return;
    }

    if (target.closest('[data-arpeggiator-divisions]') && this.modal && this.currentModalModuleNumber !== null) {
      const mouse = event as MouseEvent;
      this.showArpeggiatorRateMenu(mouse.clientX, mouse.clientY);
      return;
    }

    const faderInput = target.closest('bronze-vfader')?.querySelector<HTMLInputElement>('input[type="range"]');
    if (faderInput && this.currentModalModuleNumber !== null) {
      const learnTarget = this.ccLearnTargetForKnob(faderInput, this.currentModalModuleNumber);
      if (learnTarget) this.openCcLearn(learnTarget, faderInput);
      return;
    }

    const knobInput = this.knobInputForTarget(target);
    if (knobInput) {
      const learnTarget = this.currentModalModuleNumber === null
        ? this.ccLearnTargetForOutputKnob(knobInput)
        : this.ccLearnTargetForKnob(knobInput, this.currentModalModuleNumber);
      if (learnTarget) this.openCcLearn(learnTarget, knobInput);
      return;
    }

    const rotaryToggleButton = target.closest<HTMLButtonElement>('[data-module-rotary-toggle]');
    if (rotaryToggleButton && this.currentModalKind === 'module-settings' && this.currentModalModuleNumber === 7) {
      this.openCcLearn(this.ccLearnTargetForRotaryToggle(), rotaryToggleButton);
      return;
    }

    const rotarySpeedButton = target.closest<HTMLButtonElement>('[data-module-rotary-speed]');
    const rotaryLearnTarget = rotarySpeedButton ? this.ccLearnTargetForRotarySpeed(rotarySpeedButton) : null;
    if (rotarySpeedButton && rotaryLearnTarget) {
      this.openCcLearn(rotaryLearnTarget, rotarySpeedButton);
      return;
    }

    const moduleFader = target.closest<HTMLElement>('[data-module-fader]');
    const moduleNumber = Number(moduleFader?.dataset.moduleFader);
    if (moduleFader && Number.isInteger(moduleNumber)) {
      this.openCcLearn({ kind: 'module-volume', moduleNumber }, moduleFader);
      return;
    }

    const outputFader = target.closest<HTMLElement>('[data-horizontal-output-fader], [data-output-fader]');
    const outputBus = outputFader?.dataset.horizontalOutputFader ?? outputFader?.dataset.outputFader;
    if (outputFader && isOutputBus(outputBus)) {
      this.openCcLearn({ kind: 'output-volume', bus: outputBus }, outputFader);
      return;
    }

    const metronomeFader = target.closest<HTMLElement>('[data-metronome-output-fader]');
    if (metronomeFader) {
      this.openCcLearn({ kind: 'metronome-volume' }, metronomeFader);
      return;
    }

    const delayTap = target.closest<HTMLElement>('[data-module-delay-tap]');
    if (delayTap && this.currentModalModuleNumber !== null) {
      this.openCcLearn({
        kind: 'module-control',
        moduleNumber: this.currentModalModuleNumber,
        control: 'delay:tap',
        label: 'Tap do Delay',
      }, delayTap);
      return;
    }

    const inputToggle = target.closest<HTMLButtonElement>(
      '[data-action="toggle-sustain-input"], [data-action="toggle-modulation-input"]',
    );
    if (inputToggle) {
      const inputModule = Number(inputToggle.dataset.module);
      const input = inputToggle.dataset.action === 'toggle-sustain-input' ? 'sustain' : 'modulation';
      // Clique direito no MOD vira a página MOD ⇄ BEND, como no Mac.
      if (Number.isInteger(inputModule) && input === 'modulation') {
        this.toggleModuleBendPage(inputModule);
        return;
      }
      if (Number.isInteger(inputModule)) {
        this.openCcLearn({ kind: 'module-input', moduleNumber: inputModule, input }, inputToggle);
      }
      return;
    }

    const power = target.closest<HTMLButtonElement>('[data-action="toggle-module"]');
    if (power) {
      const powerModule = Number(power.dataset.module);
      // Mac/iPad: o ON/OFF abre direto o Learn dele (o SOLO fica no Pads - Efects).
      if (Number.isInteger(powerModule)) {
        if (mobilePlayer || desktopPlayer) this.openCcLearn({ kind: 'module-power', moduleNumber: powerModule }, power);
        else this.openModal('module-power-learn-choice', powerModule, power);
      }
      return;
    }

    const octave = target.closest<HTMLButtonElement>('[data-action="octave-up"], [data-action="octave-down"]');
    if (octave) {
      const octaveModule = Number(octave.dataset.module);
      if (Number.isInteger(octaveModule)) {
        this.openCcLearn({
          kind: 'module-octave',
          moduleNumber: octaveModule,
          direction: octave.dataset.action === 'octave-up' ? 1 : -1,
        }, octave);
      }
      return;
    }

    const tempoStepButton = target.closest<HTMLButtonElement>('[data-action="adjust-tempo"]');
    if (tempoStepButton) {
      const direction = Number(tempoStepButton.dataset.tempoStep) > 0 ? 1 : -1;
      this.openCcLearn({ kind: 'tempo-adjust', direction }, tempoStepButton);
      return;
    }

    const tempoButton = target.closest<HTMLButtonElement>('[data-action="tap-tempo"]');
    if (tempoButton) {
      this.openModal('tempo-edit', null, tempoButton);
      return;
    }

    const metronomeButton = target.closest<HTMLButtonElement>('[data-action="toggle-metronome"]');
    if (metronomeButton) {
      this.openModal('metronome', null, metronomeButton);
      return;
    }

    const brandButton = target.closest<HTMLButtonElement>('[data-action="open-about"]');
    if (brandButton) {
      this.setChordDisplay(!this.showChords);
      return;
    }

    const effectBankButton = target.closest<HTMLButtonElement>('[data-action="select-effect-bank"]');
    const effectBank = effectBankButton?.dataset.effectBank;
    if (effectBankButton && this.isEffectBankId(effectBank)) {
      this.activeEffectBank = effectBank;
      this.toggleEffectPadEditing();
      return;
    }

    const presetButton = target.closest<HTMLButtonElement>('.player-preset-button');
    const presetNumber = Number(presetButton?.dataset.preset);
    if (presetButton && Number.isInteger(presetNumber)) {
      this.openModal('preset-name', presetNumber, presetButton);
      return;
    }

    const performanceButton = target.closest<HTMLButtonElement>('[data-performance-kind]');
    const performance = performanceButton ? readPerformanceTrigger(performanceButton) : null;
    if (performanceButton && performance?.kind === 'note') {
      this.openCcLearn({ kind: 'pad', bank: this.activePadBank, note: performance.value }, performanceButton);
    } else if (
      performanceButton
      && performance?.kind === 'effect'
      && Number.isInteger(Number(performance.value))
    ) {
      this.openCcLearn({
        kind: 'effect',
        bank: this.activeEffectBank,
        effectNumber: Number(performance.value),
      }, performanceButton);
    }
  }

  private startEffectEditHoldGesture(button: HTMLButtonElement, event: PointerEvent): void {
    if (this.desktopRuntime) return;
    this.clearEffectEditHoldGesture();
    const bank = button.dataset.effectBank;
    if (!this.isEffectBankId(bank)) return;
    const timer = window.setTimeout(() => {
      this.effectEditHoldGesture = null;
      this.suppressNextEffectBankClick = true;
      window.setTimeout(() => {
        this.suppressNextEffectBankClick = false;
      }, 900);
      this.activeEffectBank = bank;
      this.toggleEffectPadEditing();
    }, 560);
    this.effectEditHoldGesture = {
      button,
      pointerId: event.pointerId,
      startX: event.clientX,
      startY: event.clientY,
      timer,
    };
  }

  private clearEffectEditHoldGesture(): void {
    if (!this.effectEditHoldGesture) return;
    window.clearTimeout(this.effectEditHoldGesture.timer);
    this.effectEditHoldGesture = null;
  }

  private clearTracksHoldGesture(): void {
    if (!this.tracksHoldGesture) return;
    window.clearTimeout(this.tracksHoldGesture.timer);
    this.tracksHoldGesture = null;
  }

  private releaseCapturedTracksPointer(): void {
    if (!this.capturedTracksPointer) return;
    const { button, pointerId } = this.capturedTracksPointer;
    if (button.hasPointerCapture(pointerId)) button.releasePointerCapture(pointerId);
    this.capturedTracksPointer = null;
  }

  private togglePadsSplitView(): void {
    if (this.padsSplitOpen) this.closePadsSplitView();
    else this.openPadsSplitView();
  }

  private padsSplitAvailable(): boolean {
    return !this.cellularLayout;
  }

  /** Lateral de Pads + FX: o mesmo espaço da playlist lateral, com a própria
   *  tela de Pads/Efeitos movida para lá (abas Pad 1/2, 6x2, filtro, ◀ banco ▶, 4x3). */
  private openPadsSplitView(): void {
    if (!this.padsSplitAvailable() || this.padsSplitOpen) return;
    this.closeModal(false);
    this.closeTracksSplitView();
    if (this.activeView === 'pads-effects') this.showPadsEffects();
    const screen = this.root.querySelector<HTMLElement>('.player-screen');
    const padsView = this.root.querySelector<HTMLElement>('[data-player-view="pads-effects"]');
    if (!screen || !padsView?.parentElement) return;
    this.effectEditMode = false;
    this.padsViewHome = { parent: padsView.parentElement, next: padsView.nextSibling };
    screen.insertAdjacentHTML('beforeend',
      '<aside class="tracks-split-panel pads-split-panel" data-pads-split-panel aria-label="Pads e efeitos"></aside>');
    const panel = screen.querySelector<HTMLElement>('[data-pads-split-panel]');
    if (!panel) return;
    panel.append(padsView);
    padsView.hidden = false;
    this.padsSplitOpen = true;
    screen.classList.add('is-tracks-split', 'is-pads-split');
    this.syncKeyboardRange();
    this.renderActivePadBank();
    this.renderActiveEffectBank();
    this.renderBottomView();
  }

  private closePadsSplitView(): void {
    if (!this.padsSplitOpen) return;
    this.padsSplitOpen = false;
    this.releaseHeldEffectPads();
    this.setPadFilterModalOpen(false);
    const screen = this.root.querySelector<HTMLElement>('.player-screen');
    const padsView = this.root.querySelector<HTMLElement>('[data-player-view="pads-effects"]');
    const home = this.padsViewHome;
    if (padsView && home) {
      home.parent.insertBefore(padsView, home.next && home.next.parentNode === home.parent ? home.next : null);
    }
    this.padsViewHome = null;
    screen?.querySelector('[data-pads-split-panel]')?.remove();
    screen?.classList.remove('is-tracks-split', 'is-pads-split');
    this.syncKeyboardRange();
    if (padsView) padsView.hidden = this.activeView === 'bank';
    this.renderBottomView();
  }

  private openTracksSplitView(): void {
    this.closeModal(false);
    this.closePadsSplitView();
    this.closeTracksSplitView();
    const screen = this.root.querySelector<HTMLElement>('.player-screen');
    if (!screen) return;
    // Com a playlist aberta os módulos ficam compactos e tudo cabe nos 70%:
    // não há mais barra de arraste horizontal.
    screen.insertAdjacentHTML('beforeend', createTracksSplitPanelMarkup());
    const panel = screen.querySelector<HTMLElement>('.tracks-split-panel');
    if (!panel) return;
    screen.classList.add('is-tracks-split');
    this.syncKeyboardRange();
    this.splitTracksController = new TracksPanelController(
      panel,
      this.trackLibrary,
      {
        autoEnabled: this.tracksAutoEnabled,
        loopEnabled: this.tracksLoopEnabled,
        initialPlaylistId: this.tracksActivePlaylistId,
        getPlaybackSnapshot: () => this.trackTransport?.getSnapshot() ?? this.trackPlaybackSnapshot,
        onActivePlaylistChanged: (id) => this.setActiveTracksPlaylist(id),
        loopClickEnabled: this.loopClickEnabled,
        onLoopPlaylistChanged: (isLoop) => this.setLoopPlaylistSelected(isLoop),
        onLoopClickChanged: (enabled) => {
          this.loopClickEnabled = enabled;
          this.trackTransport?.setLoopClickEnabled(enabled);
          this.markPlayerStateChanged();
        },
        onAutoEnabledChanged: (enabled) => this.setTracksAutoEnabled(enabled),
        onLoopEnabledChanged: (enabled) => this.setTracksLoopEnabled(enabled),
        onTrackSelected: (track) => this.selectTrack(track),
        onTrackPlayToggled: (track) => { void this.trackTransport?.playTrackNow(track); },
        onVisibleTracksChanged: (tracks) => this.updateVisibleTrackSequence(tracks),
        onTracksDeleting: (tracks) => this.deleteStoredTracks(tracks),
        onRecordingExport: (track, format) => exportRecording(track, format),
        onRecordingDelete: (track) => this.deleteRecordingTrack(track),
        isLibraryUnlocked: () => this.libraryUnlock.unlocked,
        downloadCatalogLoop: (url) => fetchCatalogLoop(url),
      },
    );
    this.splitTracksController.mount();
  }

  private closeTracksSplitView(): void {
    this.splitTracksController?.destroy();
    this.splitTracksController = null;
    const screen = this.root.querySelector<HTMLElement>('.player-screen');
    screen?.classList.remove('is-tracks-split');
    screen?.querySelector('.tracks-split-panel')?.remove();
    this.syncKeyboardRange();
  }

  /** Com a tela dividida (playlist ou Pads + FX ao lado) o teclado fica com cinco oitavas, C1 a C6. */
  private syncKeyboardRange(): void {
    const split = this.root.querySelector('.player-screen')?.classList.contains('is-tracks-split') ?? false;
    const [first, last] = split ? SPLIT_KEYBOARD_RANGE : FULL_KEYBOARD_RANGE;
    this.performanceKeyboard?.setRange(first, last);
  }

  private selectTrack(track: LocalTrack): void {
    void this.trackTransport?.selectTrack(track);
  }

  private handleTrackPlaybackSnapshot(snapshot: TrackPlaybackSnapshot): void {
    if (snapshot.loopPlaying) this.metronome.stop();
    const loopStateChanged = this.trackPlaybackSnapshot.loopPlaying !== snapshot.loopPlaying;
    const songChanged = this.trackPlaybackSnapshot.selectedTrackId !== snapshot.selectedTrackId;
    this.trackPlaybackSnapshot = snapshot;
    if (songChanged && !this.portableBackupBusy) this.schedulePlayerStateSave();
    if (loopStateChanged) this.renderMetronomeState();
    this.renderQueuedTrackName(snapshot.queuedTrackName);
    this.tracksPanelController?.syncPlayback(snapshot);
    this.splitTracksController?.syncPlayback(snapshot);
    this.ensureAutomaticQueue();
  }

  private renderQueuedTrackName(trackName: string | null): void {
    const viewport = this.root.querySelector<HTMLElement>('[data-next-track-name]');
    const label = viewport?.querySelector<HTMLElement>('span');
    if (!viewport || !label) return;
    const normalizedName = trackName?.trim() ?? '';
    if (normalizedName === this.renderedQueuedTrackName) return;
    this.renderedQueuedTrackName = normalizedName;
    viewport.hidden = normalizedName.length === 0;
    label.textContent = normalizedName;
    label.classList.remove('is-marquee');
    viewport.style.setProperty('--next-track-viewport-width', `${viewport.clientWidth}px`);
    if (normalizedName && label.scrollWidth > viewport.clientWidth + 2) {
      label.classList.add('is-marquee');
    }
    viewport.closest<HTMLElement>('.player-next-field')?.setAttribute(
      'aria-label',
      normalizedName ? `Próxima música: ${normalizedName}` : 'Próxima música',
    );
  }

  private setTracksAutoEnabled(enabled: boolean): void {
    this.tracksAutoEnabled = enabled;
    this.markPlayerStateChanged();
    if (!enabled) {
      this.trackTransport?.clearAutoQueue();
      return;
    }
    this.ensureAutomaticQueue();
  }

  private setTracksLoopEnabled(enabled: boolean): void {
    this.tracksLoopEnabled = enabled;
    this.trackTransport?.setLoopEnabled(enabled);
    this.markPlayerStateChanged();
  }

  private setActiveTracksPlaylist(id: string | null): void {
    this.tracksActivePlaylistId = id;
    this.markPlayerStateChanged();
  }

  private updateVisibleTrackSequence(tracks: LocalTrack[]): void {
    this.visibleTrackSequence = [...tracks];
    this.ensureAutomaticQueue();
  }

  private ensureAutomaticQueue(): void {
    const transport = this.trackTransport;
    if (!transport || !this.tracksAutoEnabled) return;
    const snapshot = transport.getSnapshot();
    if (!snapshot.playingTrackId || snapshot.queueSource === 'manual') return;
    const currentIndex = this.visibleTrackSequence.findIndex(({ id }) => id === snapshot.playingTrackId);
    const nextTrack = currentIndex >= 0 ? this.visibleTrackSequence[currentIndex + 1] ?? null : null;
    void transport.setAutoQueue(nextTrack);
  }

  private startPresetHoldGesture(button: HTMLButtonElement, event: PointerEvent): void {
    if (this.desktopRuntime) return;
    this.clearPresetHoldGesture();
    const presetNumber = Number.parseInt(button.dataset.preset ?? '', 10);
    if (!Number.isInteger(presetNumber)) return;

    const timer = window.setTimeout(() => {
      this.presetHoldGesture = null;
      this.suppressNextPresetClick = true;
      window.setTimeout(() => {
        this.suppressNextPresetClick = false;
      }, 900);
      this.openModal('preset-name', presetNumber, button);
    }, 560);
    this.presetHoldGesture = {
      button,
      pointerId: event.pointerId,
      startX: event.clientX,
      startY: event.clientY,
      timer,
    };
  }

  private clearPresetHoldGesture(): void {
    if (!this.presetHoldGesture) return;
    window.clearTimeout(this.presetHoldGesture.timer);
    this.presetHoldGesture = null;
  }

  private startModuleSoloHoldGesture(button: HTMLButtonElement, event: PointerEvent): void {
    if (this.desktopRuntime) return;
    this.clearModuleSoloHoldGesture();
    const moduleNumber = Number.parseInt(button.dataset.module ?? '', 10);
    if (!Number.isInteger(moduleNumber)) return;
    // Prende o ponteiro no próprio botão: sem isso, em alguns navegadores um
    // toque longo sem o dedo se mover perfeitamente parado ainda soltava um
    // clique solto que caía em outro elemento por baixo.
    button.setPointerCapture(event.pointerId);
    const timer = window.setTimeout(() => {
      this.moduleSoloHoldGesture = null;
      if (button.hasPointerCapture(event.pointerId)) button.releasePointerCapture(event.pointerId);
      this.suppressNextModuleSoundClick = true;
      window.setTimeout(() => {
        this.suppressNextModuleSoundClick = false;
      }, 900);
      // Bloqueio direto no próprio botão, na fase de captura: o toque longo
      // solta o dedo bem em cima do clique que ele mesmo gera, e a flag de
      // supressão sozinha corria risco de perder essa corrida.
      const blockClick = (clickEvent: Event) => {
        clickEvent.preventDefault();
        clickEvent.stopImmediatePropagation();
      };
      button.addEventListener('click', blockClick, { capture: true, once: true });
      window.setTimeout(() => button.removeEventListener('click', blockClick, true), 900);
      this.toggleModuleSolo(moduleNumber);
    }, 560);
    this.moduleSoloHoldGesture = {
      button,
      pointerId: event.pointerId,
      startX: event.clientX,
      startY: event.clientY,
      timer,
    };
  }

  private clearModuleSoloHoldGesture(): void {
    if (!this.moduleSoloHoldGesture) return;
    const { button, pointerId, timer } = this.moduleSoloHoldGesture;
    window.clearTimeout(timer);
    if (button.hasPointerCapture(pointerId)) button.releasePointerCapture(pointerId);
    this.moduleSoloHoldGesture = null;
  }

  private toggleModuleSolo(moduleNumber: number): void {
    if (moduleNumber === 7 && this.liteMode) return;
    // Solo único: soar outro módulo substitui o anterior, sem acumular.
    this.soloedModuleNumber = this.soloedModuleNumber === moduleNumber ? null : moduleNumber;
    this.renderModuleSoloState();
    // Solo não altera nem salva o ON/OFF original dos módulos. Ele fecha
    // temporariamente a entrada MIDI dos demais no motor e, ao sair do Solo,
    // restaura exatamente os estados que já estavam no preset.
    this.scheduleNativeEngineSync();
  }

  private renderModuleSoloState(): void {
    const row = this.root.querySelector<HTMLElement>('.player-modules-row');
    if (!row) return;
    row.classList.toggle('has-soloed-module', this.soloedModuleNumber !== null);
    for (const moduleElement of row.querySelectorAll<HTMLElement>('.player-module')) {
      const moduleNumber = Number.parseInt(moduleElement.dataset.module ?? '', 10);
      moduleElement.classList.toggle('is-soloed', moduleNumber === this.soloedModuleNumber);
    }
  }

  private activatePerformanceButton(button: HTMLButtonElement): void {
    const trigger = readPerformanceTrigger(button);
    if (!trigger) return;

    if (trigger.kind === 'note') {
      const previousPads = Array.from(this.padBankSelections.entries())
        .filter((entry): entry is [PadBankId, string] => entry[1] !== null);
      for (const [padBank, note] of previousPads) {
        if (padBank === this.activePadBank && note === trigger.value) continue;
        this.dispatchPerformanceTrigger({
          kind: 'note',
          value: note,
          label: note,
          active: false,
          padBank,
        });
      }
      const active = this.toggleNotePad(trigger.value);
      this.dispatchPerformanceTrigger({
        ...trigger,
        active,
        padBank: this.activePadBank,
      });
      return;
    }

    const effectNumber = Number.parseInt(trigger.value, 10);
    this.triggerEffect(this.activeEffectBank, effectNumber);
  }

  // Infinite Release é polifônico: cada toque ganha seu próprio player e não
  // reinicia as instâncias que ainda estão tocando.
  private async playEffectPadAudio(
    bank: EffectBankId,
    effectNumber: number,
    state: EffectPadState,
  ): Promise<void> {
    const bundledUrl = bank === '1' ? bundledFxOneUrl(effectNumber) : null;
    if (!bundledUrl && !state.audioFileName) return;
    const key = `${bank}:${effectNumber}`;
    let pool = this.effectPadAudio.get(key);
    if (!pool) {
      const file = bundledUrl ? null : await this.effectAudioLibrary.get(bank, effectNumber).catch(() => null);
      if ((!bundledUrl && !file) || !this.mounted) return;
      // Dois toques muito rápidos podem terminar a leitura juntos. Só o
      // primeiro cria a URL; o segundo usa o pool que acabou de ser publicado.
      pool = this.effectPadAudio.get(key);
      if (!pool) {
        pool = {
          url: bundledUrl ?? URL.createObjectURL(file!),
          objectUrl: bundledUrl === null,
          voices: new Set(),
        };
        this.effectPadAudio.set(key, pool);
      }
    }
    const audio = new Audio(pool.url);
    pool.voices.add(audio);
    audio.preload = 'auto';
    const baseGain = Math.pow(10, state.volumeDb / 20);
    const effectsGain = this.outputEnabled.effects ? Math.pow(10, this.outputLevels.effects / 20) : 0;
    this.effectAudioBaseGain.set(audio, baseGain);
    audio.volume = Math.min(1, Math.max(0, baseGain * effectsGain));
    audio.addEventListener('ended', () => this.finishEffectPadAudioVoice(key, audio), { once: true });
    await this.attachEffectMeter(audio);
    await audio.play().then(() => {
      this.scheduleNativeRecoveryAfterEffectStart();
    }).catch(() => {
      this.finishEffectPadAudioVoice(key, audio);
      this.setStatus('Não foi possível tocar o áudio deste efeito.');
    });
  }

  private scheduleNativeRecoveryAfterEffectStart(): void {
    if (!this.iosRuntime || !hookKeysNative.isAvailable()) return;
    if (this.effectAudioRecoveryTimer !== null) window.clearTimeout(this.effectAudioRecoveryTimer);
    // HTMLMediaElement e AVAudioEngine dividem a AVAudioSession. Aguarda a
    // ativação do player da WebView terminar e então confirma que o motor dos
    // módulos/pads continuou recebendo callback.
    this.effectAudioRecoveryTimer = window.setTimeout(() => {
      this.effectAudioRecoveryTimer = null;
      void this.recoverPreservedNativeAudioIfNeeded().then(async () => {
        // Algumas versões do WebKit terminam a troca de sessão depois que o
        // play() já resolveu. A segunda conferência cobre essa janela tardia.
        await new Promise(resolve => window.setTimeout(resolve, 320));
        if (this.mounted) await this.recoverPreservedNativeAudioIfNeeded();
      });
    }, 180);
  }

  private stopEffectPadAudio(bank: EffectBankId, effectNumber: number): void {
    const pool = this.effectPadAudio.get(`${bank}:${effectNumber}`);
    if (!pool) return;
    for (const audio of pool.voices) {
      this.detachEffectMeter(audio);
      audio.pause();
      audio.removeAttribute('src');
    }
    pool.voices.clear();
  }

  private finishEffectPadAudioVoice(key: string, audio: HTMLAudioElement): void {
    this.detachEffectMeter(audio);
    const pool = this.effectPadAudio.get(key);
    if (!pool || !pool.voices.delete(audio)) return;
    audio.removeAttribute('src');
    if (pool.voices.size > 0) return;
    const [bank, effectText] = key.split(':');
    const effectNumber = Number.parseInt(effectText ?? '', 10);
    if (!this.isEffectBankId(bank) || !Number.isInteger(effectNumber)) return;
    const state = this.effectPadStates.get(bank)?.[effectNumber - 1];
    if (!state?.active) return;
    state.active = false;
    if (bank === this.activeEffectBank) this.renderActiveEffectBank();
  }

  private disposeEffectPadAudio(key: string): void {
    const pool = this.effectPadAudio.get(key);
    if (!pool) return;
    const [bank, effectText] = key.split(':');
    const effectNumber = Number.parseInt(effectText ?? '', 10);
    if (this.isEffectBankId(bank) && Number.isInteger(effectNumber)) {
      this.stopEffectPadAudio(bank, effectNumber);
    }
    if (pool.objectUrl) URL.revokeObjectURL(pool.url);
    this.effectPadAudio.delete(key);
  }

  // Solta o pad: para o som e apaga a luz do botão.
  private releaseEffectPad(bank: EffectBankId, effectNumber: number): void {
    const state = this.effectPadStates.get(bank)?.[effectNumber - 1];
    this.stopEffectPadAudio(bank, effectNumber);
    if (!state || !state.active) return;
    state.active = false;
    if (bank === this.activeEffectBank) this.renderActiveEffectBank();
  }

  // Gate com Continue Press: o som acompanha o dedo e para quando ele sai.
  private releaseHeldEffectPads(): void {
    for (const [bank, states] of this.effectPadStates) {
      states.forEach((state, index) => {
        if (state.active && state.triggerMode === 'gate' && state.gateRelease === 'continue-press') {
          this.releaseEffectPad(bank, index + 1);
        }
      });
    }
  }

  private performanceAssetForButton(button: HTMLButtonElement): PerformanceAssetDefinition | null {
    // Pads 1/2 e FX 1 são empacotados no app. FX 2–8 pertencem ao usuário;
    // nenhum desses bancos abre o antigo download de assets do R2.
    void button;
    return null;
  }

  private openPerformanceDownloadIfNeeded(button: HTMLButtonElement): boolean {
    const asset = this.performanceAssetForButton(button);
    if (!asset || this.installedFixedSoundIds.has(performanceStorageId(asset.id))) return false;
    this.selectedPerformanceAsset = asset;
    this.openModal('performance-download', null, button);
    return true;
  }

  private toggleNotePad(note: string): boolean {
    const activeNote = this.padBankSelections.get(this.activePadBank) ?? null;
    const nextNote = activeNote === note ? null : note;
    for (const padBank of PAD_BANK_IDS) this.padBankSelections.set(padBank, null);
    this.padBankSelections.set(this.activePadBank, nextNote);
    this.renderActivePadBank();
    this.markPlayerStateChanged();
    return nextNote === note;
  }

  private dispatchPerformanceTrigger(trigger: PerformanceTrigger): void {
    this.root.dispatchEvent(new CustomEvent<PerformanceTrigger>('hookkeys:performance-trigger', {
      bubbles: true,
      detail: trigger,
    }));
    if (trigger.kind === 'note' && trigger.padBank) {
      const notes = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
      const noteIndex = notes.indexOf(trigger.value);
      const bankIndex = PAD_BANK_IDS.indexOf(trigger.padBank);
      if (noteIndex >= 0 && bankIndex >= 0) {
        void hookKeysNative.setPadNote(bankIndex, 60 + noteIndex, trigger.active === true, 127)
          .catch(() => undefined);
      }
    }
    const action = trigger.kind === 'note'
      ? trigger.active ? 'ativada' : 'desativada'
      : 'acionado';
    this.setStatus(`${trigger.label} ${action}.`);
  }

  private isBankId(value: string | undefined): value is BankId {
    return value !== undefined && BANK_IDS.some((bank) => bank === value);
  }

  private selectBottomView(view: PlayerBottomView, settingsModal?: HTMLElement): void {
    this.bottomView = view;
    this.renderBottomView();
    for (const button of settingsModal?.querySelectorAll<HTMLButtonElement>('[data-setting-view]') ?? []) {
      const selected = button.dataset.settingView === view;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
    if (view === 'keyboard') void this.midiInput.requestAccess();
    this.markPlayerStateChanged();
  }

  private renderBottomView(): void {
    const panel = this.root.querySelector<HTMLElement>('[data-player-bottom-panel]');
    if (!panel) return;
    // No desktop o Keyboard fica fixo embaixo dos presets. No app os dois
    // dividem o mesmo espaço: o botão Presets/Keyboard troca quem aparece.
    const showingKeyboard = this.bottomView === 'keyboard';
    panel.classList.toggle('is-keyboard', showingKeyboard);
    panel.setAttribute('aria-label', showingKeyboard ? 'Keyboard' : 'Presets');
    const presets = panel.querySelector<HTMLElement>('.player-presets__grid');
    const keyboard = panel.querySelector<HTMLElement>('[data-performance-keyboard]');
    if (presets) presets.hidden = showingKeyboard;
    if (keyboard) {
      const shouldHide = !showingKeyboard;
      if (shouldHide && !keyboard.hidden) this.performanceKeyboard?.releaseTouches();
      keyboard.hidden = shouldHide;
    }
    const viewButton = panel.querySelector<HTMLButtonElement>('[data-action="toggle-bottom-view"]');
    if (viewButton) {
      viewButton.dataset.bottomView = showingKeyboard ? 'keyboard' : 'presets';
      viewButton.textContent = showingKeyboard ? 'Presets' : 'Keyboard';
      viewButton.setAttribute('aria-pressed', String(showingKeyboard));
      viewButton.classList.toggle('is-pads-split', this.padsSplitOpen);
      viewButton.setAttribute('aria-label', showingKeyboard
        ? 'Mostrando o Keyboard. Tocar para mostrar os presets'
        : 'Mostrando os presets. Tocar para mostrar o Keyboard');
    }
    for (const button of panel.querySelectorAll<HTMLButtonElement>('[data-action="copy-preset"]')) {
      button.setAttribute('aria-disabled', String(showingKeyboard));
      button.tabIndex = showingKeyboard ? -1 : 0;
    }
    for (const button of panel.querySelectorAll<HTMLButtonElement>('[data-action="show-bank"]')) {
      button.removeAttribute('aria-disabled');
      button.tabIndex = 0;
    }
    if (!showingKeyboard) this.keyboardExpression?.cancelGestures();
  }

  private selectKeyboardMidiSlot(modal: HTMLElement, slot: 1 | 2 | 3): void {
    this.keyboardMidiSlot = slot;
    this.syncKeyboardExpressionInput();
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-keyboard-midi-slot]')) {
      const selected = Number(button.dataset.keyboardMidiSlot) === slot;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
    this.markPlayerStateChanged();
  }

  private selectKeyboardStyle(modal: HTMLElement, style: PerformanceKeyboardStyle): void {
    this.keyboardStyle = style;
    this.performanceKeyboard?.setStyle(style);
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-keyboard-style]')) {
      const selected = button.dataset.keyboardStyle === style;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
    this.markPlayerStateChanged();
  }

  private isPadBankId(value: string | undefined): value is PadBankId {
    return value !== undefined && PAD_BANK_IDS.some((bank) => bank === value);
  }

  private isEffectBankId(value: string | undefined): value is EffectBankId {
    return value !== undefined && EFFECT_BANK_IDS.some((bank) => bank === value);
  }

  private selectPadBank(bank: PadBankId): void {
    if (bank === this.activePadBank) return;
    this.activePadBank = bank;
    this.renderActivePadBank();
    this.markPlayerStateChanged();
  }

  private selectEffectBank(bank: EffectBankId): void {
    if (bank === this.activeEffectBank) return;
    this.activeEffectBank = bank;
    this.renderActiveEffectBank();
    this.markPlayerStateChanged();
  }

  private toggleEffectPadEditing(): void {
    this.releaseHeldEffectPads();
    this.effectEditMode = !this.effectEditMode;
    this.renderActiveEffectBank();
    this.setStatus(this.effectEditMode ? 'Modo de edição dos efeitos ativado.' : 'Modo de edição dos efeitos desativado.');
  }

  private updateEffectVolumeLabel(slider: HTMLInputElement, db: number): void {
    const label = formatOutputDb(db);
    const ratio = (db - Number(slider.min)) / (Number(slider.max) - Number(slider.min));
    slider.setAttribute('aria-valuetext', label);
    slider.style.setProperty('--effect-fill', `${100 * ratio}%`);
    slider.parentElement?.style.setProperty('--effect-level', String(Math.min(1, Math.max(0, ratio))));
    const output = slider.parentElement?.querySelector('output');
    // Como no Swift: só o número em dB (sem a unidade), na cor do efeito.
    if (output) output.value = db.toFixed(0);
  }

  private startEffectLedDrag(event: PointerEvent, fader: HTMLElement): void {
    const input = fader.querySelector<HTMLInputElement>('[data-effect-inline-volume]');
    if (!input || input.disabled) return;
    const track = fader.getBoundingClientRect();
    const width = Math.max(1, track.width - (fader.querySelector('output')?.getBoundingClientRect().width ?? 0));
    const min = Number(input.min), max = Number(input.max);
    const startValue = Number(input.value);
    const startX = event.clientX;
    let moved = false;
    fader.setPointerCapture(event.pointerId);
    const move = (next: PointerEvent): void => {
      if (next.pointerId !== event.pointerId) return;
      const dx = next.clientX - startX;
      if (!moved && Math.abs(dx) < 3) return;
      moved = true;
      next.preventDefault();
      const value = Math.min(max, Math.max(min, startValue + dx / width * (max - min)));
      const rounded = Math.round(value);
      if (Number(input.value) === rounded) return;
      input.value = String(rounded);
      input.dispatchEvent(new Event('input', { bubbles: true }));
    };
    const end = (next: PointerEvent): void => {
      if (next.pointerId !== event.pointerId) return;
      fader.removeEventListener('pointermove', move);
      fader.removeEventListener('pointerup', end);
      fader.removeEventListener('pointercancel', end);
      if (fader.hasPointerCapture(event.pointerId)) fader.releasePointerCapture(event.pointerId);
      if (moved) input.dispatchEvent(new Event('change', { bubbles: true }));
    };
    fader.addEventListener('pointermove', move);
    fader.addEventListener('pointerup', end);
    fader.addEventListener('pointercancel', end);
  }

  private renderActiveEffectBank(): void {
    for (const editButton of this.root.querySelectorAll('[data-action="toggle-effect-edit"]')) {
      editButton.setAttribute('aria-pressed', String(this.effectEditMode));
    }
    for (const button of this.root.querySelectorAll<HTMLButtonElement>('[data-action="select-effect-bank"]')) {
      const isSelected = button.dataset.effectBank === this.activeEffectBank;
      button.classList.toggle('is-selected', isSelected);
      // O selo pertence ao banco que está sendo editado, não ao seletor inteiro.
      button.classList.toggle('is-editing', this.effectEditMode && isSelected);
      button.setAttribute('aria-pressed', String(isSelected));
      const bank = button.dataset.effectBank;
      const label = button.querySelector<HTMLElement>('span');
      if (label && this.isEffectBankId(bank)) label.textContent = this.effectBankNames.get(bank) ?? `FX ${bank}`;
    }
    const bankName = this.root.querySelector<HTMLOutputElement>('[data-effect-bank-name]');
    if (bankName) bankName.value = this.effectBankNames.get(this.activeEffectBank) ?? (this.activeEffectBank === '1' ? 'Church' : `FX ${this.activeEffectBank}`);
    for (const dot of this.root.querySelectorAll<HTMLElement>('[data-effect-bank-dot]')) {
      dot.classList.toggle('is-selected', dot.dataset.effectBankDot === this.activeEffectBank);
    }
    const effectsSection = this.root.querySelector<HTMLElement>('.performance-grid--effects')
      ?.closest<HTMLElement>('.performance-section');
    effectsSection?.classList.toggle('is-editing', this.effectEditMode);

    const effectStates = this.effectPadStates.get(this.activeEffectBank)
      ?? createEffectPadStates(this.activeEffectBank);
    for (const button of this.root.querySelectorAll<HTMLButtonElement>(
      '.performance-pad--effect[data-performance-kind="effect"][data-performance-value]',
    )) {
      const effectNumber = Number.parseInt(button.dataset.performanceValue ?? '', 10);
      if (!Number.isInteger(effectNumber) || effectNumber < 1 || effectNumber > EFFECT_COUNT) continue;
      const effectIndex = effectNumber - 1;
      const state = effectStates[effectIndex];
      const colors = EFFECT_PAD_COLORS[(state?.colorIndex ?? effectIndex) % EFFECT_PAD_COLORS.length]
        ?? EFFECT_PAD_COLORS[0];
      const name = this.activeEffectBank === '1'
        ? bundledFxOne(effectIndex + 1)?.name ?? state?.name ?? `Efeito ${effectIndex + 1}`
        : state?.name ?? `FX ${effectIndex + 1}`;
      const label = button.querySelector<HTMLElement>('span');
      if (label) label.textContent = name;
      button.style.setProperty('--effect-accent', colors[0]);
      button.style.setProperty('--effect-dark', colors[1]);
      // O volume em LEDs fica na cor do efeito.
      button.parentElement?.style.setProperty('--effect-accent', colors[0]);
      button.setAttribute('aria-label', name);
      button.classList.toggle('is-active', state?.active === true);
      button.setAttribute('aria-pressed', String(state?.active === true));
      const slider = button.parentElement?.querySelector<HTMLInputElement>('[data-effect-inline-volume]');
      if (slider) {
        slider.value = String(state?.volumeDb ?? 0);
        slider.setAttribute('aria-label', `Volume de ${name}`);
        this.updateEffectVolumeLabel(slider, state?.volumeDb ?? 0);
      }
    }
  }

  private openEffectPadEditor(button: HTMLButtonElement): void {
    const effectNumber = Number.parseInt(button.dataset.performanceValue ?? '', 10);
    if (!Number.isInteger(effectNumber) || effectNumber < 1 || effectNumber > EFFECT_COUNT) return;
    this.openModal('effect-pad', effectNumber, button);
  }

  private renderActivePadBank(): void {
    const selectedNote = this.padBankSelections.get(this.activePadBank) ?? null;
    const notesSection = this.root.querySelector<HTMLElement>('.performance-section--notes');
    if (notesSection) notesSection.dataset.activePadBank = this.activePadBank;
    for (const button of this.root.querySelectorAll<HTMLButtonElement>('[data-action="select-pad-bank"]')) {
      const isSelected = button.dataset.padBank === this.activePadBank;
      button.classList.toggle('is-selected', isSelected);
      button.setAttribute('aria-pressed', String(isSelected));
    }

    const noteButtons = Array.from(this.root.querySelectorAll<HTMLButtonElement>('.performance-pad--note'));
    for (const button of noteButtons) {
      const isActive = button.dataset.performanceValue === selectedNote;
      button.classList.toggle('is-active', isActive);
      button.setAttribute('aria-pressed', String(isActive));
    }
    this.renderPadFilters();
  }

  /** Low Cut e High Cut dos pads contínuos ficam juntos no modal flutuante do botão Filter. */
  private setPadFilterModalOpen(open: boolean): void {
    const modal = this.root.querySelector<HTMLElement>('[data-pad-filter-modal]');
    if (!modal) return;
    if (open && modal.dataset.bound !== 'true') {
      modal.dataset.bound = 'true';
      for (const card of modal.querySelectorAll<HTMLElement>('[data-pad-filter-card]')) this.bindPadFilterCard(card);
    }
    modal.hidden = !open;
    this.root.querySelector('[data-pad-filter-button]')?.setAttribute('aria-expanded', String(open));
  }

  /** Cada metade do Filter é o mesmo modal flutuante dos knobs: +/− (segurar repete),
   *  knob grande e fader vertical. Os dois mexem no range do próprio card. */
  private bindPadFilterCard(card: HTMLElement): void {
    const source = card.querySelector<HTMLInputElement>('[data-pad-low-cut], [data-pad-high-cut]');
    if (!source) return;
    const setValue = (value: number): void => {
      const next = Math.min(100, Math.max(0, Math.round(value * 10) / 10));
      if (Number(source.value) === next) return;
      source.value = String(next);
      source.dispatchEvent(new Event('input', { bubbles: true }));
    };
    for (const button of card.querySelectorAll<HTMLButtonElement>('[data-pad-filter-step]')) {
      const direction = button.dataset.padFilterStep === '-1' ? -1 : 1;
      let timer: number | null = null;
      let delay = 280;
      const stop = (): void => {
        if (timer !== null) window.clearTimeout(timer);
        timer = null;
      };
      const repeat = (): void => {
        timer = window.setTimeout(() => {
          setValue(Number(source.value) + direction);
          delay = Math.max(110, delay - 18);
          repeat();
        }, delay);
      };
      button.onpointerdown = (event) => {
        if (event.pointerType === 'mouse' && event.button !== 0) return;
        event.preventDefault();
        button.setPointerCapture(event.pointerId);
        delay = 280;
        setValue(Number(source.value) + direction);
        timer = window.setTimeout(repeat, 140);
      };
      button.onpointerup = stop;
      button.onpointercancel = stop;
      button.onclick = (event) => {
        event.preventDefault();
        if (event.detail === 0) setValue(Number(source.value) + direction);
      };
    }
    for (const area of card.querySelectorAll<HTMLElement>('[data-pad-filter-drag]')) {
      let pointerId: number | null = null;
      let startY = 0;
      let startValue = 0;
      area.onpointerdown = (event) => {
        if (event.pointerType === 'mouse' && event.button !== 0) return;
        event.preventDefault();
        pointerId = event.pointerId;
        startY = event.clientY;
        startValue = Number(source.value);
        area.setPointerCapture(event.pointerId);
      };
      area.onpointermove = (event) => {
        if (pointerId !== event.pointerId) return;
        event.preventDefault();
        const travel = Math.max(1, area.getBoundingClientRect().height - 20);
        setValue(startValue + (startY - event.clientY) / travel * 100);
      };
      const end = (event: PointerEvent): void => {
        if (pointerId !== event.pointerId) return;
        if (area.hasPointerCapture(event.pointerId)) area.releasePointerCapture(event.pointerId);
        pointerId = null;
      };
      area.onpointerup = end;
      area.onpointercancel = end;
    }
  }

  private renderPadFilters(): void {
    const controls = [
      { selector: '[data-pad-low-cut]', output: '[data-pad-low-cut-value]', frequency: this.padLowCutHz },
      { selector: '[data-pad-high-cut]', output: '[data-pad-high-cut-value]', frequency: this.padHighCutHz },
    ] as const;
    for (const control of controls) {
      const ratio = Math.min(1, Math.max(0, Math.log(control.frequency / 20) / Math.log(1000)));
      const input = this.root.querySelector<HTMLInputElement>(control.selector);
      if (!input) continue;
      input.value = String(ratio * 100);
      const formatted = formatCutoffFrequency(control.frequency);
      input.setAttribute('aria-valuetext', formatted);
      const card = input.closest<HTMLElement>('[data-pad-filter-card]');
      card?.style.setProperty('--knob-angle', `${-135 + ratio * 270}deg`);
      card?.style.setProperty('--knob-progress', String(ratio));
      input.parentElement?.style.setProperty('--focus-fader-progress', String(ratio));
      const output = this.root.querySelector<HTMLOutputElement>(control.output);
      if (output) output.value = formatted;
      const kind = control.selector === '[data-pad-low-cut]' ? 'low' : 'high';
      const splitKnob = this.root.querySelector<HTMLElement>(`[data-pad-split-knob="${kind}"]`);
      splitKnob?.style.setProperty('--knob-angle', `${-135 + ratio * 270}deg`);
      splitKnob?.style.setProperty('--knob-progress', String(ratio));
      const splitOutput = this.root.querySelector<HTMLOutputElement>(`[data-pad-split-value="${kind}"]`);
      if (splitOutput) splitOutput.value = formatted;
    }
    const filterActive = this.padLowCutHz > 20.5 || this.padHighCutHz < 19_900;
    const summary = this.root.querySelector<HTMLElement>('[data-pad-filter-summary]');
    if (summary) summary.textContent = `${formatCutoffFrequency(this.padLowCutHz)} · ${formatCutoffFrequency(this.padHighCutHz)}`;
    const filterButton = this.root.querySelector<HTMLElement>('[data-pad-filter-button]');
    filterButton?.classList.toggle('is-active', filterActive);
    filterButton?.setAttribute('aria-pressed', String(filterActive));
  }

  private showPadsEffects(): void {
    this.cancelNoteLearn();
    this.patternPlayback.reset();
    if (this.activeView === 'pads-effects') {
      this.effectEditMode = false;
      this.renderActiveEffectBank();
      this.activeView = 'bank';
      this.restoreActivePresetState();
      this.updateVisibleView();
      this.markPlayerStateChanged();
      return;
    }
    this.saveActivePresetState();
    this.activeView = 'pads-effects';
    this.updateVisibleView();
    this.markPlayerStateChanged();
  }

  private stepBank(direction: -1 | 1): void {
    this.showBank(BANK_IDS[(BANK_IDS.indexOf(this.activeBank) + direction + BANK_IDS.length) % BANK_IDS.length]!);
  }

  private showBank(bank: BankId): void {
    if (this.activeView === 'bank' && bank === this.activeBank) return;
    if (bank !== this.activeBank && this.liveMidiEnabled) this.nativePresetTransitionPending = true;
    this.soundfontSelectionRevision += 1;
    this.cancelNoteLearn();
    this.preparePatternPlaybackForPresetTransition();
    // O modo Edit pertence somente à tela Pads - Effects. Ao sair dela não
    // pode continuar armado para a próxima vez que o usuário voltar.
    this.effectEditMode = false;
    this.renderActiveEffectBank();
    if (this.activeView === 'bank') this.saveActivePresetState();
    this.activeBank = bank;
    this.activeView = 'bank';
    this.restoreActivePresetState();
    this.updateVisibleView();
    this.markPlayerStateChanged();
  }

  private copyFaderMappings(bank: BankId, preset: number): PresetFaderMapping[] {
    const result: PresetFaderMapping[] = [];
    for (let module = 1; module <= MODULE_COUNT; module++) {
      const key = `module-bank:${bank}:${preset}:${module}`;
      const cc = this.ccMappings.get(key);
      if (cc !== undefined) {
        const options = this.ccMappingOptions.get(key);
        result.push({ module, cc, options: options && { ...options }, source: this.ccMappingSources?.get(key) });
      }
    }
    const prefix = `remap:${bank}:${preset}:`;
    for (const [key, cc] of this.ccMappings) {
      if (!key.startsWith(prefix)) continue;
      const options = this.ccMappingOptions.get(key);
      result.push({ module: 0, key: key.slice(prefix.length), cc, options: options && { ...options },
        source: this.ccMappingSources?.get(key) });
    }
    return result;
  }

  private pasteFaderMappings(bank: BankId, preset: number, mappings: PresetFaderMapping[]): void {
    for (let module = 1; module <= MODULE_COUNT; module++) {
      const key = `module-bank:${bank}:${preset}:${module}`;
      this.ccMappings.delete(key);
      this.ccMappingOptions.delete(key);
      this.ccMappingSources.delete(key);
    }
    const prefix = `remap:${bank}:${preset}:`;
    for (const key of [...this.ccMappings.keys()].filter((key) => key.startsWith(prefix))) {
      this.ccMappings.delete(key);
      this.ccMappingOptions.delete(key);
      this.ccMappingSources.delete(key);
    }
    for (const mapping of mappings) {
      const key = mapping.key ? prefix + mapping.key : `module-bank:${bank}:${preset}:${mapping.module}`;
      this.ccMappings.set(key, mapping.cc);
      if (mapping.options) this.ccMappingOptions.set(key, { ...mapping.options });
      if (mapping.source) this.ccMappingSources.set(key, mapping.source);
    }
  }

  private copyPresetBank(source: BankId): void {
    const bank = this.bankStates.get(source);
    if (!bank) return;
    if (source === this.activeBank) this.saveActivePresetState();
    this.bankClipboard = {
      source,
      bank: JSON.parse(JSON.stringify(bank)) as BankState,
      mappings: Array.from({ length: PRESET_COUNT }, (_, slot) => this.copyFaderMappings(source, slot + 1)),
    };
    this.setStatus(`Banco ${source} copiado.`);
  }

  private pastePresetBank(destination: BankId): void {
    const copy = this.bankClipboard;
    const bank = this.bankStates.get(destination);
    if (!copy || !bank || destination === copy.source) return;
    const source = JSON.parse(JSON.stringify(copy.bank)) as BankState;
    bank.presets.splice(0, PRESET_COUNT, ...source.presets.slice(0, PRESET_COUNT));
    bank.name = source.name;
    bank.faderMode = source.faderMode;
    bank.masterVolumes = source.masterVolumes;
    copy.mappings.forEach((mappings, slot) => this.pasteFaderMappings(destination, slot + 1, mappings));
    if (destination === this.activeBank) {
      if (this.liveMidiEnabled) this.nativePresetTransitionPending = true;
      this.soundfontSelectionRevision += 1;
      this.cancelNoteLearn();
      this.preparePatternPlaybackForPresetTransition();
      this.linkOrganSettingsToGlobal();
      this.restoreActivePresetState();
    }
    this.updateVisibleView();
    this.markPlayerStateChanged();
    this.setStatus(`Banco ${copy.source} colado no banco ${destination}.`);
  }

  private openBankNameEditor(bank: BankId, trigger: HTMLElement): void {
    this.pendingBankEdit = bank;
    this.openModal('bank-name', null, trigger);
  }

  /** Long press (right click on a computer) on Settings: save the module in Favorites. */
  private openModuleFavoriteSave(moduleNumber: number, trigger: HTMLElement): void {
    if (!isTimbreModuleNumber(moduleNumber)) {
      this.setStatus(desktopPlayer ? 'Favorites guarda os timbres dos módulos de timbre.' : 'Favorites guarda os timbres dos módulos 1 a 6.');
      return;
    }
    if (this.moduleConfigCopySource !== null) this.cancelModuleConfigCopy();
    this.openModal('module-favorite-save', moduleNumber, trigger);
  }

  private saveModuleFavorite(moduleNumber: number, customName?: string): boolean {
    const module = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!module || !isTimbreModuleNumber(moduleNumber)) return false;
    if (!module.timbreId && !hasVocoder(module.settings)) {
      this.setStatus('Escolha um timbre neste módulo antes de salvar um favorito.');
      return false;
    }
    if (this.moduleFavorites.length >= MODULE_FAVORITE_LIMIT) {
      this.setStatus(`Favorites aceita até ${MODULE_FAVORITE_LIMIT} favoritos. Apague algum para salvar outro.`);
      return false;
    }
    const saved = JSON.parse(JSON.stringify(module)) as ModulePresetState;
    saved.midiInputId = null;
    // O nome digitado no diálogo; vazio volta para o nome original do timbre.
    const favoriteName = (customName?.trim() || moduleSoundTitle(module, module.timbreName).trim()).slice(0, 40) || 'Favorito';
    this.moduleFavorites.push({ id: createFavoriteId(), name: favoriteName, module: saved });
    this.markPlayerStateChanged();
    this.setStatus(`${favoriteLabel(this.moduleFavorites.length - 1, favoriteName)} salvo em Favorites.`);
    return true;
  }

  /** The favorite's timbre and settings replace the module's. The module keeps
   * its ON/OFF state, its volume and its MIDI input. */
  private applyModuleFavorite(moduleNumber: number, favoriteId: string): void {
    const favorite = this.moduleFavorites.find(({ id }) => id === favoriteId);
    const preset = this.getActivePresetState();
    const target = preset?.modules[moduleNumber - 1];
    if (!favorite || !preset || !target || !isTimbreModuleNumber(moduleNumber)) return;
    const applied = JSON.parse(JSON.stringify(favorite.module)) as ModulePresetState;
    applied.enabled = target.enabled;
    applied.volumeDb = target.volumeDb;
    applied.midiInputId = target.midiInputId;
    preset.modules[moduleNumber - 1] = applied;
    this.nativeLoadedTimbres[moduleNumber - 1] = null;
    this.soundfontSelectionRevision += 1;
    this.closeModal();
    this.restoreActivePresetState();
    this.markPlayerStateChanged();
    const label = favoriteLabel(this.moduleFavorites.indexOf(favorite), favorite.name);
    this.setStatus(`Favorito ${label} aplicado no módulo ${moduleDisplayName(moduleNumber)}.`);
  }

  private showModuleFavoriteRemoveConfirmation(modal: HTMLElement, button: HTMLButtonElement): void {
    const id = button.dataset.moduleFavoriteId;
    const name = button.dataset.moduleFavoriteName;
    if (!id || !name) return;
    modal.querySelector('[data-user-sf2-remove-confirmation]')?.remove();
    const confirmation = document.createElement('section');
    confirmation.className = 'user-sf2-remove-confirmation';
    confirmation.dataset.userSf2RemoveConfirmation = '';
    confirmation.dataset.moduleFavoriteId = id;
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.innerHTML = `
      <div>
        <small>Favorites</small>
        <strong>Apagar ${escapeMarkup(name)}?</strong>
        <p>O favorito sai de Favorites. Os presets e o timbre continuam como estão.</p>
        <span>
          <button type="button" data-user-sf2-remove-choice="cancel">Cancelar</button>
          <button type="button" data-user-sf2-remove-choice="confirm">Apagar</button>
        </span>
      </div>
    `;
    modal.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-user-sf2-remove-choice="cancel"]')?.focus();
  }

  private removeModuleFavorite(modal: HTMLElement, id: string): void {
    this.moduleFavorites = this.moduleFavorites.filter((favorite) => favorite.id !== id);
    this.markPlayerStateChanged();
    modal.querySelector('[data-user-sf2-remove-confirmation]')?.remove();
    const content = modal.querySelector<HTMLElement>('.sound-browser__content');
    if (content && content.querySelector('[data-favorites-panel]')) {
      content.innerHTML = createSoundCategoryContentMarkup(FAVORITES_CATEGORY, this.soundCatalog.categories, false, new Set(), null, new Set(),
        this.favoriteSummaries(), new Set(), this.soundLibraryView());
    }
  }

  private soundLibraryView(): SoundLibraryView {
    return {
      section: this.librarySection,
      favoritesKind: this.favoritesKind,
      presetFavorites: this.presetFavoriteSummaries(),
      layout: this.libraryLayout,
      drummer: this.drummer ? { locked: !this.libraryUnlock.unlocked } : null,
    };
  }

  private presetFavoriteSummaries(): PresetFavoriteSummary[] {
    return this.presetFavorites.map(({ id, name, colorIndex }, index) => ({
      id,
      name: favoriteLabel(index, name),
      color: (PRESET_COLORS[colorIndex] ?? PRESET_COLORS[0])[0],
    }));
  }

  /** Menu do preset › Salvar nos Favoritos: o preset inteiro vai para Favorites › Presets. */
  private savePresetFavorite(modal: HTMLElement, presetNumber: number): void {
    if (this.presetFavorites.length >= MODULE_FAVORITE_LIMIT) {
      setPresetTransferMessage(modal, `Favorites aceita até ${MODULE_FAVORITE_LIMIT} presets. Apague algum para salvar outro.`);
      return;
    }
    this.saveActivePresetState();
    const state = this.createSavedPlayerState() as { banks?: Record<string, { presets?: unknown[] } | null> };
    const slot = state.banks?.[this.activeBank]?.presets?.[presetNumber - 1];
    if (!isRecord(slot) || !Array.isArray(slot.modules) || !slot.modules.length) {
      setPresetTransferMessage(modal, 'Este preset está vazio: salve algo nele antes de colocar em Favorites.');
      return;
    }
    const typed = modal.querySelector<HTMLInputElement>('[data-preset-name-input], input[name="preset-name"]')?.value;
    const name = (typed?.trim() || (typeof slot.name === 'string' ? slot.name.trim() : '')).slice(0, 40) || 'Preset';
    const colorIndex = presetColorIndex(slot.colorIndex, presetNumber);
    const modules = (JSON.parse(JSON.stringify(slot.modules)) as unknown[])
      .filter(isRecord).map((module) => ({ ...module, midiInputId: null }));
    this.presetFavorites.push({ id: createFavoriteId(), name, colorIndex, modules });
    this.markPlayerStateChanged();
    setPresetTransferMessage(modal, `${favoriteLabel(this.presetFavorites.length - 1, name)} salvo em Favorites › Presets.`);
  }

  /** O preset favorito entra no lugar do preset que está tocando (nome, cor e todos os módulos). */
  private applyPresetFavorite(favoriteId: string): void {
    const favorite = this.presetFavorites.find(({ id }) => id === favoriteId);
    const presetNumber = this.bankStates.get(this.activeBank)?.selectedPreset ?? null;
    if (!favorite) return;
    if (presetNumber === null) {
      this.setStatus('Escolha um preset antes de aplicar um preset favorito.');
      return;
    }
    this.saveActivePresetState();
    const state = this.createSavedPlayerState() as { banks?: Record<string, { presets?: unknown[] } | null> };
    const target = state.banks?.[this.activeBank];
    if (!target?.presets) return;
    target.presets[presetNumber - 1] = {
      name: favorite.name.slice(0, 20) || 'Preset',
      colorIndex: favorite.colorIndex,
      modules: JSON.parse(JSON.stringify(favorite.modules)) as unknown[],
    };
    if (this.liveMidiEnabled) this.nativePresetTransitionPending = true;
    this.soundfontSelectionRevision += 1;
    this.cancelNoteLearn();
    this.preparePatternPlaybackForPresetTransition();
    this.closeModal();
    this.applySavedPlayerState(state);
    this.restoreActivePresetState();
    this.updateVisibleView();
    this.markPlayerStateChanged();
    this.flushPlayerStateSave(true);
    this.setStatus(`Preset favorito ${favoriteLabel(this.presetFavorites.indexOf(favorite), favorite.name)} aplicado no ${presetSlotLabel(this.activeBank, presetNumber)}.`);
  }

  private removePresetFavorite(modal: HTMLElement, id: string): void {
    this.presetFavorites = this.presetFavorites.filter((favorite) => favorite.id !== id);
    this.markPlayerStateChanged();
    modal.querySelector('[data-user-sf2-remove-confirmation]')?.remove();
    const content = modal.querySelector<HTMLElement>('.sound-browser__content');
    if (content && content.querySelector('[data-favorites-panel]')) {
      content.innerHTML = createSoundCategoryContentMarkup(FAVORITES_CATEGORY, this.soundCatalog.categories, false, new Set(), null, new Set(),
        this.favoriteSummaries(), new Set(), this.soundLibraryView());
    }
  }

  private showPresetFavoriteRemoveConfirmation(modal: HTMLElement, button: HTMLButtonElement): void {
    const id = button.dataset.presetFavoriteId;
    const name = button.dataset.presetFavoriteName;
    if (!id || !name) return;
    modal.querySelector('[data-user-sf2-remove-confirmation]')?.remove();
    const confirmation = document.createElement('section');
    confirmation.className = 'user-sf2-remove-confirmation';
    confirmation.dataset.userSf2RemoveConfirmation = '';
    confirmation.dataset.presetFavoriteId = id;
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.innerHTML = `
      <div>
        <small>Favorites › Presets</small>
        <strong>Apagar ${escapeMarkup(name)}?</strong>
        <p>O preset sai de Favorites. Os presets dos bancos continuam como estão.</p>
        <span>
          <button type="button" data-user-sf2-remove-choice="cancel">Cancelar</button>
          <button type="button" data-user-sf2-remove-choice="confirm">Apagar</button>
        </span>
      </div>
    `;
    modal.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-user-sf2-remove-choice="cancel"]')?.focus();
  }

  private favoriteSummaries(): FavoriteSummary[] {
    // Numerados pela ordem em que foram salvos: 001 - Timbre, 002 - Timbre...
    return this.moduleFavorites.map(({ id, name, module }, index) => ({
      id,
      name: favoriteLabel(index, name),
      sound: savedCatalogSound(this.soundCatalog, module.timbreId),
      vocoder: hasVocoder(module.settings),
    }));
  }

  private beginModuleConfigCopy(moduleNumber: number): void {
    if (!isTimbreModuleNumber(moduleNumber)) {
      this.setStatus(desktopPlayer ? 'Você pode copiar os ajustes entre os módulos de timbre.' : 'Você pode copiar os ajustes entre os módulos 1 a 6.');
      return;
    }
    this.moduleConfigCopySource = moduleNumber;
    this.renderModuleConfigCopyState();
    this.setStatus(`Ajustes do módulo ${moduleDisplayName(moduleNumber)} copiados. Toque em Settings no módulo de destino.`);
  }

  private cancelModuleConfigCopy(message?: string): void {
    this.moduleConfigCopySource = null;
    this.renderModuleConfigCopyState();
    if (message) this.setStatus(message);
  }

  private renderModuleConfigCopyState(): void {
    for (const button of this.root.querySelectorAll<HTMLButtonElement>('[data-action="open-module-settings"]')) {
      const source = Number(button.dataset.module) === this.moduleConfigCopySource;
      button.classList.toggle('is-config-copy-source', source);
      button.setAttribute('aria-pressed', String(source));
    }
  }

  private copyModuleConfiguration(sourceNumber: number, targetNumber: number): void {
    const preset = this.getActivePresetState();
    const source = preset?.modules[sourceNumber - 1];
    const target = preset?.modules[targetNumber - 1];
    if (!preset || !source || !target || !isTimbreModuleNumber(sourceNumber) || !isTimbreModuleNumber(targetNumber)) return;
    const preservedMidiInputId = target.midiInputId;
    const copied = JSON.parse(JSON.stringify(source)) as ModulePresetState;
    copied.midiInputId = preservedMidiInputId;
    preset.modules[targetNumber - 1] = copied;
    // Os mapas CC ficam fora do estado do módulo e, portanto, continuam
    // exatamente como estavam no destino.
    this.nativeLoadedTimbres[targetNumber - 1] = null;
    this.soundfontSelectionRevision += 1;
    this.cancelModuleConfigCopy();
    this.restoreActivePresetState();
    this.markPlayerStateChanged();
    this.setStatus(`Ajustes e timbre do módulo ${moduleDisplayName(sourceNumber)} copiados para o módulo ${moduleDisplayName(targetNumber)}. MIDI preservado.`);
  }

  private updateVisibleView(): void {
    const bankView = requiredElement<HTMLElement>(this.root, '[data-player-view="bank"]');
    const padsView = requiredElement<HTMLElement>(this.root, '[data-player-view="pads-effects"]');
    const showingBank = this.activeView === 'bank';
    bankView.hidden = !showingBank;
    padsView.hidden = showingBank && !this.padsSplitOpen;
    const screen = requiredElement<HTMLElement>(this.root, '.player-screen');
    screen.classList.toggle('is-bank-view', showingBank);
    screen.classList.toggle('is-pads-view', !showingBank);
    const padsButton = requiredElement<HTMLButtonElement>(
      this.root,
      '[data-action="show-pads-effects"]',
    );
    // Como no Mac: na tela de Pads o botão vira "Módulos" (volta para os módulos).
    requiredElement<HTMLElement>(padsButton, '.player-navigation__pads-label').textContent =
      showingBank ? PADS_EFFECTS_LABEL : 'Módulos';
    padsButton.classList.toggle('is-selected', !showingBank);
    padsButton.setAttribute('aria-pressed', String(!showingBank));

    for (const button of this.root.querySelectorAll<HTMLButtonElement>('[data-action="show-bank"]')) {
      const isSelected = button.dataset.bank === this.activeBank;
      const bankId = button.dataset.bank;
      const bankState = this.isBankId(bankId) ? this.bankStates.get(bankId) : null;
      button.textContent = bankState?.name || bankId || '';
      button.dataset.bankModeLabel = faderModeLabel(bankState?.faderMode ?? 'default');
      button.setAttribute('aria-label', `Banco ${bankId}${bankState?.name ? `: ${bankState.name}` : ''}`);
      button.classList.toggle('is-selected', isSelected);
      button.setAttribute('aria-pressed', String(isSelected));
    }
    this.renderPresetCopyButton();
    this.renderModuleConfigCopyState();
  }

  private getActivePresetState(): PresetState | null {
    const bank = this.bankStates.get(this.activeBank);
    if (!bank || bank.selectedPreset === null) return null;
    return bank.presets[bank.selectedPreset - 1] ?? null;
  }

  private ensureActivePresetState(): PresetState | null {
    const active = this.getActivePresetState();
    if (active) return active;
    const bank = this.bankStates.get(this.activeBank);
    if (!bank) return null;
    for (const state of this.bankStates.values()) state.selectedPreset = null;
    bank.selectedPreset = 1;
    this.restoreActivePresetState();
    return bank.presets[0] ?? null;
  }

  private saveActivePresetState(): void {
    const preset = this.getActivePresetState();
    const bank = this.bankStates.get(this.activeBank);
    if (!preset || !bank) return;
    for (const [moduleNumber, fader] of this.faders) {
      const moduleState = preset.modules[moduleNumber - 1];
      if (!moduleState) continue;
      if (faderModeUsesPersistentVolumes(bank.faderMode)) {
        bank.masterVolumes[moduleNumber - 1] = fader.getValueDb();
      } else {
        moduleState.volumeDb = fader.getValueDb();
      }
    }
  }

  private restoreActivePresetState(): void {
    this.patternPlayback.reset();
    const bank = this.bankStates.get(this.activeBank);
    const preset = this.getActivePresetState();
    if (!bank) return;

    if (preset) {
      for (const [moduleNumber, fader] of this.faders) {
        const moduleState = preset.modules[moduleNumber - 1];
        fader.setValueDb(faderModeUsesPersistentVolumes(bank.faderMode)
          ? bank.masterVolumes[moduleNumber - 1] ?? 0
          : moduleState?.volumeDb ?? 0);

        const moduleElement = this.root.querySelector<HTMLElement>(
          `.player-module[data-module="${moduleNumber}"]`,
        );
        if (!moduleElement || !moduleState) continue;

        if (moduleState.timbreId?.startsWith('fixed:') && !this.soundCatalog.getCategory(moduleState.category)) {
          const sound = savedCatalogSound(this.soundCatalog, moduleState.timbreId);
          if (sound) moduleState.category = sound.category;
        }
        if (!moduleState.category && !moduleState.timbreId) {
          moduleState.category = this.moduleDefaultSoundCategory(moduleNumber);
        }

        const soundLabel = requiredElement<HTMLElement>(moduleElement, '.player-module__sound-label');
        const soundButton = requiredElement<HTMLButtonElement>(moduleElement, '.player-module__sound-button');
        const powerButton = requiredElement<HTMLButtonElement>(moduleElement, '.player-module__power-button');
        if (moduleNumber === 8 || moduleNumber === 7) {
          moduleElement.style.setProperty('--module-accent', MODULE_NO_SOUND_ACCENT);
          fader.setMeterTint(MODULE_NO_SOUND_ACCENT);
        }
        if (moduleNumber === 8) {
          soundLabel.textContent = SYNTH_NAME;
          soundButton.setAttribute('aria-label', 'Abrir editor do ' + SYNTH_NAME);
        } else if (moduleNumber === 7) {
          soundLabel.textContent = 'Bronze B3';
          soundButton.setAttribute('aria-label', 'Abrir o Bronze B3');
        } else if (this.vocoderOnModule(moduleNumber, moduleState)) {
          soundLabel.textContent = VOCODER_NAME;
          soundLabel.classList.remove('is-empty');
          soundButton.classList.add('has-sound-color');
          soundButton.style.setProperty('--module-sound-color', VOCODER_COLOR);
          moduleElement.style.setProperty('--module-accent', VOCODER_COLOR);
          fader.setMeterTint(VOCODER_COLOR);
          soundButton.setAttribute('aria-label', `Escolher timbre do módulo ${moduleDisplayName(moduleNumber)}. Atual: ${VOCODER_NAME}`);
        } else if (this.drummer && this.drummerOnModule(moduleNumber, moduleState.timbreId)) {
          soundLabel.textContent = 'Bronze Drummer';
          soundLabel.classList.remove('is-empty');
          soundButton.classList.add('has-sound-color');
          soundButton.style.setProperty('--module-sound-color', '#cd7f32');
          moduleElement.style.setProperty('--module-accent', '#cd7f32');
          fader.setMeterTint('#cd7f32');
          soundButton.setAttribute('aria-label', `Escolher timbre do módulo ${moduleDisplayName(moduleNumber)}. Atual: Bronze Drummer`);
        } else {
          const displayedTimbreName = moduleState.timbreId
            ? moduleState.timbreName
            : moduleEmptySoundName(moduleNumber);
          // Sem timbre, o botão mostra só um + (o nome continua no aria-label).
          soundLabel.textContent = moduleState.timbreId ? displayedTimbreName : '+';
          soundLabel.classList.toggle('is-empty', !moduleState.timbreId);
          // Com timbre, o botão fica na mesma cor do timbre dentro da biblioteca.
          const timbreColor = moduleState.timbreId
            ? savedCatalogSound(this.soundCatalog, moduleState.timbreId)?.color
              ?? moduleState.timbreColor
              ?? (moduleState.timbreId.startsWith('user:') ? USER_SOUNDFONT_COLOR : null)
            : null;
          soundButton.classList.toggle('has-sound-color', Boolean(timbreColor));
          if (timbreColor) soundButton.style.setProperty('--module-sound-color', timbreColor);
          else soundButton.style.removeProperty('--module-sound-color');
          // Cor do módulo no visual estúdio (botão do timbre e chama do medidor); vazio: verde.
          moduleElement.style.setProperty('--module-accent', timbreColor ?? MODULE_NO_SOUND_ACCENT);
          fader.setMeterTint(timbreColor ?? MODULE_NO_SOUND_ACCENT);
          soundButton.setAttribute(
            'aria-label',
            `Escolher timbre do módulo ${moduleDisplayName(moduleNumber)}. Atual: ${displayedTimbreName}`,
          );
        }
        this.renderModulePowerButton(powerButton, moduleNumber, moduleState.enabled);
        this.renderModuleActionState(moduleElement, moduleNumber, moduleState);
      }
    }

    for (const button of this.root.querySelectorAll<HTMLButtonElement>('.player-preset-button')) {
      const presetNumber = Number.parseInt(button.dataset.preset ?? '', 10);
      const isSelected = presetNumber === bank.selectedPreset;
      const presetState = bank.presets[presetNumber - 1];
      const presetName = presetState?.name ?? 'Preset';
      const colorIndex = presetColorIndex(presetState?.colorIndex, presetNumber);
      const colors = PRESET_COLORS[colorIndex] ?? PRESET_COLORS[0];
      if (presetState) presetState.colorIndex = colorIndex;
      button.classList.toggle('is-selected', isSelected);
      button.setAttribute('aria-pressed', String(isSelected));
      button.setAttribute('aria-label', `Preset ${presetNumber}: ${presetName}`);
      const label = button.querySelector<HTMLElement>('.player-preset-button__label');
      if (label) label.textContent = presetName;
      button.style.setProperty('--preset-accent', colors[0]);
      button.style.setProperty('--preset-dark', colors[1]);
    }

    const workspace = requiredElement<HTMLElement>(this.root, '.player-workspace');
    workspace.setAttribute('aria-label', `Módulos de timbre do Banco ${this.activeBank}`);
    this.renderPresetCopyButton();
  }

  private activePresetKey(): string | null {
    const selected = this.bankStates.get(this.activeBank)?.selectedPreset ?? null;
    return selected === null ? null : `${this.activeBank}:${selected}`;
  }

  private pressPresetCopyButton(): void {
    const clipboard = this.presetClipboard;
    const bank = this.bankStates.get(this.activeBank);
    const presetNumber = bank?.selectedPreset ?? null;
    if (!clipboard) {
      const preset = this.getActivePresetState();
      if (!preset || presetNumber === null) {
        this.setStatus('Escolha um preset para copiar.');
        return;
      }
      this.saveActivePresetState();
      this.presetClipboard = {
        preset: JSON.parse(JSON.stringify(preset)) as PresetState,
        mappings: this.copyFaderMappings(this.activeBank, presetNumber),
        bank: this.activeBank,
        presetNumber,
      };
      this.renderPresetCopyButton();
      this.setStatus(`${presetSlotLabel(this.activeBank, presetNumber)} copiado. Escolha o preset que vai receber a cópia.`);
      return;
    }
    const target = this.activePresetKey();
    if (presetNumber === null && this.activeBank !== clipboard.bank) {
      this.setStatus('Escolha o preset de destino neste banco para colar.');
      return;
    }
    const pasteReady = target !== null && target !== `${clipboard.bank}:${clipboard.presetNumber}`;
    if (!bank || !pasteReady || presetNumber === null) {
      this.presetClipboard = null;
      this.renderPresetCopyButton();
      this.setStatus('Cópia de preset cancelada.');
      return;
    }
    if (this.liveMidiEnabled) this.nativePresetTransitionPending = true;
    this.soundfontSelectionRevision += 1;
    this.cancelNoteLearn();
    this.preparePatternPlaybackForPresetTransition();
    bank.presets[presetNumber - 1] = JSON.parse(JSON.stringify(clipboard.preset)) as PresetState;
    this.pasteFaderMappings(this.activeBank, presetNumber, clipboard.mappings);
    this.linkOrganSettingsToGlobal();
    this.presetClipboard = null;
    this.restoreActivePresetState();
    this.markPlayerStateChanged();
    this.setStatus(`${presetSlotLabel(clipboard.bank, clipboard.presetNumber)} colado em ${presetSlotLabel(this.activeBank, presetNumber)}.`);
  }

  private renderPresetCopyButton(): void {
    const button = this.root.querySelector<HTMLButtonElement>('[data-action="copy-preset"]');
    const clipboard = this.presetClipboard;
    const target = this.activePresetKey();
    if (!button) return;
    const state = !clipboard
      ? 'idle'
      : target !== null && target !== `${clipboard.bank}:${clipboard.presetNumber}` ? 'paste' : 'copied';
    button.dataset.copyState = state;
    button.textContent = state === 'paste' ? 'Paste' : 'Copy';
    button.setAttribute('aria-label', state === 'idle'
      ? 'Copiar o preset selecionado'
      : state === 'paste'
        ? `Colar ${clipboard ? presetSlotLabel(clipboard.bank, clipboard.presetNumber) : 'o preset copiado'} neste preset`
        : 'Cancelar a cópia do preset');
  }

  private selectPreset(selectedButton: HTMLButtonElement): void {
    if (this.suppressNextPresetClick) {
      this.suppressNextPresetClick = false;
      return;
    }
    if (selectedButton.getAttribute('aria-pressed') === 'true') return;

    const presetNumber = Number.parseInt(selectedButton.dataset.preset ?? '', 10);
    const bank = this.bankStates.get(this.activeBank);
    if (!bank || !Number.isInteger(presetNumber)) return;
    if (this.liveMidiEnabled) this.nativePresetTransitionPending = true;
    this.soundfontSelectionRevision += 1;
    this.cancelNoteLearn();
    this.preparePatternPlaybackForPresetTransition();
    this.saveActivePresetState();
    for (const state of this.bankStates.values()) state.selectedPreset = null;
    bank.selectedPreset = presetNumber;
    this.restoreActivePresetState();
    this.markPlayerStateChanged();
  }

  private toggleModule(moduleNumber: number, button: HTMLButtonElement): void {
    if (moduleNumber === 7 && this.liteMode) return;
    const moduleState = this.ensureActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    moduleState.enabled = !moduleState.enabled;
    this.renderModulePowerButton(button, moduleNumber, moduleState.enabled);
    // Todo módulo pode ter seu próprio Arpeggiator/Pulse ligado ou desligado.
    this.patternPlayback.settingsChanged();
    this.markPlayerStateChanged();
  }

  private toggleSynthMode(modal: HTMLElement, button: HTMLButtonElement): void {
    const moduleState = this.ensureActivePresetState()?.modules[7];
    if (!moduleState) return;
    const settings = readSynthSettings(moduleState.settings.synth);
    writeSynthParameter(settings, 'cat33', settings.voiceMode === 'mono' ? 0 : 1);
    // Mono e Portamento andam sempre juntos, nos dois sentidos.
    const mono = settings.voiceMode === 'mono';
    settings.glideMode = mono ? 'portamento' : 'auto';
    moduleState.settings.synth = settings;
    this.renderSynthModeButton(button, moduleState);
    // O card de Glide (Auto/Porta) do Synth pode estar na mesma tela.
    this.renderGlideCard(modal, 8);
    this.markPlayerStateChanged();
  }

  private toggleModuleVoiceMode(modal: HTMLElement, button: HTMLButtonElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || moduleNumber < 1 || moduleNumber === 8) return;
    const mono = moduleState.settings.voiceMode !== 'mono';
    moduleState.settings.voiceMode = mono ? 'mono' : 'poly';
    // Mono e Portamento andam sempre juntos, nos dois sentidos.
    // O Organ nao possui Glide: Mono troca apenas a prioridade das vozes.
    moduleState.settings.glideMode = moduleNumber === 7 ? 'auto' : mono ? 'portamento' : 'auto';
    this.renderModuleVoiceModeButtonDisplay(button, mono);
    // O card de Glide (Auto/Porta) pode estar na tela ao mesmo tempo: se
    // estiver, precisa refletir a troca na hora.
    if (moduleNumber !== 7) this.renderGlideCard(modal, moduleNumber);
    this.markPlayerStateChanged();
  }

  private renderModuleVoiceModeButtonDisplay(button: HTMLButtonElement, mono: boolean): void {
    button.classList.toggle('is-mono', mono);
    button.classList.toggle('is-poly', !mono);
    button.setAttribute('aria-pressed', String(mono));
    const label = button.querySelector<HTMLElement>('strong');
    if (label) label.textContent = mono ? 'Mono' : 'Poly';
  }

  // Mono/Poly e Auto/Porta ficam trancados juntos: o botão do Modo já mudou
  // de valor no updateGlideSettings acima, só falta refletir na tela.
  private syncVoiceModeFromGlideMode(modal: HTMLElement, moduleNumber: number): void {
    if (moduleNumber === 8) {
      const moduleState = this.getActivePresetState()?.modules[7];
      const button = modal.querySelector<HTMLButtonElement>('[data-synth-voice-mode]');
      if (moduleState && button) this.renderSynthModeButton(button, moduleState);
      return;
    }
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const button = modal.querySelector<HTMLButtonElement>('button[data-module-setting-action="toggle-voice-mode"]');
    if (moduleState && button) this.renderModuleVoiceModeButtonDisplay(button, moduleState.settings.voiceMode === 'mono');
  }

  private createPatternPlaybackSnapshot(moduleNumber: number): PatternPlaybackSnapshot {
    // Cada módulo, exceto o Bronze B3, tem seu próprio Arpeggiator.
    const arpeggiator = this.getActivePresetState()?.modules[moduleNumber - 1];
    return {
      bpm: this.metronome.getBpm(),
      timeSignatureNumerator: this.metronome.getTimeSignatureNumerator(),
      timeSignatureDenominator: this.metronome.getTimeSignatureDenominator(),
      arpeggiator: {
        moduleEnabled: moduleNumber !== 7 && arpeggiator?.enabled === true,
        // O Synth é interno e não possui timbreId da biblioteca.
        hasSound: moduleNumber === 7 || moduleNumber === 8 || Boolean(arpeggiator?.timbreId) || hasVocoder(arpeggiator?.settings),
        midiInputId: arpeggiator?.midiInputId ?? null,
        lowNote: arpeggiator?.lowNote ?? 0,
        highNote: arpeggiator?.highNote ?? 127,
        sustainEnabled: arpeggiator?.sustainInputEnabled ?? true,
        settings: arpeggiator?.settings.arpeggiator,
      },
    };
  }

  private renderPatternPulse(moduleNumber: number, step: number | null): void {
    const modal = this.modal;
    if (!modal || this.currentModalKind !== 'module-arpeggiator' || this.currentModalModuleNumber !== moduleNumber) return;
    const lights = modal.querySelectorAll<HTMLElement>('.arpeggiator-live-strip i');
    for (const light of lights) light.classList.remove('is-playing');
    if (step === null) return;
    lights[step % Math.max(1, lights.length)]?.classList.add('is-playing');
  }

  private renderSynthModeButton(button: HTMLButtonElement, moduleState: ModulePresetState): void {
    const mode = readSynthSettings(moduleState.settings.synth).voiceMode;
    const mono = mode === 'mono';
    button.classList.toggle('is-mono', mono);
    button.classList.toggle('is-poly', !mono);
    button.setAttribute('aria-pressed', String(!mono));
    button.setAttribute('aria-label', `Synth em ${mono ? 'Mono' : 'Poly'}. Alternar para ${mono ? 'Poly' : 'Mono'}`);
    button.textContent = mono ? 'Mono' : 'Poly';
  }

  private setSharedEnvelopeValue(module: ModulePresetState, number: number, key: ModuleEnvelopeParameter | 'sustainDb', value: number): void {
    // Bronze B3: envelope fixo.
    module.settings[key] = number === 7 ? ORGAN_ENVELOPE[key] : value;
    if (number !== 8) return;
    const sound = readSynthSettings(module.settings.synth);
    setSynthEnvelopeValue(sound, key, value);
    module.settings.synth = sound;
  }

  private updateSynthParameter(input: HTMLInputElement): void {
    const key = input.dataset.synthParameter ?? input.dataset.synthOption;
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!key || !moduleState) return;
    const settings = readSynthSettings(moduleState.settings.synth);
    const value = input.type === 'range' ? updateSynthRangeOutput(input) : Number(input.value);
    writeSynthParameter(settings, key, value);
    Object.assign(moduleState.settings, synthEnvelope(settings), { synth: settings });
    updateSynthEnvelopeGraph(input.closest('.cat-synth'), settings);
    this.markPlayerStateChanged();
  }

  private synthOscillatorPowerMarkup(moduleState: ModulePresetState | null): string {
    const page = Number.isInteger(this.synthPage) && this.synthPage >= 0 && this.synthPage <= 2 ? this.synthPage : 0;
    const on = synthOscillatorOn(readSynthSettings(moduleState?.settings.synth), page);
    return `<button class="synth-oscillator-power ${on ? 'is-on' : 'is-off'}" type="button" data-synth-oscillator-power aria-pressed="${on}"
      aria-label="OSC ${page + 1} ${on ? 'ligado' : 'desligado'}">${on ? 'ON' : 'OFF'}</button>`;
  }

  private renderSynthOscillatorPower(modal: HTMLElement): void {
    const button = modal.querySelector<HTMLButtonElement>('[data-synth-oscillator-power]');
    const moduleState = this.getActivePresetState()?.modules[7] ?? null;
    if (button) button.outerHTML = this.synthOscillatorPowerMarkup(moduleState);
  }

  // Liga e desliga o OSC da aba aberta, sem perder o Level dele (como no Swift).
  private toggleSynthOscillator(modal: HTMLElement): void {
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!moduleState) return;
    const page = Number.isInteger(this.synthPage) && this.synthPage >= 0 && this.synthPage <= 2 ? this.synthPage : 0;
    const settings = readSynthSettings(moduleState.settings.synth);
    setSynthOscillator(settings, page, !synthOscillatorOn(settings, page));
    moduleState.settings.synth = settings;
    this.renderSynthOscillatorPower(modal);
    this.markPlayerStateChanged();
  }

  private toggleSynthGlideAuto(button: HTMLButtonElement): void {
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!moduleState) return;
    const settings = readSynthSettings(moduleState.settings.synth);
    if (settings.glideAuto) delete settings.glideAuto;
    else settings.glideAuto = true;
    moduleState.settings.synth = settings;
    button.classList.toggle('is-selected', Boolean(settings.glideAuto));
    button.setAttribute('aria-pressed', String(Boolean(settings.glideAuto)));
    this.markPlayerStateChanged();
  }

  private synthPresetSlots(moduleState: ModulePresetState): Array<SynthModuleSettings | null> {
    const source = Array.isArray(moduleState.settings.synthPresets)
      ? moduleState.settings.synthPresets
      : [];
    return Array.from({ length: SYNTH_PRESET_COUNT }, (_, index) => {
      const entry = source[index];
      return isRecord(entry) && Array.isArray(entry.catPatch) ? readSynthSettings(entry) : factorySynthPreset(index + 1);
    });
  }

  private synthPresetNames(moduleState: ModulePresetState): string[] {
    const source = Array.isArray(moduleState.settings.synthPresetNames)
      ? moduleState.settings.synthPresetNames : [];
    return Array.from({ length: SYNTH_PRESET_COUNT }, (_, index) => {
      const name = typeof source[index] === 'string' ? source[index].trim().slice(0, 20) : '';
      return name && !/^Preset \d+$/.test(name) ? name : synthFactoryNames[index]!;
    });
  }

  private persistActiveSynthPreset(): void {
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!moduleState) return;
    const slot = boundedNumber(moduleState.settings.synthActivePreset, 1, SYNTH_PRESET_COUNT, 1);
    const existing = moduleState.settings.synthPresets;
    const slots = Array.isArray(existing) ? existing.slice() : this.synthPresetSlots(moduleState);
    // Every Synth edit belongs to the selected slot. Keeping the slot snapshot
    // current here also covers controls shared with other Config pages (Glide,
    // Mono/Poly, CC Learn), instead of relying on a manual Save button.
    slots[slot - 1] = readSynthSettings(moduleState.settings.synth);
    moduleState.settings.synthPresets = slots;
  }

  private renderSynthEditor(modal: HTMLElement, moduleState: ModulePresetState): void {
    const slots = this.synthPresetSlots(moduleState);
    const activePreset = boundedNumber(moduleState.settings.synthActivePreset, 1, SYNTH_PRESET_COUNT, 1);
    const editor = modal.querySelector<HTMLElement>('[data-synth-editor]');
    if (!editor) return;
    editor.outerHTML = createSynthModuleMarkup(
      moduleState.settings.synth,
      slots.map(Boolean),
      activePreset,
      this.metronome.getBpm(),
      this.synthPresetNames(moduleState),
      this.synthPage,
      moduleState.settings.synthPresetColors,
    );
  }

  private saveSynthPreset(modal: HTMLElement | null, slot: number): void {
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!moduleState || slot < 1 || slot > SYNTH_PRESET_COUNT) return;
    const slots = this.synthPresetSlots(moduleState);
    slots[slot - 1] = { ...readSynthSettings(moduleState.settings.synth) };
    moduleState.settings.synthPresets = slots;
    moduleState.settings.synthActivePreset = slot;
    if (modal) this.renderSynthEditor(modal, moduleState);
    this.markPlayerStateChanged();
    this.setStatus(`Preset ${slot} do ${SYNTH_NAME} salvo.`);
  }

  private loadSynthPreset(modal: HTMLElement | null, slot: number): void {
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!moduleState || slot < 1 || slot > SYNTH_PRESET_COUNT) return;
    const saved = this.synthPresetSlots(moduleState)[slot - 1];
    if (!saved) {
      this.saveSynthPreset(modal, slot);
      return;
    }
    Object.assign(moduleState.settings, synthEnvelope(saved), { synth: saved });
    moduleState.settings.synthActivePreset = slot;
    if (modal) this.renderSynthEditor(modal, moduleState);
    this.markPlayerStateChanged();
    this.setStatus(`Preset ${slot} do ${SYNTH_NAME} carregado.`);
  }

  private showSynthPresetResetConfirmation(modal: HTMLElement): void {
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!moduleState || modal.querySelector('[data-synth-reset-confirmation]')) return;
    const slot = boundedNumber(moduleState.settings.synthActivePreset, 1, SYNTH_PRESET_COUNT, 1);
    const title = `Restaurar o preset “${this.synthPresetNames(moduleState)[slot - 1]}”?`;
    const confirmation = document.createElement('div');
    confirmation.className = 'module-processor-reset-confirmation';
    confirmation.dataset.synthResetConfirmation = '';
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.setAttribute('aria-label', title);
    confirmation.innerHTML = `
      <div>
        <span>Synth</span>
        <strong></strong>
        <p>O som, o nome e a cor deste preset voltarão aos valores de fábrica.</p>
        <footer>
          <button type="button" data-synth-reset-choice="cancel">Cancelar</button>
          <button class="is-danger" type="button" data-synth-reset-choice="confirm">Restaurar</button>
        </footer>
      </div>
    `;
    confirmation.querySelector('strong')!.textContent = title;
    (mobilePlayer || desktopPlayer ? modal : modal.querySelector('.player-modal__surface'))?.append(confirmation);
    const cancel = confirmation.querySelector<HTMLButtonElement>('[data-synth-reset-choice="cancel"]');
    cancel?.addEventListener('click', () => confirmation.remove());
    confirmation.querySelector('[data-synth-reset-choice="confirm"]')?.addEventListener('click', () => {
      confirmation.remove();
      if (this.getActivePresetState()?.modules[7] === moduleState) {
        this.resetSynthPresetToFactory(modal, moduleState, slot);
      }
    });
    cancel?.focus();
  }

  private resetSynthPresetToFactory(modal: HTMLElement, moduleState: ModulePresetState, slot: number): void {
    const settings = moduleState.settings;
    const slots = Array.isArray(settings.synthPresets) ? [...settings.synthPresets] : this.synthPresetSlots(moduleState);
    const sound = factorySynthPreset(slot);
    slots[slot - 1] = sound;
    settings.synthPresets = slots;
    const names = Array.isArray(settings.synthPresetNames) ? settings.synthPresetNames.slice() : [...synthFactoryNames];
    const factoryColors = readSynthPresetColors(undefined);
    const colors = Array.isArray(settings.synthPresetColors) ? settings.synthPresetColors.slice() : factoryColors;
    names[slot - 1] = synthFactoryNames[slot - 1]!;
    colors[slot - 1] = factoryColors[slot - 1]!;
    settings.synthPresetNames = names;
    settings.synthPresetColors = colors;
    const active = boundedNumber(settings.synthActivePreset, 1, SYNTH_PRESET_COUNT, 1);
    if (active === slot) {
      Object.assign(settings, synthEnvelope(sound), { synth: readSynthSettings(sound) });
      this.scheduleNativeEngineSync();
    }
    this.schedulePlayerStateSave();
    this.renderSynthEditor(modal, moduleState);
    this.setStatus(`Preset ${slot} do ${SYNTH_NAME} voltou à configuração de fábrica.`);
  }

  private selectArpeggiatorMode(modal: HTMLElement, moduleNumber: number, mode: ArpeggiatorMode): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readArpeggiatorSettings(moduleState.settings.arpeggiator);
    settings.mode = mode;
    moduleState.settings.arpeggiator = settings;
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-arpeggiator-mode]')) {
      const selected = button.dataset.arpeggiatorMode === mode;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
    this.commitPatternChange();
  }

  private selectArpeggiatorDivision(modal: HTMLElement, moduleNumber: number, division: PatternDivision): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readArpeggiatorSettings(moduleState.settings.arpeggiator);
    settings.division = division;
    moduleState.settings.arpeggiator = settings;
    this.selectPatternButton(modal, '[data-arpeggiator-division]', 'arpeggiatorDivision', division);
    this.commitPatternChange();
  }

  /** Sync do arpejo: ligado mostra as divisões; desligado ("Rate livre") mostra o Rate em ms e o botão Sync. */
  private setArpeggiatorSync(moduleNumber: number, sync: boolean): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readArpeggiatorSettings(moduleState.settings.arpeggiator);
    if (settings.sync === sync) return;
    settings.sync = sync;
    moduleState.settings.arpeggiator = settings;
    this.renderOpenArpeggiatorEditor(moduleNumber, settings);
    this.commitPatternChange();
  }

  private renderOpenArpeggiatorEditor(moduleNumber: number, settings: ArpeggiatorSettings): void {
    if (this.currentModalModuleNumber !== moduleNumber) return;
    const editor = this.modal?.querySelector<HTMLElement>('[data-arpeggiator-editor]');
    if (editor) editor.outerHTML = createArpeggiatorMarkup(settings);
  }

  /** Menu de contexto das divisões do arpejo (o .contextMenu "Rate livre" do Swift). */
  private showArpeggiatorRateMenu(x: number, y: number): void {
    const modal = this.modal;
    if (!modal) return;
    this.hideStudioContextMenu();
    const menu = document.createElement('div');
    menu.className = 'studio-context-menu';
    menu.setAttribute('role', 'menu');
    menu.innerHTML = '<button type="button" role="menuitem" data-arpeggiator-free-rate>Rate livre</button>';
    modal.appendChild(menu);
    const box = menu.getBoundingClientRect();
    menu.style.left = `${Math.max(4, Math.min(x, window.innerWidth - box.width - 4))}px`;
    menu.style.top = `${Math.max(4, Math.min(y, window.innerHeight - box.height - 4))}px`;
    const dismiss = (event: Event) => {
      if (event.target instanceof Node && menu.contains(event.target)) return;
      this.hideStudioContextMenu();
    };
    const escape = (event: KeyboardEvent) => { if (event.key === 'Escape') this.hideStudioContextMenu(); };
    window.setTimeout(() => {
      document.addEventListener('pointerdown', dismiss, true);
      document.addEventListener('keydown', escape, true);
    }, 0);
    this.studioContextMenuCleanup = () => {
      document.removeEventListener('pointerdown', dismiss, true);
      document.removeEventListener('keydown', escape, true);
      menu.remove();
    };
  }

  private hideStudioContextMenu(): void {
    const cleanup = this.studioContextMenuCleanup;
    this.studioContextMenuCleanup = null;
    cleanup?.();
  }

  private selectArpeggiatorOctaves(modal: HTMLElement, moduleNumber: number, octaves: number): void {
    if (!Number.isInteger(octaves) || octaves < 1 || octaves > 4) return;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readArpeggiatorSettings(moduleState.settings.arpeggiator);
    settings.octaves = octaves;
    moduleState.settings.arpeggiator = settings;
    this.selectPatternButton(modal, '[data-arpeggiator-octaves]', 'arpeggiatorOctaves', String(octaves));
    this.commitPatternChange();
  }

  private updateArpeggiatorParameter(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const parameter = input.dataset.patternParameter;
    if (!moduleState) return;
    if (parameter !== 'gate' && parameter !== 'swing' && parameter !== 'rateMs' && parameter !== 'autoFaderDepthDb') return;
    const settings = readArpeggiatorSettings(moduleState.settings.arpeggiator);
    const value = updatePatternRangeOutput(input);
    settings[parameter] = value;
    moduleState.settings.arpeggiator = settings;
    this.commitPatternChange();
    if (parameter === 'autoFaderDepthDb') void this.syncNativeEngine();
  }

  // Auto Fader: liga/desliga, escolhe um ciclo de 1/1 ou 1/2 e ajusta a profundidade em dB.
  private selectArpeggiatorAutoFader(modal: HTMLElement, moduleNumber: number, choice: string): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readArpeggiatorSettings(moduleState.settings.arpeggiator);
    if (choice === 'power') settings.autoFaderEnabled = !settings.autoFaderEnabled;
    else if (choice === '1/1' || choice === '1/2') settings.autoFaderDivision = choice;
    else return;
    moduleState.settings.arpeggiator = settings;
    const card = modal.querySelector<HTMLElement>('.arpeggiator-auto-fader');
    card?.classList.toggle('is-enabled', settings.autoFaderEnabled);
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-arpeggiator-auto-fader]')) {
      const value = button.dataset.arpeggiatorAutoFader;
      const selected = value === 'power'
        ? settings.autoFaderEnabled
        : value === settings.autoFaderDivision;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
    this.commitPatternChange();
    void this.syncNativeEngine();
  }

  private setTranceGateOption(modal: HTMLElement, moduleNumber: number, key: 'division' | 'length', value: string): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readTranceGateSettings(moduleState.settings.tranceGate);
    if (key === 'division') {
      if (!ARPEGGIATOR_DIVISIONS.includes(value as PatternDivision)) return;
      settings.division = value as PatternDivision;
    } else {
      const length = Number(value);
      if (![4, 8, 16].includes(length)) return;
      settings.length = length;
    }
    moduleState.settings.tranceGate = settings;
    const editor = modal.querySelector<HTMLElement>('[data-trance-gate-editor]');
    if (editor) editor.outerHTML = createTranceGateMarkup(settings, this.metronome.getBpm());
    this.commitPatternChange();
  }

  // Sync do Trance Gate: liga e desliga o passo preso ao andamento.
  private toggleTranceGateSync(modal: HTMLElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readTranceGateSettings(moduleState.settings.tranceGate);
    settings.sync = !settings.sync;
    moduleState.settings.tranceGate = settings;
    const editor = modal.querySelector<HTMLElement>('[data-trance-gate-editor]');
    if (editor) editor.outerHTML = createTranceGateMarkup(settings, this.metronome.getBpm());
    this.commitPatternChange();
  }

  private toggleTranceGateStep(button: HTMLButtonElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readTranceGateSettings(moduleState.settings.tranceGate);
    const index = Number(button.dataset.tranceGateStep);
    if (!Number.isInteger(index) || index < 0 || index >= settings.length) return;
    const enabled = !settings.steps[index];
    settings.steps[index] = enabled;
    moduleState.settings.tranceGate = settings;
    button.classList.toggle('is-enabled', enabled);
    button.classList.toggle('is-disabled', !enabled);
    button.setAttribute('aria-pressed', String(enabled));
    const label = button.querySelector('strong');
    if (label) label.textContent = enabled ? 'ON' : 'OFF';
    this.commitPatternChange();
  }

  private updateTranceGateParameter(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const parameter = input.dataset.tranceGateParameter;
    if (!moduleState || !parameter
      || !['gate', 'depth', 'attackMs', 'releaseMs', 'swing', 'rateMs'].includes(parameter)) return;
    const settings = readTranceGateSettings({
      ...readTranceGateSettings(moduleState.settings.tranceGate), [parameter]: Number(input.value),
    });
    moduleState.settings.tranceGate = settings;
    const progress = rangeInputProgress(input);
    const knob = input.closest<HTMLElement>('.pattern-knob');
    knob?.style.setProperty('--knob-progress', String(progress));
    knob?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    const formatted = formatTranceGateValue(parameter, Number(input.value));
    // Com o Sync ligado o knob fica travado e o rodapé mostra o andamento.
    if (parameter === 'rateMs' && settings.sync) return;
    input.setAttribute('aria-valuetext', formatted);
    const output = input.closest('.pattern-knob')?.querySelector<HTMLOutputElement>('output');
    if (output) output.value = formatted;
    this.commitPatternChange();
  }

  private selectPatternButton(
    modal: HTMLElement,
    selector: string,
    datasetKey: string,
    value: string,
  ): void {
    for (const button of modal.querySelectorAll<HTMLButtonElement>(selector)) {
      const selected = button.dataset[datasetKey] === value;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
  }

  private commitPatternChange(): void {
    this.patternPlayback.settingsChanged();
    this.markPlayerStateChanged();
  }

  private renderModulePowerButton(
    button: HTMLButtonElement,
    moduleNumber: number,
    enabled: boolean,
  ): void {
    enabled = enabled && !(moduleNumber === 7 && this.liteMode);
    button.classList.toggle('is-on', enabled);
    button.classList.toggle('is-off', !enabled);
    button.textContent = enabled ? 'ON' : 'OFF';
    button.setAttribute('aria-pressed', String(enabled));
    button.setAttribute('aria-label', `${enabled ? 'Desligar' : 'Ligar'} módulo ${moduleDisplayName(moduleNumber)}`);
  }

  private toggleNoteLearn(moduleNumber: number, bound: NoteRangeBound): void {
    const isSameTarget =
      this.pendingNoteLearn?.moduleNumber === moduleNumber &&
      this.pendingNoteLearn.bound === bound;
    this.cancelNoteLearn();
    if (isSameTarget) return;

    const button = this.root.querySelector<HTMLButtonElement>(
      `.player-module[data-module="${moduleNumber}"] [data-action="learn-note-range"][data-bound="${bound}"]`,
    );
    if (!button) return;

    this.pendingNoteLearn = { moduleNumber, bound };
    button.classList.add('is-learning');
    button.setAttribute('aria-pressed', 'true');
    button.setAttribute('aria-label', `${button.textContent?.trim() ?? ''}. Aguardando uma tecla MIDI`);
    void this.midiInput.requestAccess();
  }

  private resetModuleNoteRange(moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    if (this.pendingNoteLearn?.moduleNumber === moduleNumber) this.cancelNoteLearn();
    moduleState.lowNote = DEFAULT_MODULE_LOW_NOTE;
    moduleState.highNote = DEFAULT_MODULE_HIGH_NOTE;
    const moduleElement = this.root.querySelector<HTMLElement>(`.player-module[data-module="${moduleNumber}"]`);
    if (moduleElement) this.renderModuleActionState(moduleElement, moduleNumber, moduleState);
    this.markPlayerStateChanged();
    this.setStatus(`Key Range do módulo ${moduleDisplayName(moduleNumber)} voltou para ${formatMidiNote(DEFAULT_MODULE_LOW_NOTE)} - ${formatMidiNote(DEFAULT_MODULE_HIGH_NOTE)}.`);
  }

  private cancelNoteLearn(): void {
    this.pendingNoteLearn = null;
    for (const button of this.root.querySelectorAll<HTMLButtonElement>(
      '.player-module__range-button.is-learning',
    )) {
      button.classList.remove('is-learning');
      button.setAttribute('aria-pressed', 'false');
    }
  }

  private handleMidiNote(input: MidiNoteInput): void {
    if (!this.liveMidiEnabled) return;
    // Modo Learn Note: a nota mapeada só troca o preset (o motor nativo já não toca ela).
    if (this.compatibilityMode === 3 && input.channel !== 10 && this.receivePresetNote(input)) return;
    this.receiveChordNote(input);
    // Canal MIDI 10 é reservado aos pads e FX. Ele nunca acende/toca o
    // keyboard principal; somente a nota aprendida dispara seu botão.
    if (input.channel === 10) {
      if (input.pressed && isPadNoteTarget(this.pendingCcLearn)
          && this.modal?.classList.contains('player-modal--cc-learn')) {
        this.pendingCcController = input.noteNumber;
        const status = this.modal.querySelector<HTMLElement>('[data-cc-learn-status]');
        if (status) {
          status.textContent = `Nota ${input.noteNumber} recebida · CH 10`;
          status.classList.add('is-complete');
        }
        const current = this.modal.querySelector<HTMLElement>('[data-cc-learn-current]');
        if (current) current.textContent = `Mapeamento: Nota ${input.noteNumber} · CH 10`;
        this.modal.querySelector<HTMLButtonElement>('[data-modal-action="confirm-cc-learn"]')?.removeAttribute('disabled');
        return;
      }
      for (const [targetKey, noteNumber] of this.ccMappings) {
        if (noteNumber !== input.noteNumber) continue;
        const padMatch = /^pad:([AB]):(C|C#|D|D#|E|F|F#|G|G#|A|A#|B)$/.exec(targetKey);
        if (padMatch && input.pressed && this.isPadBankId(padMatch[1])) {
          this.activateMappedPad(padMatch[1], padMatch[2] ?? 'C');
          continue;
        }
        const effectMatch = /^effect:([1-8]):([1-9]|1[0-2])$/.exec(targetKey);
        if (!effectMatch || !this.isEffectBankId(effectMatch[1])) continue;
        const bank = effectMatch[1];
        const effectNumber = Number(effectMatch[2]);
        if (input.pressed) this.activateMappedEffect(bank, effectNumber);
        else {
          const state = this.effectPadStates.get(bank)?.[effectNumber - 1];
          if (state?.triggerMode === 'gate' && state.gateRelease === 'continue-press') {
            this.releaseEffectPad(bank, effectNumber);
          }
        }
      }
      return;
    }
    const keyboardInputId = this.selectedMidiInputIds[this.keyboardMidiSlot - 1] ?? null;
    const matchesKeyboard = keyboardInputId === null || input.inputId === null || input.inputId === keyboardInputId;
    if (matchesKeyboard) {
      if (this.iosRuntime) this.pendingKeyboardNoteStates.set(input.noteNumber, input.pressed);
      else this.setKeyboardMidiNote(input.noteNumber, input.pressed);
      this.updatePerformanceNoteDisplay(
        `midi:${input.inputId ?? 'virtual'}:${input.channel}:${input.noteNumber}`,
        input.noteNumber,
        input.pressed,
      );
    }
    window.dispatchEvent(new CustomEvent('hookkeys:performance-note', { detail: input }));
    this.patternPlayback.handleInput(input);
    if (input.pressed) this.learnNoteRangeFrom(input.noteNumber, input.inputId);
  }

  /** Modo Learn Note: Learn do preset por Note On (qualquer canal menos o 10 dos Pads/FX) e troca
   * de preset pela nota aprendida, na mesma entrada e canal. Devolve true quando a nota foi usada. */
  private receivePresetNote(input: MidiNoteInput): boolean {
    const device = this.midiInput?.mappingDeviceKey?.(input.inputId) ?? input.inputId;
    if (this.pendingCcLearn?.kind === 'preset' && this.modal?.classList.contains('player-modal--cc-learn')) {
      if (!input.pressed) return false;
      this.pendingCcController = input.noteNumber;
      this.pendingCcProgram = false;
      this.pendingCcNote = true;
      this.pendingCcSource = { channel: input.channel, device };
      const label = `Nota ${formatMidiNote(input.noteNumber)}`;
      const status = this.modal.querySelector<HTMLElement>('[data-cc-learn-status]');
      if (status) {
        status.textContent = `${label} recebida · Canal ${input.channel}`;
        status.classList.add('is-complete');
      }
      const current = this.modal.querySelector<HTMLElement>('[data-cc-learn-current]');
      if (current) current.textContent = `Mapeamento: ${label} · CH ${input.channel}`;
      this.modal.querySelector<HTMLButtonElement>('[data-modal-action="confirm-cc-learn"]')?.removeAttribute('disabled');
      return true;
    }
    let handled = false;
    for (const [key, note] of this.ccMappings) {
      if (note !== input.noteNumber || !this.ccMappingOptions?.get(key)?.note) continue;
      const preset = /^preset:([1-9]|1[0-6])$/.exec(key);
      if (!preset) continue;
      const source = this.ccMappingSources?.get(key);
      if (source && (source.channel !== input.channel || source.device !== device)) continue;
      handled = true;
      if (input.pressed) this.activateMappedPreset(this.activeBank, Number(preset[1]));
    }
    return handled;
  }

  /** Modo Learn Note: as notas aprendidas pelos presets (e, durante o Learn, todo Note On) não chegam
   * ao motor nem ao Bronze Drummer. A lista vai para a camada nativa de MIDI de cada plataforma. */
  private syncBlockedNotes(): void {
    const notes: Array<{ inputId: string | null; channel: number; note: number }> = [];
    let learning = false;
    if (this.compatibilityMode === 3) {
      learning = this.pendingCcLearn?.kind === 'preset' && !!this.modal?.classList.contains('player-modal--cc-learn');
      for (const [key, note] of this.ccMappings) {
        if (!/^preset:([1-9]|1[0-6])$/.test(key) || !this.ccMappingOptions?.get(key)?.note) continue;
        const source = this.ccMappingSources?.get(key);
        if (!source?.device) { notes.push({ inputId: null, channel: source?.channel ?? 0, note }); continue; }
        for (const inputId of this.selectedMidiInputIds) {
          if (inputId && (this.midiInput?.mappingDeviceKey?.(inputId) ?? inputId) === source.device) {
            notes.push({ inputId, channel: source.channel, note });
          }
        }
      }
    }
    const key = JSON.stringify([notes, learning]);
    if (key === this.lastBlockedNotesKey) return;
    this.lastBlockedNotesKey = key;
    void hookKeysNative.setBlockedNotes(notes, learning).catch(() => undefined);
  }

  // O limite de notas do módulo também se aprende tocando no teclado da tela,
  // do A-1 ao C7, e não só num teclado MIDI ligado.
  private learnNoteRangeFrom(noteNumber: number, inputId: string | null): void {
    const pending = this.pendingNoteLearn;
    if (!pending) return;
    const moduleState = this.getActivePresetState()?.modules[pending.moduleNumber - 1];
    if (!moduleState) return;
    if (moduleState.midiInputId && inputId && moduleState.midiInputId !== inputId) return;
    this.applyLearnedMidiNote(noteNumber);
  }

  private updatePerformanceNoteDisplay(source: string, noteNumber: number, pressed: boolean): void {
    if (!Number.isInteger(noteNumber) || noteNumber < 0 || noteNumber > 127) return;
    if (pressed) this.displayedPerformanceNotes.set(source, noteNumber);
    else this.displayedPerformanceNotes.delete(source);
    if (this.iosRuntime) {
      if (this.performanceDisplayFrame !== null) return;
      this.performanceDisplayFrame = window.requestAnimationFrame(() => {
        this.performanceDisplayFrame = null;
        if (this.mounted) this.renderPerformanceNoteDisplay();
      });
    } else this.renderPerformanceNoteDisplay();
  }

  /** Nota do MIDI acesa no teclado principal e no manual de cima do B3 / teclado do Synth. */
  private setKeyboardMidiNote(note: number, pressed: boolean): void {
    this.performanceKeyboard?.setMidiNote(note, pressed);
    for (const keyboard of this.editorKeyboards) if (keyboard.midi) keyboard.controller.setMidiNote(note, pressed);
    this.cameraStage?.setMidiNote(note, pressed);
  }

  private renderPerformanceNoteDisplay(): void {
    for (const [note, pressed] of this.pendingKeyboardNoteStates) {
      this.setKeyboardMidiNote(note, pressed);
    }
    this.pendingKeyboardNoteStates.clear();
    const output = this.root.querySelector<HTMLElement>('[data-note-chord-display]');
    if (output) {
      const label = performanceNotesLabel([...this.displayedPerformanceNotes.values()]);
      if (output.textContent !== label) output.textContent = label;
    }
  }

  private clearPerformanceNoteDisplay(): void {
    if (this.performanceDisplayFrame !== null) window.cancelAnimationFrame(this.performanceDisplayFrame);
    this.performanceDisplayFrame = null;
    this.pendingKeyboardNoteStates.clear();
    this.displayedPerformanceNotes.clear();
    const output = this.root.querySelector<HTMLElement>('[data-note-chord-display]');
    if (output) output.textContent = '—';
  }

  private setChordDisplay(show: boolean): void {
    this.showChords = show;
    try { window.localStorage.setItem(CHORD_DISPLAY_STORAGE_KEY, show ? '1' : '0'); } catch { /* sem storage */ }
    this.root.querySelector('[data-action="open-about"]')?.classList.toggle('is-chords', show);
    this.updateChordDisplay();
  }

  private isChordInput(inputId: string | null): boolean {
    const first = this.selectedMidiInputIds[0] ?? null;
    return first !== null && inputId === first;
  }

  private receiveChordNote(input: MidiNoteInput): void {
    if (!this.isChordInput(input.inputId) || input.noteNumber < 0 || input.noteNumber > 127) return;
    const note = input.noteNumber;
    if (input.pressed && input.velocity > 0) {
      this.chordNotes.set(note, (this.chordNotes.get(note) ?? 0) + 1);
      this.chordSustained.delete(note);
    } else {
      const count = this.chordNotes.get(note);
      if (count === undefined) return;
      if (count > 1) this.chordNotes.set(note, count - 1);
      else this.chordNotes.delete(note);
      // Com o sustain pisado a nota solta continua soando e no acorde.
      if (count === 1 && this.chordPedal) this.chordSustained.add(note);
    }
    this.updateChordDisplay();
  }

  private receiveChordPedal(input: MidiControlChangeInput): void {
    if (!this.isChordInput(input.inputId)) return;
    this.chordPedal = input.value >= 64;
    if (!this.chordPedal) this.chordSustained.clear();
    this.updateChordDisplay();
  }

  // Sem nada tocando (nem preso pelo sustain) o display volta para "–".
  private chordText(): string {
    const sounding = new Set([...this.chordNotes.keys(), ...this.chordSustained]);
    return sounding.size ? bronzeChordName([...sounding]) : '–';
  }

  private updateChordDisplay(): void {
    // O display do CAM mostra o acorde mesmo com a logo no lugar do display.
    if (this.cameraStage) this.cameraStage.setChord(this.chordText());
    if (!this.showChords) return;
    const output = this.root.querySelector<HTMLElement>('[data-brand-chord]');
    if (!output) return;
    const text = this.chordText();
    if (output.textContent !== text) output.textContent = text;
  }

  private triggerPanic(): void {
    this.chordNotes.clear();
    this.chordSustained.clear();
    this.updateChordDisplay();
    this.pendingPatternTransitionReleases.clear();
    this.patternPlayback.reset();
    this.trackTransport?.stop();
    this.metronome.stop();
    this.releasePressedKeyboardKey();
    this.keyboardMidiRouter?.resetExpression();
    for (const bank of PAD_BANK_IDS) this.padBankSelections.set(bank, null);
    for (const [bank, states] of this.effectPadStates) {
      states.forEach((state, index) => {
        state.active = false;
        this.stopEffectPadAudio(bank, index + 1);
      });
    }
    this.renderActivePadBank();
    this.renderActiveEffectBank();
    this.clearPerformanceNoteDisplay();
    void hookKeysNative.stopAllNotes();
    this.setStatus('Panic: notas, pads, efeitos, música e metrônomo interrompidos.');
  }

  private clearCcMapping(target: CcLearnTarget): void {
    const key = this.ccMappingKeyForTarget(target);
    this.ccMappings.delete(key);
    this.ccMappingOptions.delete(key);
    this.ccMappingSources.delete(key);
    this.markPlayerStateChanged(false);
  }

  // No Mac/iPad, "Limpar mapeamento?" é o alerta do sistema por cima do diálogo
  // aberto (o do Learn com a mensagem); no web desktop/mobile ele fica igual. O
  // espaço fixo antes da última palavra imita o alerta do sistema, que nunca
  // deixa uma palavra sozinha na última linha.
  private openCcClear(trigger: HTMLElement, fromLearn = false): void {
    if (mobilePlayer || desktopPlayer) this.showCcClearAlert(fromLearn);
    else this.openChildModal('cc-clear-confirm', null, trigger);
  }

  private showCcClearAlert(fromLearn: boolean): void {
    const modal = this.modal;
    if (!modal || !this.pendingCcClear || modal.querySelector('[data-cc-clear-alert]')) return;
    const confirmation = document.createElement('div');
    confirmation.className = 'module-processor-reset-confirmation';
    confirmation.dataset.ccClearAlert = '';
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.setAttribute('aria-label', 'Limpar mapeamento?');
    confirmation.innerHTML = `
      <div>
        <strong>Limpar mapeamento?</strong>
        ${fromLearn ? '<p>O mapeamento deste controle será\u00a0removido.</p>' : ''}
        <footer>
          <button type="button" data-cc-clear-choice="cancel">Cancelar</button>
          <button class="is-danger" type="button" data-cc-clear-choice="confirm">Limpar</button>
        </footer>
      </div>
    `;
    modal.append(confirmation);
    const cancel = confirmation.querySelector<HTMLButtonElement>('[data-cc-clear-choice="cancel"]');
    cancel?.addEventListener('click', (event) => {
      event.stopPropagation();
      confirmation.remove();
      this.pendingCcClear = null;
    });
    confirmation.querySelector('[data-cc-clear-choice="confirm"]')?.addEventListener('click', (event) => {
      event.stopPropagation();
      const target = this.pendingCcClear;
      confirmation.remove();
      this.pendingCcClear = null;
      if (!target) return;
      this.clearCcMapping(target);
      if (fromLearn) this.returnToPreviousModal();
      else this.reopenCurrentModal();
    });
    cancel?.focus();
  }

  private leaveCcClearConfirmation(cleared = false): void {
    if (cleared && this.modalHistory.at(-1)?.kind === 'cc-learn') this.modalHistory.pop();
    this.pendingCcClear = null;
    this.returnToPreviousModal();
  }

  private openCcLearn(target: CcLearnTarget, trigger: HTMLElement): void {
    this.pendingCcLearn = target;
    const key = this.ccMappingKeyForTarget(target);
    this.pendingCcController = this.ccMappings.get(key) ?? null;
    this.pendingCcSource = this.ccMappingSources.get(key) ?? null;
    const options = this.ccMappingOptions.get(key) ?? DEFAULT_CC_MAPPING_OPTIONS;
    this.pendingCcProgram = options.program === true;
    this.pendingCcNote = options.note === true;
    this.pendingCcInverted = options.inverted;
    this.pendingCcMinimumPercent = options.minimumPercent;
    this.pendingCcMaximumPercent = options.maximumPercent;
    this.pendingCcLimitEndpoint = 'maximum';
    if (this.modal) this.openChildModal('cc-learn', null, trigger);
    else this.openModal('cc-learn', null, trigger);
    void this.midiInput.requestAccess();
    queueMicrotask(() => this.syncBlockedNotes());
  }

  private renderPendingCcLimits(modal: HTMLElement): void {
    if (!this.pendingCcLearn) return;
    const minimumLabel = formatCcLimit(this.pendingCcLearn, this.pendingCcMinimumPercent);
    const maximumLabel = formatCcLimit(this.pendingCcLearn, this.pendingCcMaximumPercent);
    const activeMinimum = this.pendingCcLimitEndpoint === 'minimum';
    const minimumInput = modal.querySelector<HTMLInputElement>('[data-cc-limit="minimum"]');
    const maximumInput = modal.querySelector<HTMLInputElement>('[data-cc-limit="maximum"]');
    if (minimumInput) {
      minimumInput.value = String(this.pendingCcMinimumPercent);
      minimumInput.setAttribute('aria-valuetext', minimumLabel);
      minimumInput.classList.toggle('is-active', activeMinimum);
    }
    if (maximumInput) {
      maximumInput.value = String(this.pendingCcMaximumPercent);
      maximumInput.setAttribute('aria-valuetext', maximumLabel);
      maximumInput.classList.toggle('is-active', !activeMinimum);
    }
    const range = modal.querySelector<HTMLElement>('[data-cc-limit-range]');
    range?.style.setProperty('--cc-limit-minimum', `${this.pendingCcMinimumPercent}%`);
    range?.style.setProperty('--cc-limit-maximum', `${this.pendingCcMaximumPercent}%`);
    const activeOutput = modal.querySelector<HTMLOutputElement>('[data-cc-limit-output]');
    if (activeOutput) activeOutput.value = activeMinimum ? minimumLabel : maximumLabel;
    const minimumOutput = modal.querySelector<HTMLOutputElement>('[data-cc-limit-minimum-output]');
    if (minimumOutput) minimumOutput.value = minimumLabel;
    const maximumOutput = modal.querySelector<HTMLOutputElement>('[data-cc-limit-maximum-output]');
    if (maximumOutput) maximumOutput.value = maximumLabel;
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-cc-limit-endpoint]')) {
      const selected = button.dataset.ccLimitEndpoint === this.pendingCcLimitEndpoint;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
  }

  private ccMappingLabel(target: CcLearnTarget): string {
    const key = this.ccMappingKeyForTarget(target);
    const controller = this.ccMappings.get(key);
    if (controller === undefined) return 'Ainda não mapeado';
    if (isPadNoteTarget(target)) return `${formatMidiNote(controller)} · CH 10`;
    const source = this.ccMappingSources?.get(key);
    if (this.ccMappingOptions?.get(key)?.note) return `${formatMidiNote(controller)}${source ? ` · CH ${source.channel}` : ''}`;
    return `${formatMidiMapping(controller, this.ccMappingOptions?.get(key)?.program)}${formatCcSourceBank(source)}${source ? ` · CH ${source.channel}` : ''}`;
  }

  private ccMappingKeyForTarget(target: CcLearnTarget): string {
    const key = ccMappingKey(target);
    if (target.kind !== 'module-volume' && !isRemapScopedKey(key)) return key;
    const bank = this.bankStates.get(this.activeBank);
    const presetNumber = bank?.selectedPreset ?? null;
    if (!bank || !faderModeUsesPresetMappings(bank.faderMode) || presetNumber === null) return key;
    return target.kind === 'module-volume'
      ? `module-bank:${this.activeBank}:${presetNumber}:${target.moduleNumber}`
      : `remap:${this.activeBank}:${presetNumber}:${key}`;
  }

  /** Program Change: aprende no Learn de preset/banco ou troca o preset/banco mapeado. */
  private receiveProgramChange(input: MidiProgramChangeInput): boolean {
    const device = this.midiInput?.mappingDeviceKey?.(input.inputId) ?? input.inputId;
    const pending = this.pendingCcLearn;
    // Modo Learn Note: o preset aprende Note On ou CC, não Program Change.
    const noteLearn = this.compatibilityMode === 3 && pending?.kind === 'preset';
    if (!noteLearn && acceptsProgramChange(pending) && this.modal?.classList.contains('player-modal--cc-learn')) {
      this.pendingCcController = input.program;
      this.pendingCcProgram = true;
      this.pendingCcNote = false;
      // Modo 2 · MX61: o preset guarda também o banco, igual ao código das Performances do MX61.
      const mx61 = this.compatibilityMode === 2 && pending?.kind === 'preset' && input.bankMSB !== undefined;
      this.pendingCcSource = mx61
        ? { channel: input.channel, device, bankMSB: input.bankMSB, bankLSB: input.bankLSB ?? 0 }
        : { channel: input.channel, device };
      const label = formatMidiMapping(input.program, true) + formatCcSourceBank(this.pendingCcSource);
      const status = this.modal.querySelector<HTMLElement>('[data-cc-learn-status]');
      if (status) {
        status.textContent = `${label} recebido · Canal ${input.channel}`;
        status.classList.add('is-complete');
      }
      const current = this.modal.querySelector<HTMLElement>('[data-cc-learn-current]');
      if (current) current.textContent = `Mapeamento: ${label} · CH ${input.channel}`;
      this.modal.querySelector<HTMLButtonElement>('[data-modal-action="confirm-cc-learn"]')?.removeAttribute('disabled');
      return true;
    }
    if (!this.liveMidiEnabled) return false;
    let handled = false;
    for (const [key, program] of this.ccMappings) {
      if (program !== input.program || !this.ccMappingOptions?.get(key)?.program) continue;
      const source = this.ccMappingSources?.get(key);
      if (source && (source.channel !== input.channel || source.device !== device)) continue;
      if (source?.bankMSB !== undefined && (source.bankMSB !== input.bankMSB || source.bankLSB !== (input.bankLSB ?? 0))) continue;
      const bank = /^bank:([A-F])$/.exec(key);
      if (bank && this.isBankId(bank[1])) { this.showBank(bank[1]); handled = true; continue; }
      const preset = /^preset:([1-9]|1[0-6])$/.exec(key);
      // Modo 1 (CC 91) tem os presets fixos e o Modo Learn Note usa notas; no Desligado e no Modo PC Sy vale o Program Change.
      if (preset && (this.compatibilityMode === 0 || this.compatibilityMode === 2)) { this.activateMappedPreset(this.activeBank, Number(preset[1])); handled = true; }
    }
    return handled;
  }

  /** O alvo que um mapeamento comanda agora: no Remap valem só os Learn do
   * preset aberto para os controles dos módulos; fora dele, só os globais. */
  private activeCcTargetKey(mappingKey: string): string | null {
    const activeBank = this.bankStates.get(this.activeBank);
    const remapActive = !!activeBank && faderModeUsesPresetMappings(activeBank.faderMode);
    const remap = remapKeyParts(mappingKey);
    if (remap) {
      return remapActive && remap[1] === this.activeBank && Number(remap[2]) === activeBank?.selectedPreset
        ? remap[3] ?? null
        : null;
    }
    return remapActive && isRemapScopedKey(mappingKey) ? null : mappingKey;
  }

  private mappedCcRatio(targetKey: string, value: number): number {
    const options = this.ccMappingOptions?.get(targetKey) ?? DEFAULT_CC_MAPPING_OPTIONS;
    const input = Math.min(1, Math.max(0, value / 127));
    const direction = options.inverted ? 1 - input : input;
    const minimum = options.minimumPercent / 100;
    const maximum = options.maximumPercent / 100;
    return minimum + direction * (maximum - minimum);
  }

  private syncKeyboardExpressionInput(): void {
    const route = keyboardMidiRoute(this.keyboardMidiSlot, this.selectedMidiInputIds, this.midiInput.getInputDevices().length);
    const key = JSON.stringify(route);
    if (key === this.keyboardExpressionRouteKey || !this.keyboardExpression) return;
    this.keyboardExpression.cancelGestures();
    this.keyboardMidiRouter?.resetExpression();
    this.keyboardExpression.setInputId(route.inputId);
    this.keyboardExpressionRouteKey = key;
  }

  private handleMidiPitchBend(input: MidiPitchBendInput): void {
    if (!this.liveMidiEnabled) return;
    this.keyboardExpression?.receiveMidi('pitch', input.value, input.inputId);
  }

  private handleMidiControlChange(input: MidiControlChangeInput): void {
    if (!this.liveMidiEnabled) return;
    // O controlador do arpejador precisa conhecer o CC64 para manter também
    // as notas-fonte do acorde, não apenas as vozes já geradas no motor nativo.
    if (input.controller === 64) {
      this.patternPlayback.handleSustain(input.inputId, input.channel, input.value >= 64);
      this.receiveChordPedal(input);
    }
    if (this.compatibilityMode === 1 && input.controller === 91) {
      if (input.value >= 1 && input.value <= PRESET_COUNT) {
        this.activateMappedPreset(this.activeBank, input.value);
      }
      return;
    }
    const wheelControlsRotary = input.controller === 1 && this.receiveRotaryModulation(input.value, input.inputId);
    if (input.controller === 1) {
      this.keyboardExpression?.receiveMidi('mod', input.value, input.inputId);
    }
    const ccSourceKey = `${input.inputId ?? 'virtual'}:${input.channel}:${input.controller}`;
    // Date.now also works in the native/webview and in the isolated desktop
    // controller used by the MIDI mapping tests.
    const receivedAt = Date.now();
    const previous = this.lastCcValues.get(ccSourceKey);
    const previousValue = previous?.value ?? 0;
    this.lastCcValues.set(ccSourceKey, { value: input.value, receivedAt });

    const pending = this.pendingCcLearn;
    // Pads e FX aprendem notas exclusivamente no canal MIDI 10. Um CC não
    // pode substituir sem querer a nota escolhida enquanto o modal está aberto.
    if (isPadNoteTarget(pending)) return;
    // Modo 2 · MX61: o preset aprende só o código das Performances (banco + Program Change), não CC.
    if (this.compatibilityMode === 2 && pending?.kind === 'preset'
        && this.modal?.classList.contains('player-modal--cc-learn')) return;
    if (pending && this.modal?.classList.contains('player-modal--cc-learn')) {
      // A tela continua escutando. Cada mensagem substitui apenas a escolha
      // temporaria; o ultimo CC so e gravado quando o usuario toca em OK.
      this.pendingCcController = input.controller;
      this.pendingCcProgram = false;
      this.pendingCcNote = false;
      this.pendingCcSource = { channel: input.channel, device: this.midiInput?.mappingDeviceKey?.(input.inputId) ?? input.inputId };
      const status = this.modal.querySelector<HTMLElement>('[data-cc-learn-status]');
      if (status) {
        status.textContent = `CC ${input.controller} recebido · Canal ${input.channel}`;
        status.classList.add('is-complete');
      }
      const current = this.modal.querySelector<HTMLElement>('[data-cc-learn-current]');
      if (current) current.textContent = `Mapeamento: CC ${input.controller} · CH ${input.channel}`;
      this.modal.querySelector<HTMLButtonElement>('[data-modal-action="confirm-cc-learn"]')?.removeAttribute('disabled');
      return;
    }

    // Alguns teclados mandam apenas 127 a cada toque (sem o 0 de soltura).
    // Depois do debounce, outro 127 é uma nova pressão válida. A chave inclui
    // dispositivo e canal para o CC de um teclado não travar o de outro.
    const risingEdge = input.value >= 64 && (
      previousValue < 64 || previous === undefined || receivedAt - previous.receivedAt >= 160
    );
    let outputChanged = false;
    let metronomeVolumeChanged = false;
    let padFiltersChanged = false;
    for (const [mappingKey, controller] of this.ccMappings) {
      if (mappingKey.startsWith('pad:') || mappingKey.startsWith('effect:')) continue;
      const mappingOptions = this.ccMappingOptions?.get(mappingKey);
      if (controller !== input.controller || mappingOptions?.program || mappingOptions?.note) continue;
      const source = this.ccMappingSources?.get(mappingKey);
      if (source && (source.channel !== input.channel ||
          source.device !== (this.midiInput?.mappingDeviceKey?.(input.inputId) ?? input.inputId))) continue;
      const continuousRatio = this.mappedCcRatio(mappingKey, input.value);
      const targetKey = this.activeCcTargetKey(mappingKey);
      if (targetKey === null) continue;
      const bankModuleMatch = /^module-bank:([A-F]):([1-9]|1[0-6]):([1-9]|10)$/.exec(targetKey);
      if (bankModuleMatch) {
        const bank = bankModuleMatch[1];
        const presetNumber = Number(bankModuleMatch[2]);
        const moduleNumber = Number(bankModuleMatch[3]);
        const activeBank = this.bankStates.get(this.activeBank);
        if (bank === this.activeBank && activeBank && faderModeUsesPresetMappings(activeBank.faderMode)
            && presetNumber === activeBank.selectedPreset) {
          this.faders.get(moduleNumber)?.setValueDb(visualPositionToFaderDb(continuousRatio), true);
        }
        continue;
      }
      const moduleMatch = /^module:([1-9]|10)$/.exec(targetKey);
      if (moduleMatch) {
        const activeFaderMode = this.bankStates.get(this.activeBank)?.faderMode;
        if (activeFaderMode && faderModeUsesPresetMappings(activeFaderMode)) continue;
        const moduleNumber = Number(moduleMatch[1]);
        this.faders.get(moduleNumber)?.setValueDb(visualPositionToFaderDb(continuousRatio), true);
        continue;
      }

      const moduleControlMatch = /^module-control:([1-9]|10):(.+)$/.exec(targetKey);
      if (moduleControlMatch) {
        const moduleNumber = Number(moduleControlMatch[1]);
        const control = moduleControlMatch[2] ?? '';
        if (control === 'delay:tap') {
          if (risingEdge) this.tapMappedModuleDelay(moduleNumber);
        } else if (moduleNumber === 7 && control === 'rotary:toggle') {
          if (risingEdge && !wheelControlsRotary) this.toggleModuleRotarySpeed();
        } else if (moduleNumber === 7 && control.startsWith('rotary:speed:')) {
          const speed = control.slice('rotary:speed:'.length);
          if (risingEdge && !wheelControlsRotary && (speed === 'brake' || speed === 'slow' || speed === 'fast')) {
            this.setModuleRotarySpeed(speed);
          }
        } else {
          this.applyMappedModuleControl(moduleNumber, control, continuousRatio);
        }
        continue;
      }

      const inputMatch = /^input:([1-9]|10):(sustain|modulation)$/.exec(targetKey);
      if (inputMatch) {
        if (risingEdge) this.toggleModuleInput(Number(inputMatch[1]), inputMatch[2] === 'sustain' ? 'sustain' : 'modulation');
        continue;
      }

      const powerMatch = /^power:([1-9]|10)$/.exec(targetKey);
      if (powerMatch) {
        const powerButton = risingEdge
          ? this.root.querySelector<HTMLButtonElement>(`[data-action="toggle-module"][data-module="${powerMatch[1]}"]`)
          : null;
        if (powerButton) this.toggleModule(Number(powerMatch[1]), powerButton);
        continue;
      }

      const soloMatch = /^solo:([1-9]|10)$/.exec(targetKey);
      if (soloMatch) {
        if (risingEdge) this.toggleModuleSolo(Number(soloMatch[1]));
        continue;
      }

      const octaveMatch = /^octave:([1-9]|10):(up|down)$/.exec(targetKey);
      if (octaveMatch && risingEdge) {
        this.shiftModuleOctave(Number(octaveMatch[1]), octaveMatch[2] === 'up' ? 1 : -1);
        continue;
      }

      const outputMatch = /^output:(music|pads|effects|master)$/.exec(targetKey);
      if (outputMatch && isOutputBus(outputMatch[1])) {
        this.outputLevels[outputMatch[1]] = outputDbFromPosition(continuousRatio * 100);
        outputChanged = true;
        continue;
      }

      if (targetKey === 'pads:low-cutoff' || targetKey === 'pads:high-cutoff') {
        if (targetKey === 'pads:low-cutoff') this.padLowCutHz = cutoffFrequencyFromRatio(continuousRatio);
        else this.padHighCutHz = cutoffFrequencyFromRatio(continuousRatio);
        padFiltersChanged = true;
        continue;
      }

      if (targetKey === 'metronome:volume') {
        const db = outputDbFromPosition(continuousRatio * 100);
        this.metronome.setVolume(continuousRatio <= 0 ? 0 : 10 ** (db / 20));
        metronomeVolumeChanged = true;
        continue;
      }

      if (targetKey === 'track:play') {
        if (risingEdge) void this.trackTransport?.togglePlayStop();
        continue;
      }

      if (targetKey === 'track:rec') {
        // Com o CAM aberto, o REC do MIDI liga e desliga o vídeo.
        if (risingEdge && this.cameraStage?.isOpen) this.cameraStage.toggleRecordFromMidi();
        else if (risingEdge) void this.recordingController?.toggleFromMidi();
        continue;
      }

      if (targetKey === 'metronome:tap' && risingEdge) {
        this.metronome.tap(performance.now());
        this.renderMetronomeState();
        this.markPlayerStateChanged();
        continue;
      }

      if (targetKey === 'metronome:toggle' && risingEdge) {
        this.toggleMetronome();
        continue;
      }

      if ((targetKey === 'metronome:increase' || targetKey === 'metronome:decrease') && risingEdge) {
        const direction = targetKey === 'metronome:increase' ? 1 : -1;
        this.metronome.setBpm(this.metronome.getBpm() + direction * 0.5);
        this.markPlayerStateChanged();
        continue;
      }

      const synthPresetMatch = /^synth-preset:([1-8])$/.exec(targetKey);
      if (synthPresetMatch && risingEdge) {
        const synthModal = this.currentModalKind === 'module-synth' ? this.modal : null;
        this.loadSynthPreset(synthModal, Number(synthPresetMatch[1]));
        continue;
      }

      const padMatch = /^pad:([AB]):(C|C#|D|D#|E|F|F#|G|G#|A|A#|B)$/.exec(targetKey);
      if (padMatch && risingEdge && this.isPadBankId(padMatch[1])) {
        this.activateMappedPad(padMatch[1], padMatch[2] ?? 'C');
        continue;
      }

      const effectMatch = /^effect:([1-8]):([1-9]|1[0-2])$/.exec(targetKey);
      if (effectMatch && risingEdge && this.isEffectBankId(effectMatch[1])) {
        this.activateMappedEffect(effectMatch[1], Number(effectMatch[2]));
        continue;
      }

      const bankMatch = /^bank:([A-F])$/.exec(targetKey);
      if (bankMatch && risingEdge && this.isBankId(bankMatch[1])) { this.showBank(bankMatch[1]); continue; }
      const bankStepMatch = /^bank-step:(-1|1)$/.exec(targetKey);
      if (bankStepMatch && risingEdge) { this.stepBank(bankStepMatch[1] === '-1' ? -1 : 1); continue; }
      const presetMatch = /^preset:([1-9]|1[0-6])$/.exec(targetKey);
      // O Learn CC do preset vale no Desligado e no Modo Learn Note (que aceita nota e CC).
      if (presetMatch && (this.compatibilityMode === 0 || this.compatibilityMode === 3) && risingEdge) {
        this.activateMappedPreset(this.activeBank, Number(presetMatch[1]));
      }
    }

    if (outputChanged) {
      this.renderOutputLevels();
      this.applyMusicOutput();
      this.markPlayerStateChanged();
    }
    if (metronomeVolumeChanged) {
      this.renderMetronomeState();
      this.markPlayerStateChanged();
    }
    if (padFiltersChanged) {
      this.renderPadFilters();
      this.markPlayerStateChanged();
    }
  }

  private activateMappedPad(bank: PadBankId, note: string): void {
    this.activePadBank = bank;
    const active = this.toggleNotePad(note);
    this.dispatchPerformanceTrigger({
      kind: 'note',
      value: note,
      label: `Nota ${note}`,
      active,
      padBank: bank,
    });
  }

  private activateMappedEffect(bank: EffectBankId, effectNumber: number): void {
    this.activeEffectBank = bank;
    this.triggerEffect(bank, effectNumber);
  }

  private triggerEffect(bank: EffectBankId, effectNumber: number): void {
    const effectState = this.effectPadStates.get(bank)?.[effectNumber - 1];
    if (!effectState) return;
    // O FX 1 nativo é sempre Gate/one-shot: só dispara pelo próprio pad ou
    // pelo CC aprendido. Notas do keyboard/MIDI não passam por este método.
    effectState.active = bank === '1'
      ? true
      : effectState.triggerMode === 'toggle' ? !effectState.active : true;
    if (bank === this.activeEffectBank) this.renderActiveEffectBank();
    if (effectState.active) void this.playEffectPadAudio(bank, effectNumber, effectState);
    else this.stopEffectPadAudio(bank, effectNumber);
    this.dispatchPerformanceTrigger({
      kind: 'effect',
      value: String(effectNumber),
      label: effectState.name,
      active: effectState.active,
      effectBank: bank,
      volumeDb: effectState.volumeDb,
    });
  }

  // O controle mapeado leva direto ao banco do preset: o Preset 3 do Banco B
  // tocado com a tela no Banco A já abre o Banco B com ele selecionado.
  private activateMappedPreset(bankId: BankId, presetNumber: number): void {
    if (presetNumber < 1 || presetNumber > PRESET_COUNT) return;
    const bank = this.bankStates.get(bankId);
    if (!bank || (bankId === this.activeBank && bank.selectedPreset === presetNumber)) return;
    if (this.liveMidiEnabled) this.nativePresetTransitionPending = true;
    this.soundfontSelectionRevision += 1;
    this.cancelNoteLearn();
    this.preparePatternPlaybackForPresetTransition();
    this.saveActivePresetState();
    this.activeBank = bankId;
    for (const state of this.bankStates.values()) state.selectedPreset = null;
    bank.selectedPreset = presetNumber;
    this.restoreActivePresetState();
    this.updateVisibleView();
    this.markPlayerStateChanged();
  }

  private preparePatternPlaybackForPresetTransition(): void {
    if (!this.liveMidiEnabled || (!this.nativePresetTransitionPending && !this.nativePresetTransitionInFlight)) {
      this.pendingPatternTransitionReleases.clear();
      this.patternPlayback.reset();
      return;
    }
    for (const note of this.patternPlayback.detachForPresetTransition()) {
      this.pendingPatternTransitionReleases.set(`${note.inputSlot}:${note.noteNumber}`, note);
    }
  }

  private async releasePatternNotesAfterPresetCommit(): Promise<void> {
    for (const [key, note] of [...this.pendingPatternTransitionReleases]) {
      // O commit entra primeiro na mesma fila nativa. Este Note Off alcança a
      // camada antiga já aposentada, deixando o Release/Pulse/Organ terminar
      // naturalmente sem manter a nota presa.
      await hookKeysNative.sendMidi(note.inputSlot, 0x80, note.noteNumber, 0);
      this.pendingPatternTransitionReleases.delete(key);
    }
  }

  private applyLearnedMidiNote(noteNumber: number): void {
    const pending = this.pendingNoteLearn;
    if (!pending) return;

    const moduleState = this.getActivePresetState()?.modules[pending.moduleNumber - 1];
    if (!moduleState) {
      this.cancelNoteLearn();
      return;
    }

    if (pending.bound === 'low') {
      moduleState.lowNote = noteNumber;
      if (moduleState.lowNote > moduleState.highNote) moduleState.highNote = noteNumber;
    } else {
      moduleState.highNote = noteNumber;
      if (moduleState.highNote < moduleState.lowNote) moduleState.lowNote = noteNumber;
    }

    const moduleNumber = pending.moduleNumber;
    this.cancelNoteLearn();
    const moduleElement = this.root.querySelector<HTMLElement>(
      `.player-module[data-module="${moduleNumber}"]`,
    );
    if (moduleElement) this.renderModuleActionState(moduleElement, moduleNumber, moduleState);
    this.markPlayerStateChanged();
    this.setStatus(`Nota ${formatMidiNote(noteNumber)} aplicada ao módulo ${moduleDisplayName(moduleNumber)}.`);
  }

  private shiftModuleOctave(moduleNumber: number, direction: -1 | 1): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const moduleElement = this.root.querySelector<HTMLElement>(
      `.player-module[data-module="${moduleNumber}"]`,
    );
    if (!moduleState || !moduleElement) return;
    moduleState.octaveShift = Math.min(3, Math.max(-3, moduleState.octaveShift + direction));
    this.renderModuleOctaveButtons(moduleElement, moduleNumber, moduleState.octaveShift);
    this.markPlayerStateChanged();
    this.setStatus(`Módulo ${moduleDisplayName(moduleNumber)}: oitava ${moduleState.octaveShift}.`);
  }

  private shiftModuleTranspose(moduleNumber: number, direction: -1 | 1): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const moduleElement = this.root.querySelector<HTMLElement>(
      `.player-module[data-module="${moduleNumber}"]`,
    );
    if (!moduleState || !moduleElement) return;
    moduleState.transposeShift = Math.min(12, Math.max(-12, (moduleState.transposeShift ?? 0) + direction));
    this.renderModuleOctaveButtons(moduleElement, moduleNumber, moduleState.octaveShift);
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
    this.setStatus(`Módulo ${moduleDisplayName(moduleNumber)}: transpose ${moduleState.transposeShift}.`);
  }

  private toggleModuleTransposePage(moduleNumber: number): void {
    if (this.transposePages.has(moduleNumber)) this.transposePages.delete(moduleNumber);
    else this.transposePages.add(moduleNumber);
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const moduleElement = this.root.querySelector<HTMLElement>(
      `.player-module[data-module="${moduleNumber}"]`,
    );
    if (moduleState && moduleElement) {
      this.renderModuleOctaveButtons(moduleElement, moduleNumber, moduleState.octaveShift);
    }
  }

  private shiftGlobalOctave(direction: -1 | 1): void {
    this.globalOctaveShift = Math.min(3, Math.max(-3, this.globalOctaveShift + direction));
    this.renderGlobalOctaveButtons();
    this.markPlayerStateChanged();
    void this.syncGlobalTranspose();
    this.setStatus(`Oitava geral de entrada: ${this.globalOctaveShift}.`);
  }

  private togglePitchMenu(open = !this.root.querySelector('[data-pitch-menu]')): void {
    this.root.querySelectorAll('[data-pitch-menu], [data-pitch-menu-backdrop]').forEach((element) => element.remove());
    const button = this.root.querySelector<HTMLElement>('[data-action="global-pitch-menu"]');
    button?.setAttribute('aria-expanded', String(open));
    button?.classList.toggle('is-menu-open', open);
    if (!open || !button) return;
    const screen = this.root.querySelector<HTMLElement>('.player-screen') ?? this.root;
    const rect = button.getBoundingClientRect();
    const row = (title: string, kind: 'octave' | 'transpose') => `
      <div class="player-pitch-menu__row">
        <strong>${title}</strong>
        <button class="player-global-pitch__button" type="button" data-action="global-pitch-step" data-pitch-kind="${kind}" data-pitch-direction="-1" aria-label="${title} menos">−</button>
        <output data-pitch-menu-value="${kind}"></output>
        <button class="player-global-pitch__button" type="button" data-action="global-pitch-step" data-pitch-kind="${kind}" data-pitch-direction="1" aria-label="${title} mais">+</button>
      </div>`;
    screen.insertAdjacentHTML('beforeend', `
      <button class="player-pitch-menu-backdrop" type="button" data-pitch-menu-backdrop data-action="close-pitch-menu" aria-label="Fechar"></button>
      <div class="player-pitch-menu" data-pitch-menu role="dialog" aria-label="Oct e Trs global">
        ${row('OCT', 'octave')}${row('TRS', 'transpose')}
      </div>`);
    const menu = this.root.querySelector<HTMLElement>('[data-pitch-menu]');
    if (menu) {
      const width = menu.offsetWidth;
      menu.style.left = `${Math.min(Math.max(4, rect.left + rect.width / 2 - width / 2), window.innerWidth - width - 4)}px`;
      menu.style.top = `${rect.bottom + 6}px`;
    }
    this.renderPitchMenu();
  }

  private renderPitchMenu(): void {
    const octave = this.globalOctaveShift;
    const transpose = this.globalTransposeSemitones;
    const button = this.root.querySelector<HTMLElement>('[data-action="global-pitch-menu"]');
    button?.classList.toggle('is-octave-active', octave !== 0 || transpose !== 0);
    button?.setAttribute('aria-label', `OCT/TRS: Oct ${octave}, Trs ${transpose}`);
    const menu = this.root.querySelector<HTMLElement>('[data-pitch-menu]');
    if (!menu) return;
    for (const [kind, value] of [['octave', octave], ['transpose', transpose]] as const) {
      const output = menu.querySelector<HTMLElement>(`[data-pitch-menu-value="${kind}"]`);
      if (output) output.textContent = value > 0 ? `+${value}` : String(value);
      const down = menu.querySelector<HTMLButtonElement>(`[data-pitch-kind="${kind}"][data-pitch-direction="-1"]`);
      const up = menu.querySelector<HTMLButtonElement>(`[data-pitch-kind="${kind}"][data-pitch-direction="1"]`);
      down?.classList.toggle('is-octave-active', value < 0);
      up?.classList.toggle('is-octave-active', value > 0);
      if (down) down.disabled = kind === 'octave' ? value <= -3 : value <= -24;
      if (up) up.disabled = kind === 'octave' ? value >= 3 : value >= 24;
    }
  }

  private renderGlobalOctaveButtons(): void {
    this.renderPitchMenu();
    const downButton = this.root.querySelector<HTMLButtonElement>('[data-action="global-octave-down"]');
    const upButton = this.root.querySelector<HTMLButtonElement>('[data-action="global-octave-up"]');
    const value = this.globalOctaveShift;
    if (downButton) {
      downButton.textContent = value < 0 ? `OCT −${Math.abs(value)}` : 'OCT −';
      downButton.classList.toggle('is-octave-active', value < 0);
      downButton.disabled = value <= -3;
      downButton.setAttribute('aria-label', `Descer uma oitava na entrada geral. Ajuste atual: ${value}`);
    }
    if (upButton) {
      upButton.textContent = value > 0 ? `OCT +${value}` : 'OCT +';
      upButton.classList.toggle('is-octave-active', value > 0);
      upButton.disabled = value >= 3;
      upButton.setAttribute('aria-label', `Subir uma oitava na entrada geral. Ajuste atual: ${value}`);
    }
  }

  private shiftGlobalTranspose(direction: -1 | 1): void {
    this.globalTransposeSemitones = Math.min(24, Math.max(-24, this.globalTransposeSemitones + direction));
    this.renderGlobalTransposeButtons();
    this.markPlayerStateChanged();
    void this.syncGlobalTranspose();
    this.setStatus(`Transpose geral: ${this.globalTransposeSemitones} semitom(ns).`);
  }

  private renderGlobalTransposeButtons(): void {
    this.renderPitchMenu();
    const downButton = this.root.querySelector<HTMLButtonElement>('[data-action="global-transpose-down"]');
    const upButton = this.root.querySelector<HTMLButtonElement>('[data-action="global-transpose-up"]');
    const value = this.globalTransposeSemitones;
    if (downButton) {
      downButton.textContent = value < 0 ? `TRS −${Math.abs(value)}` : 'TRS −';
      downButton.classList.toggle('is-octave-active', value < 0);
      downButton.setAttribute('aria-label', `Descer um semitom o transpose geral. Ajuste atual: ${value}`);
    }
    if (upButton) {
      upButton.textContent = value > 0 ? `TRS +${value}` : 'TRS +';
      upButton.classList.toggle('is-octave-active', value > 0);
      upButton.setAttribute('aria-label', `Subir um semitom o transpose geral. Ajuste atual: ${value}`);
    }
  }

  private async syncGlobalTranspose(): Promise<void> {
    if (!hookKeysNative.isAvailable()) return;
    await hookKeysNative.setGlobalTranspose(this.globalOctaveShift * 12 + this.globalTransposeSemitones);
  }

  private toggleModuleOutputMode(): void {
    this.moduleOutputMono = !this.moduleOutputMono;
    this.renderModuleOutputModeButton();
    this.markPlayerStateChanged();
    this.setStatus(this.moduleOutputMono
      ? 'Módulos em Mono dual: soma L+R sem redução em todos os canais escolhidos.'
      : 'Módulos em Stereo: L e R separados nas rotas de dois canais.');
  }

  private renderModuleOutputModeButton(): void {
    const button = this.root.querySelector<HTMLButtonElement>('[data-action="toggle-module-output-mode"]');
    if (!button) return;
    button.textContent = this.moduleOutputMono ? 'MONO' : 'STEREO';
    button.classList.toggle('is-mono', this.moduleOutputMono);
    button.setAttribute('aria-pressed', String(this.moduleOutputMono));
    button.setAttribute('aria-label',
      `Saída dos módulos em ${this.moduleOutputMono ? 'Mono dual' : 'Stereo'}. Alternar para ${this.moduleOutputMono ? 'Stereo' : 'Mono dual'}`);
  }

  private toggleModuleBendPage(moduleNumber: number): void {
    if (this.bendPages.has(moduleNumber)) this.bendPages.delete(moduleNumber);
    else this.bendPages.add(moduleNumber);
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const moduleElement = this.root.querySelector<HTMLElement>(
      `.player-module[data-module="${moduleNumber}"]`,
    );
    if (moduleState && moduleElement) this.renderModuleActionState(moduleElement, moduleNumber, moduleState);
  }

  private toggleModuleInput(
    moduleNumber: number,
    input: 'sustain' | 'modulation' | 'pitchBend',
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const moduleElement = this.root.querySelector<HTMLElement>(
      `.player-module[data-module="${moduleNumber}"]`,
    );
    if (!moduleState || !moduleElement) return;

    if (input === 'sustain') {
      moduleState.sustainInputEnabled = !moduleState.sustainInputEnabled;
    } else if (input === 'pitchBend') {
      moduleState.pitchBendInputEnabled = moduleState.pitchBendInputEnabled === false;
      void this.syncNativeEngine();
    } else {
      moduleState.modulationInputEnabled = !moduleState.modulationInputEnabled;
    }
    this.renderModuleActionState(moduleElement, moduleNumber, moduleState);
    this.patternPlayback.settingsChanged();
    this.markPlayerStateChanged();
  }

  private renderModuleActionState(
    moduleElement: HTMLElement,
    moduleNumber: number,
    state: ModulePresetState,
  ): void {
    const lowButton = requiredElement<HTMLButtonElement>(
      moduleElement,
      '[data-action="learn-note-range"][data-bound="low"]',
    );
    const highButton = requiredElement<HTMLButtonElement>(
      moduleElement,
      '[data-action="learn-note-range"][data-bound="high"]',
    );
    lowButton.textContent = formatMidiNote(state.lowNote);
    highButton.textContent = formatMidiNote(state.highNote);
    lowButton.setAttribute('aria-label', `Definir nota inicial do módulo ${moduleDisplayName(moduleNumber)}. Atual: ${lowButton.textContent}`);
    highButton.setAttribute('aria-label', `Definir nota final do módulo ${moduleDisplayName(moduleNumber)}. Atual: ${highButton.textContent}`);
    this.renderModuleOctaveButtons(moduleElement, moduleNumber, state.octaveShift);

    const sustainButton = requiredElement<HTMLButtonElement>(
      moduleElement,
      '[data-action="toggle-sustain-input"]',
    );
    const modulationButton = requiredElement<HTMLButtonElement>(
      moduleElement,
      '[data-action="toggle-modulation-input"]',
    );
    this.renderInputFilterButton(
      sustainButton,
      'pedal sustain',
      moduleNumber,
      state.sustainInputEnabled,
    );
    const bend = this.bendPages.has(moduleNumber);
    modulationButton.textContent = bend ? 'BEND' : 'MOD';
    modulationButton.classList.toggle('is-bend-page', bend);
    this.renderInputFilterButton(
      modulationButton,
      bend ? 'a roda de pitch (BEND)' : 'modulation CC1',
      moduleNumber,
      bend ? state.pitchBendInputEnabled !== false : state.modulationInputEnabled,
    );
  }

  private renderModuleOctaveButtons(
    moduleElement: HTMLElement,
    moduleNumber: number,
    octaveShift: number,
  ): void {
    const upButton = requiredElement<HTMLButtonElement>(moduleElement, '[data-action="octave-up"]');
    const downButton = requiredElement<HTMLButtonElement>(moduleElement, '[data-action="octave-down"]');
    // Nome em cima e, aceso, quanto andou embaixo (ex.: +2, −1), dentro do botão.
    const label = (button: HTMLButtonElement, name: string, value: number, active: boolean) => {
      const amount = value > 0 ? `+${value}` : value < 0 ? `−${Math.abs(value)}` : '0';
      button.innerHTML = `<span class="module-key__name">${name}</span>${
        active ? `<span class="module-key__detail">${amount}</span>` : ''}`;
    };
    const transposePage = this.transposePages.has(moduleNumber);
    upButton.classList.toggle('is-transpose-page', transposePage);
    downButton.classList.toggle('is-transpose-page', transposePage);
    if (transposePage) {
      const transpose = this.getActivePresetState()?.modules[moduleNumber - 1]?.transposeShift ?? 0;
      label(upButton, 'TRS +', transpose, transpose > 0);
      label(downButton, 'TRS −', transpose, transpose < 0);
      upButton.classList.toggle('is-octave-active', transpose > 0);
      downButton.classList.toggle('is-octave-active', transpose < 0);
      upButton.setAttribute('aria-label',
        `Subir um semitom no módulo ${moduleDisplayName(moduleNumber)}. Ajuste atual: ${transpose}. Segure para voltar para Oct.`);
      downButton.setAttribute('aria-label',
        `Descer um semitom no módulo ${moduleDisplayName(moduleNumber)}. Ajuste atual: ${transpose}. Segure para voltar para Oct.`);
      return;
    }
    label(upButton, 'OCT +', octaveShift, octaveShift > 0);
    label(downButton, 'OCT −', octaveShift, octaveShift < 0);
    upButton.classList.toggle('is-octave-active', octaveShift > 0);
    downButton.classList.toggle('is-octave-active', octaveShift < 0);
    upButton.setAttribute(
      'aria-label',
      `Subir uma oitava no módulo ${moduleDisplayName(moduleNumber)}. Ajuste atual: ${octaveShift}. Segure para trocar para Trs.`,
    );
    downButton.setAttribute(
      'aria-label',
      `Descer uma oitava no módulo ${moduleDisplayName(moduleNumber)}. Ajuste atual: ${octaveShift}. Segure para trocar para Trs.`,
    );
  }

  private renderInputFilterButton(
    button: HTMLButtonElement,
    inputName: string,
    moduleNumber: number,
    enabled: boolean,
  ): void {
    button.classList.toggle('is-blocked', !enabled);
    button.setAttribute('aria-pressed', String(!enabled));
    button.setAttribute(
      'aria-label',
      `${enabled ? 'Desativar' : 'Ativar'} ${inputName} no módulo ${moduleDisplayName(moduleNumber)}`,
    );
  }

  private openModal(
    kind: ModalKind,
    moduleNumber: number | null,
    trigger: HTMLElement,
    preserveHistory = false,
  ): void {
    this.cancelNoteLearn();
    if (kind === 'module-delay') this.lastDelayTapAt = null;
    if (!preserveHistory) this.modalHistory = [];
    this.closeModal(false, preserveHistory);
    this.modalTrigger = trigger;
    this.currentModalKind = kind;
    this.currentModalModuleNumber = moduleNumber;
    this.syncUnlockOrientation();

    const titleId = `player-modal-title-${this.instanceId}`;
    const modal = document.createElement('section');
    let velocityCurveDrag: { pointerId: number; pointIndex: number; plot: HTMLElement } | null = null;
    const settingsDetail = kind === 'app-settings-midi' || kind === 'app-settings-audio';
    modal.className = `player-modal player-modal--${kind}${settingsDetail ? ' player-modal--app-settings' : ''}${this.cellularLayout ? ' player-modal--cellular' : ''}`;
    modal.setAttribute('role', 'dialog');
    modal.setAttribute('aria-modal', 'true');
    modal.setAttribute('aria-labelledby', titleId);
    const moduleKinds: readonly ModalKind[] = ['sound-selection', 'sound-download', 'module-settings', 'module-polyphony', 'module-velocity', 'module-amp-curve', 'module-filter-velocity', 'module-env-filter', 'module-arpeggiator', 'module-trance-gate', 'module-synth', 'module-eq', 'module-compressor', 'module-reverb', 'module-delay', 'module-rotary', 'module-chorus', 'module-lofi', 'module-organ', 'module-favorite-save'];
    const moduleState = !moduleKinds.includes(kind) || moduleNumber === null
      ? null
      : this.ensureActivePresetState()?.modules[moduleNumber - 1] ?? null;
    const presetState = kind !== 'preset-name' || moduleNumber === null
      ? null
      : this.bankStates.get(this.activeBank)?.presets[moduleNumber - 1] ?? null;
    const activePresetColorIndex = presetColorIndex(presetState?.colorIndex, moduleNumber ?? 1);
    const presetColors = PRESET_COLORS[activePresetColorIndex] ?? PRESET_COLORS[0];
    const effectPadState = kind !== 'effect-pad' || moduleNumber === null
      ? null
      : this.effectPadStates.get(this.activeEffectBank)?.[moduleNumber - 1] ?? null;
    let bodyMarkup = '';
    if (kind === 'sound-selection') {
      // A lista mostra a biblioteca inteira; os bloqueados vêm com cadeado.
      const allowedCategories = this.soundCatalog.categoriesForModule(moduleNumber);
      bodyMarkup = createSoundSelectionMarkup(
        moduleState && (moduleState.category === 'user' || allowedCategories.some(({ id }) => id === moduleState.category))
          ? moduleState.category
          : allowedCategories[0]?.id ?? 'user',
        allowedCategories,
        !this.desktopRuntime,
        this.installedFixedSoundIds,
        moduleState?.timbreId ?? null,
        this.seenSoundIds,
        this.favoriteSummaries(),
        this.lockedLibrarySoundIds(moduleNumber),
        this.soundLibraryView(),
      );
    } else if (kind === 'library-unlock') {
      bodyMarkup = `
        <form class="library-unlock-form" autocomplete="off">
          <p>Use o e-mail e o CPF da sua compra ou cadastro.</p>
          <label>E-mail<input name="email" type="email" maxlength="254" autocapitalize="none" required></label>
          <label>CPF<input name="cpf" type="text" inputmode="numeric" maxlength="14" required></label>
          <p data-library-unlock-status role="status"></p>
          <div class="player-modal__actions">
            <button type="button" class="player-modal__back-button" data-modal-action="cancel">Voltar</button>
            <button type="submit" class="player-modal__confirm-button">Desbloquear</button>
          </div>
        </form>
      `;
    } else if (kind === 'sound-download') {
      const sound = this.selectedCatalogSoundId ? this.soundCatalog.get(this.selectedCatalogSoundId) : null;
      bodyMarkup = createSoundDownloadMarkup(
        sound,
        sound ? this.installedFixedSoundIds.has(sound.id) : false,
        sound ? this.activeSoundDownloads.has(sound.id) : false,
      );
    } else if (kind === 'performance-download') {
      bodyMarkup = createPerformanceDownloadMarkup(this.selectedPerformanceAsset);
    } else if (kind === 'backup-download') {
      bodyMarkup = createBackupDownloadMarkup(this.pendingBackupDownloads);
    } else if (kind === 'about') {
      bodyMarkup = `
        <section class="about-panel">
          <button class="player-navigation__button about-panel__playlist" type="button" data-about-action="open-tracks">
            Playlist
          </button>
        </section>
      `;
    } else if (kind === 'module-settings') {
      // Módulos 5 e 6 voltaram a ser módulos normais: Arpeggiator e Pulse
      // agora são abas de qualquer módulo (ver moduleSettingsPages).
      const replacement = moduleNumber === 7 ? 'organ'
        : moduleNumber === 8 ? 'synth' : 'chorus';
      if (moduleNumber === 8 && moduleState) Object.assign(moduleState.settings, synthEnvelope(readSynthSettings(moduleState.settings.synth)));
      const pages = moduleSettingsPages(replacement, hasVocoder(moduleState?.settings));
      // Abrir o módulo de novo começa fora das páginas de performance; voltar de um diálogo mantém.
      if (!preserveHistory) {
        this.modulePerformanceSection = null;
        this.modulePerformanceBeforeConfig = null;
      }
      const remembered = moduleNumber === null ? undefined : this.moduleConfigPages.get(moduleNumber);
      this.moduleConfigPage = remembered && pages.includes(remembered)
        ? remembered : defaultModuleSettingsPage(pages);
      // Config é uma janela por cima (como no Swift), não a página em que o painel abre.
      // Ao voltar de um diálogo dele (Polifonia), o Config continua aberto como no Mac.
      if (this.moduleConfigPage === 'config' && !preserveHistory) {
        const back = moduleNumber === null ? undefined : this.moduleConfigReturnPages.get(moduleNumber);
        this.moduleConfigPage = back && pages.includes(back) ? back
          : pages.includes('envelope') ? 'envelope' : pages.find((item) => item !== 'config') ?? this.moduleConfigPage;
      }
      bodyMarkup = createModuleSettingsMarkup(
        this.midiInput.getInputDevices(),
        this.selectedMidiInputIds,
        moduleState?.midiInputId ?? null,
        moduleState?.settings ?? {},
        this.metronome.getBpm(),
        this.activeAudioChannelCount(),
        isAudioBusRoute(moduleState?.settings.outputRoute, this.activeAudioChannelCount())
          ? moduleState.settings.outputRoute as AudioBusRoute
          : 'default',
        replacement,
        this.moduleConfigPage,
        moduleNumber !== null && hasNoiseControls(moduleNumber),
        moduleNumber !== null && hasNoiseControls(moduleNumber) ? this.moduleNoiseAvailability(moduleNumber) : null,
      );
    } else if (kind === 'module-polyphony') {
      const polyphony = modulePolyphony(moduleState?.settings.polyphony, moduleNumber === 7, moduleNumber === 8);
      bodyMarkup = `
        <section class="module-polyphony-panel">
          <label>
            <span>Quantidade máxima de vozes</span>
            <input type="number" min="1" max="${moduleNumber === 7 ? 256 : 128}" step="1" inputmode="numeric" value="${polyphony}" data-module-polyphony-input>
          </label>
          <p>Escolha entre 1 e ${moduleNumber === 7 ? 256 : 128} vozes simultâneas para este módulo. O padrão é ${modulePolyphony(undefined, moduleNumber === 7, moduleNumber === 8)}.</p>
        </section>
      `;
    } else if (kind === 'module-amp-curve') {
      const ampSettings = moduleState?.settings ?? {};
      bodyMarkup = createVelocityCurveMarkup(
        { velocityCurve: readAmpCurve(ampSettings.ampCurve) },
        { side: createAmpDepthMarkup(readAmpDepth(ampSettings)), variant: 'amp' },
      );
    } else if (kind === 'module-velocity') {
      bodyMarkup = createVelocityCurveMarkup(moduleState?.settings ?? {}, moduleNumber !== null && moduleNumber !== 8
        ? { ceiling: readVelocityLimit(moduleState?.settings.velocityCeiling) } : {});
    } else if (kind === 'module-filter-velocity') {
      const filterSettings = moduleState?.settings ?? {};
      bodyMarkup = cutoffConfigTabsMarkup('velocity') + createVelocityCurveMarkup(
        { velocityCurve: readFilterVelocityCurve(filterSettings.filterVelocityCurve) },
        {
          side: createFilterVelocityCutoffMarkup(filterSettings),
          variant: 'filter',
          dimmed: !readFilterVelocityEnabled(filterSettings),
        },
      );
    } else if (kind === 'module-env-filter') {
      const envFilterSettings = moduleState?.settings ?? {};
      // O mesmo knob de Cutoff de fora, sem o botão Config (já estamos dentro
      // dele): dá pra ajustar sem sair da aba Env-Filter.
      bodyMarkup = cutoffConfigTabsMarkup('env-filter')
        + createCutoffControl(readModuleCutoffFrequency(envFilterSettings.cutoffHz), false, envFilterSettings, false)
        + createModuleEnvFilterMarkup(envFilterSettings);
    } else if (kind === 'glide-config') {
      bodyMarkup = createGlideVelocityMarkup(moduleNumber === null ? {} : this.glideSettings(moduleNumber));
    } else if (kind === 'module-voice-mode') {
      bodyMarkup = createVoiceModeMarkup(
        moduleNumber === null ? {} : this.glideSettings(moduleNumber),
        this.metronome.getBpm(),
        moduleNumber === 8 ? 'synth' : 'module',
      );
    } else if (kind === 'module-arpeggiator') {
      bodyMarkup = createArpeggiatorMarkup(moduleState?.settings.arpeggiator);
    } else if (kind === 'module-trance-gate') {
      bodyMarkup = createTranceGateMarkup(moduleState?.settings.tranceGate, this.metronome.getBpm());
    } else if (kind === 'module-synth') {
      const synthPresets = moduleState ? this.synthPresetSlots(moduleState) : [];
      bodyMarkup = createSynthModuleMarkup(
        moduleState?.settings.synth,
        synthPresets.map(Boolean),
        moduleState ? boundedNumber(moduleState.settings.synthActivePreset, 1, SYNTH_PRESET_COUNT, 1) : 1,
        this.metronome.getBpm(),
        moduleState ? this.synthPresetNames(moduleState) : [],
        this.synthPage,
        moduleState?.settings.synthPresetColors,
      );
    } else if (kind === 'synth-preset-name' && moduleNumber !== null) {
      const synthModule = this.getActivePresetState()?.modules[7];
      const name = synthModule ? this.synthPresetNames(synthModule)[moduleNumber - 1] : `Preset ${moduleNumber}`;
      const color = readSynthPresetColors(synthModule?.settings.synthPresetColors)[moduleNumber - 1]!;
      bodyMarkup = `
        <section class="preset-name-editor synth-preset-name-editor">
          ${createSynthPresetAppearance(name ?? `Preset ${moduleNumber}`, color)}
        </section>
      `;
    } else if (kind === 'module-eq') {
      bodyMarkup = createModuleEqMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-compressor') {
      bodyMarkup = createModuleCompressorMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-organ') {
      bodyMarkup = createOrganMarkup(moduleState?.settings ?? {}, !this.cellularLayout, this.organEditingLower);
    } else if (kind === 'organ-map-keyboard') {
      bodyMarkup = createOrganMapKeyboardMarkup(moduleState?.settings ?? {}, [0, 1, 2].map((slot) => this.midiSlotName(slot)));
    } else if (kind === 'module-rotary') {
      bodyMarkup = createModuleRotaryMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-chorus') {
      bodyMarkup = createModuleChorusMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-wah') {
      bodyMarkup = createModuleWahMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-phaser') {
      bodyMarkup = createModulePhaserMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-amp') {
      bodyMarkup = createModuleAmpMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-lofi') {
      bodyMarkup = createModuleLoFiMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-reverb') {
      bodyMarkup = createModuleReverbMarkup(moduleState?.settings ?? {});
    } else if (kind === 'module-delay') {
      bodyMarkup = createModuleDelayMarkup(moduleState?.settings ?? {}, this.metronome.getBpm());
    } else if (kind === 'app-settings') {
      bodyMarkup = createAppSettingsMarkup(
        this.compatibilityMode,
        this.seamlessPresetSwitching,
        this.bottomView,
        false,
        this.keyboardMidiSlot,
        this.keyboardStyle,
        // O celular também escolhe o MIDI e o estilo do teclado; no desktop, como no Mac, não há esse card.
        !this.desktopRuntime,
        this.liteMode,
        // Modo Lite em todos, como no Mac.
        true,
        this.libraryUnlock.unlocked,
        recordingAvailable(this.libraryUnlock.unlocked),
      );
    } else if (kind === 'app-settings-record') {
      bodyMarkup = createRecordConfigMarkup(this.recordingController?.recording ?? false);
    } else if (kind === 'module-view') {
      bodyMarkup = createModuleViewMarkup();
    } else if (kind === 'appearance-background' || kind === 'appearance-fader' || kind === 'appearance-modules') {
      bodyMarkup = createAppearanceMarkup(appearanceTarget(kind));
    } else if (kind === 'app-settings-midi') {
      bodyMarkup = createMidiSettingsMarkup(this.midiInput.getInputDevices(), this.selectedMidiInputIds);
    } else if (kind === 'app-settings-audio') {
      bodyMarkup = createAudioSettingsMarkup(
        this.audioDevices, this.selectedAudioDeviceId, this.audioRouting, this.bufferSize, this.sampleRate, this.activeAudioChannelCount(),
        { devices: this.audioInputDevices, deviceId: this.selectedAudioInputId, channel: this.selectedAudioInputChannel },
      );
    } else if (kind === 'keyboard-settings') {
      bodyMarkup = createPerformanceKeyboardSettingsMarkup(this.keyboardMidiSlot, this.keyboardStyle);
    } else if (kind === 'password-reset') {
      bodyMarkup = createNewPasswordMarkup(!this.desktopRuntime);
    } else if (kind === 'compatibility-mode' && this.pendingCompatibilityMode !== null) {
      if (this.pendingCompatibilityMode === 2) {
        bodyMarkup = `
          <section class="compatibility-confirmation">
            <strong>Modo PC Sy</strong>
            <p>Os presets não vêm mapeados: use o Learn PC de cada preset e aperte no teclado o botão que vai abrir ele. O Bronze Keys lê o código de banco + Program Change que o teclado envia, não CC.</p>
          </section>
        `;
      } else if (this.pendingCompatibilityMode === 3) {
        bodyMarkup = `
          <section class="compatibility-confirmation">
            <strong>Modo Learn Note</strong>
            <p>Os presets são mapeados por nota ou CC: use o Learn Note de cada preset e toque a nota (pad) ou mova o controle CC que vai abrir ele. A nota vale em qualquer canal menos o 10 dos Pads/FX, e a nota mapeada só troca o preset e não toca som.</p>
          </section>
        `;
      } else if (this.pendingCompatibilityMode === 1) {
        bodyMarkup = `
          <section class="compatibility-confirmation">
            <strong>Modo 1 · CC 91</strong>
            <p>Os valores 1 a 16 do CC 91 selecionam os presets 1 a 16 do banco aberto.</p>
          </section>
        `;
      } else {
        bodyMarkup = `
          <section class="compatibility-confirmation">
            <strong>Desativar modo compatibilidade?</strong>
            <p>Deseja desativar o modo compatibilidade?</p>
          </section>
        `;
      }
    } else if (kind === 'library-terms') {
      bodyMarkup = `
        <section class="compatibility-confirmation library-terms">
          <strong>Biblioteca desbloqueada</strong>
          <p>${escapeMarkup(libraryTermsText(this.libraryTermsLimit))}</p>
        </section>
      `;
    } else if (kind === 'library-blocked') {
      bodyMarkup = `
        <section class="compatibility-confirmation">
          <strong>Biblioteca bloqueada</strong>
          <p>${escapeMarkup(this.libraryBlockedMessage)}</p>
        </section>
      `;
    } else if (kind === 'compatibility-preset-learn-blocked') {
      bodyMarkup = `
        <section class="compatibility-confirmation">
          <strong>Mapeamento indisponível</strong>
          <p>Desative o modo compatibilidade.</p>
        </section>
      `;
    } else if (kind === 'output-volume') {
      bodyMarkup = createOutputFaderPanelMarkup(this.outputLevels, this.outputEnabled, OUTPUTS);
    } else if (kind === 'module-favorite-save' && moduleNumber !== null) {
      const timbre = hasVocoder(moduleState?.settings) || moduleState?.timbreId ? moduleSoundTitle(moduleState, 'Timbre') : null;
      bodyMarkup = timbre ? `
        <section class="preset-name-editor module-favorite-editor">
          <p>Salvar o timbre <b>${escapeMarkup(timbre)}</b> com toda a configuração do módulo ${moduleDisplayName(moduleNumber)} em Favorites?</p>
          <label class="preset-name-editor__field">
            <span>Nome do favorito</span>
            <input type="text" maxlength="40" autocomplete="off" data-module-favorite-name-input
              value="${escapeMarkup(timbre.slice(0, 40))}">
          </label>
          <p>Ele entra como <b data-module-favorite-label>${escapeMarkup(favoriteLabel(this.moduleFavorites.length, timbre.trim().slice(0, 40) || 'Favorito'))}</b>.</p>
          <p>Ao escolher o favorito na biblioteca, o timbre e os ajustes voltam para o módulo. O volume, o ON/OFF e a entrada MIDI do módulo não mudam.</p>
        </section>
      ` : `
        <section class="cc-clear-confirmation">
          <strong>Escolha um timbre neste módulo antes de salvar um favorito.</strong>
        </section>
      `;
    } else if (kind === 'module-config-copy-confirm' && moduleNumber !== null
        && this.moduleConfigCopySource !== null) {
      bodyMarkup = `
        <section class="cc-clear-confirmation preset-paste-confirmation">
          <strong>Copiar os ajustes do módulo ${moduleDisplayName(this.moduleConfigCopySource)} para o módulo ${moduleDisplayName(moduleNumber)}?</strong>
          <p>Toda a configuração e o timbre do módulo ${moduleDisplayName(moduleNumber)} serão substituídos. O MIDI mapeado e a entrada MIDI do destino serão preservados.</p>
        </section>
      `;
    } else if (kind === 'bank-name' && this.pendingBankEdit) {
      const bankState = this.bankStates.get(this.pendingBankEdit);
      bodyMarkup = `
        <section class="preset-name-editor bank-name-editor">
          <label class="preset-name-editor__field">
            <span>Nome do banco</span>
            <input type="text" maxlength="12" autocomplete="off" data-bank-name-input
              value="${escapeMarkup(bankState?.name || this.pendingBankEdit)}">
          </label>
          <div class="bank-editor-options">
          <button class="preset-name-editor__learn" type="button" data-modal-action="learn-bank-cc">${
  mobilePlayer || desktopPlayer ? 'Learn CC' : `Learn CC · ${this.ccMappingLabel({ kind: 'bank', bank: this.pendingBankEdit })}`}</button>
          <button class="bank-name-editor__advanced" type="button" data-modal-action="open-bank-advanced" aria-expanded="false">Advanced</button>
          </div>
          ${mobilePlayer || desktopPlayer ? `<div class="bank-advanced-panel__modes" role="radiogroup" aria-label="Modo dos faders" data-bank-modes hidden>
            ${bankModeOptions(bankState?.faderMode ?? 'default')}
          </div>` : ''}
          <div class="bank-clipboard-actions">
            <button class="bank-name-editor__advanced" type="button" data-modal-action="copy-bank">Copiar banco</button>
            <button class="bank-name-editor__advanced" type="button" data-modal-action="paste-bank" ${this.bankClipboard && this.bankClipboard.source !== this.pendingBankEdit ? '' : 'disabled'}>Colar banco</button>
          </div>
          ${presetTransferMarkup('bank')}
        </section>
      `;
    } else if (kind === 'effect-bank-name' && this.pendingEffectBankEdit) {
      bodyMarkup = `
        <section class="preset-name-editor bank-name-editor">
          <label class="preset-name-editor__field">
            <span>Nome do FX</span>
            <input type="text" maxlength="12" autocomplete="off" data-effect-bank-name-input
              value="${escapeMarkup(this.effectBankNames.get(this.pendingEffectBankEdit) ?? `FX ${this.pendingEffectBankEdit}`)}">
          </label>
        </section>
      `;
    } else if (kind === 'bank-advanced' && this.pendingBankEdit) {
      const mode = this.bankStates.get(this.pendingBankEdit)?.faderMode ?? 'default';
      bodyMarkup = `
        <section class="bank-advanced-panel">
          <div class="bank-advanced-panel__modes" role="radiogroup" aria-label="Comportamento dos faders">
            ${bankModeOptions(mode)}
          </div>
          <p><b>Default:</b> o mesmo Learn CC vale em todos os presets e cada preset restaura sua posição de volume.</p>
          <p><b>Master:</b> o mesmo Learn CC vale em todos os presets e os volumes permanecem onde estão ao trocar de preset.</p>
          <p><b>Remap:</b> cada preset usa o próprio Learn CC (volume, ON/OFF, SOLO e tudo de Settings) e restaura sua posição de volume.</p>
        </section>
      `;
    } else if (kind === 'preset-name' && moduleNumber !== null) {
      bodyMarkup = `
        <section class="preset-name-editor">
          <label class="preset-name-editor__field">
            <span>Nome do preset</span>
            <input type="text" maxlength="20" autocomplete="off" data-preset-name-input>
          </label>
          <div class="preset-name-editor__preview" aria-label="Prévia do botão">
            <button
              class="player-preset-button is-selected preset-name-editor__preview-button"
              type="button"
              disabled
              style="--preset-accent: ${presetColors[0]}; --preset-dark: ${presetColors[1]}"
            >
              <span class="player-preset-button__number">${moduleNumber.toString().padStart(2, '0')}</span>
              <span class="player-preset-button__label"></span>
            </button>
          </div>
          <div class="preset-color-palette" role="radiogroup" aria-label="Cor do preset">
            ${PRESET_COLORS.map((colors, colorIndex) => `
              <button
                class="preset-color-option${colorIndex === activePresetColorIndex ? ' is-selected' : ''}"
                type="button"
                data-preset-color-index="${colorIndex}"
                role="radio"
                aria-checked="${colorIndex === activePresetColorIndex}"
                aria-label="Cor ${colorIndex + 1}"
                style="--preset-accent: ${colors[0]}; --preset-dark: ${colors[1]}"
              ></button>
            `).join('')}
          </div>
          <div class="cc-action-pair preset-name-editor__cc-actions${this.compatibilityMode === 1 ? ' is-compatibility-blocked' : ''}">
            <button class="preset-name-editor__learn" type="button" data-modal-action="learn-preset-cc"${
  this.compatibilityMode === 1 ? ' aria-disabled="true"' : ''}>
              <span>${this.compatibilityMode === 2 ? 'Learn PC' : this.compatibilityMode === 3 ? 'Learn Note' : 'Learn CC'}</span>
              <small>${this.ccMappingLabel({ kind: 'preset', bank: this.activeBank, presetNumber: moduleNumber })}</small>
            </button>
            <button class="cc-action-pair__clean" type="button" data-modal-action="clean-preset-cc"${
  this.compatibilityMode === 1 ? ' aria-disabled="true"' : ''}>Clean</button>
          </div>
          ${presetTransferMarkup('preset')}
        </section>
      `;
    } else if (kind === 'module-power-learn-choice' && moduleNumber !== null) {
      bodyMarkup = `
        <section class="module-power-learn-choice">
          <p>Escolha qual comando do módulo ${moduleDisplayName(moduleNumber)} deseja mapear.</p>
          <div>
            <button type="button" data-modal-action="learn-module-power" data-module-learn-choice="power">
              <strong>ON/OFF</strong>
              <small>${this.ccMappingLabel({ kind: 'module-power', moduleNumber })}</small>
            </button>
            <button type="button" data-modal-action="learn-module-power" data-module-learn-choice="solo">
              <strong>SOLO</strong>
              <small>${this.ccMappingLabel({ kind: 'module-solo', moduleNumber })}</small>
            </button>
          </div>
        </section>
      `;
    } else if (kind === 'module-solo-learn-menu') {
      bodyMarkup = `
        <section class="module-power-learn-choice module-solo-learn-menu">
          <p>Escolha o módulo e mova o controle MIDI que vai ligar e desligar o SOLO dele.</p>
          <div>
            ${moduleNumbers.map((soloModule) => `
              <button type="button" data-modal-action="learn-module-solo" data-module="${soloModule}"
                class="${this.soloedModuleNumber === soloModule ? 'is-soloed' : ''}">
                <strong>Módulo ${moduleDisplayName(soloModule)} · SOLO</strong>
                <small>${this.ccMappingLabel({ kind: 'module-solo', moduleNumber: soloModule })}</small>
              </button>
            `).join('')}
          </div>
        </section>
      `;
    } else if (kind === 'cc-learn' && this.pendingCcLearn) {
      const currentController = this.pendingCcController;
      const continuous = isContinuousCcTarget(this.pendingCcLearn);
      const padNoteLearn = isPadNoteTarget(this.pendingCcLearn);
      const ccMinimum = formatCcLimit(this.pendingCcLearn, this.pendingCcMinimumPercent);
      const ccMaximum = formatCcLimit(this.pendingCcLearn, this.pendingCcMaximumPercent);
      const mx61Learn = this.compatibilityMode === 2 && this.pendingCcLearn.kind === 'preset';
      const presetNoteLearn = this.compatibilityMode === 3 && this.pendingCcLearn.kind === 'preset';
      // Textos do BronzeMIDILearnDialog (Swift): só os Pads/FX aprendem "NOTE";
      // presets em Modo PC Sy ou Learn Note continuam no "Learn CC" com a dica do modo.
      bodyMarkup = `
        <section class="cc-learn-panel">
          <div class="cc-learn-panel__badge" aria-hidden="true">${padNoteLearn ? 'NOTE' : 'CC'}</div>
          <strong>${padNoteLearn ? 'Learn Note' : 'Learn CC'}</strong>
          <p data-cc-learn-status>${padNoteLearn ? 'Toque a nota no canal MIDI 10.'
            : presetNoteLearn ? 'Toque a nota (pad) ou mova o controle CC que vai abrir este preset. Nota em qualquer canal menos o 10.'
            : mx61Learn ? 'Aperte no teclado o botão que vai abrir este preset (banco + Program Change).'
              : acceptsProgramChange(this.pendingCcLearn) ? 'Mova o controle CC ou envie um Program Change.' : 'Mova o controle CC no teclado.'}</p>
          <small data-cc-learn-current>${currentController == null ? 'Ainda não mapeado'
            : padNoteLearn ? `Mapeamento: Nota ${currentController} · CH 10`
              : this.pendingCcNote ? `Mapeamento: Nota ${formatMidiNote(currentController)}${this.pendingCcSource ? ` · CH ${this.pendingCcSource.channel}` : ''}`
              : `Mapeamento: ${formatMidiMapping(currentController, this.pendingCcProgram)}${formatCcSourceBank(this.pendingCcSource)}${this.pendingCcSource ? ` · CH ${this.pendingCcSource.channel}` : ''}`}</small>
          ${continuous ? `
            <div class="cc-learn-curve" aria-label="Curva do controle contínuo">
              <button class="${this.pendingCcInverted ? 'is-selected' : ''}" type="button"
                data-modal-action="toggle-cc-invert" aria-pressed="${this.pendingCcInverted}">Inverter</button>
              <label>
                <span>Limite CC <output data-cc-limit-output>${ccMaximum}</output></span>
                <div class="cc-limit-endpoints">
                  <button type="button" data-modal-action="select-cc-limit-endpoint"
                    data-cc-limit-endpoint="minimum" aria-pressed="false">
                    <small>Mínimo</small><output data-cc-limit-minimum-output>${ccMinimum}</output>
                  </button>
                  <button class="is-selected" type="button" data-modal-action="select-cc-limit-endpoint"
                    data-cc-limit-endpoint="maximum" aria-pressed="true">
                    <small>Máximo</small><output data-cc-limit-maximum-output>${ccMaximum}</output>
                  </button>
                </div>
                <div class="cc-limit-range" data-cc-limit-range
                  style="--cc-limit-minimum:${this.pendingCcMinimumPercent}%;--cc-limit-maximum:${this.pendingCcMaximumPercent}%">
                  <input type="range" min="0" max="100" step="0.1" value="${this.pendingCcMinimumPercent}"
                    data-cc-limit="minimum" aria-label="Limite mínimo do CC" aria-valuetext="${ccMinimum}">
                  <input class="is-active" type="range" min="0" max="100" step="0.1" value="${this.pendingCcMaximumPercent}"
                    data-cc-limit="maximum" aria-label="Limite máximo do CC" aria-valuetext="${ccMaximum}">
                </div>
              </label>
              <small>Arraste as duas alças para definir o mínimo e o máximo do curso do CC.</small>
            </div>
          ` : ''}
        </section>
      `;
    } else if (kind === 'cc-clear-confirm' && this.pendingCcClear) {
      const controller = this.ccMappings.get(this.ccMappingKeyForTarget(this.pendingCcClear));
      bodyMarkup = `
        <section class="cc-clear-confirmation">
          <strong>Limpar mapeamento?</strong>
          <p>${controller === undefined ? 'Este controle ainda não possui CC mapeado.' : `O CC ${controller} será removido de ${ccLearnTargetLabel(this.pendingCcClear)}.`}</p>
        </section>
      `;
    } else if (kind === 'metronome') {
      bodyMarkup = `
        <section class="metronome-panel">
          <div class="metronome-panel__meter-options">
            <button class="${this.metronome.isAccentEnabled() ? 'is-selected' : ''}" type="button" data-modal-action="toggle-metronome-accent" aria-pressed="${this.metronome.isAccentEnabled()}">A-B</button>
            <label class="metronome-signature" aria-label="Compasso">
              <input type="number" min="1" max="16" step="1" inputmode="numeric" value="${this.metronome.getTimeSignatureNumerator()}" data-metronome-signature="numerator">
              <span>/</span>
              <input type="number" min="2" max="16" step="2" inputmode="numeric" value="${this.metronome.getTimeSignatureDenominator()}" data-metronome-signature="denominator">
            </label>
            <button class="${this.metronome.isDoubleTimeEnabled() ? 'is-selected' : ''}" type="button" data-modal-action="toggle-metronome-double" aria-pressed="${this.metronome.isDoubleTimeEnabled()}">2x</button>
          </div>
          <div class="metronome-panel__sounds" aria-label="Som do metrônomo">
            ${([1, 2, 3, 4, 5] as const).map((sound) => `
              <button class="${this.metronome.getClickSound() === sound ? 'is-selected' : ''}" type="button" data-metronome-sound="${sound}">Click ${sound}</button>
            `).join('')}
          </div>
          <div class="player-modal__inline-cc-actions">
            <button type="button" data-modal-action="learn-metronome-cc">
              <span>Learn CC · ON / OFF</span>
              <small>${this.ccMappingLabel({ kind: 'metronome-toggle' }).replace(/^Ainda não mapeado$/, 'Não mapeado')}</small>
            </button>
            <button type="button" data-modal-action="clean-metronome-cc">Clean</button>
          </div>
        </section>
      `;
    } else if (kind === 'tempo-edit') {
      bodyMarkup = `
        <section class="tempo-editor">
          <label>
            <span>Tempo</span>
            <input type="${this.desktopRuntime && !desktopPlayer ? 'number' : 'text'}" min="60" max="300" maxlength="5" step="0.5" inputmode="decimal" aria-label="BPM" value="${mobilePlayer || desktopPlayer ? this.metronome.getBpm().toFixed(1) : formatBpm(this.metronome.getBpm())}" data-tempo-input data-keyboard-numeric="true" data-keyboard-decimal="true">
            <small>60 a 300 BPM</small>
          </label>
          <div class="player-modal__inline-cc-actions">
            <button type="button" data-modal-action="learn-tempo-cc">
              <span>Learn CC · Tap Tempo</span>
              ${mobilePlayer || desktopPlayer ? '' : `<small>${this.ccMappingLabel({ kind: 'tap-tempo' })}</small>`}
            </button>
            <button type="button" data-modal-action="clean-tempo-cc">Clean</button>
          </div>
        </section>
      `;
    } else if (kind === 'effect-pad' && moduleNumber !== null) {
      const activeColorIndex = (effectPadState?.colorIndex ?? moduleNumber - 1) % EFFECT_PAD_COLORS.length;
      const activeColors = EFFECT_PAD_COLORS[activeColorIndex] ?? EFFECT_PAD_COLORS[0];
      const hasFixedEffectName = this.activeEffectBank === '1';
      const effectName = hasFixedEffectName
        ? bundledFxOne(moduleNumber)?.name
          ?? effectPadState?.name
          ?? `Efeito ${moduleNumber}`
        : effectPadState?.name ?? `FX ${moduleNumber}`;
      const supportsAudioAssignment = this.activeEffectBank !== '1';
      // Learn Note do Mac: "Nota 36 · CH 10" ou "Ainda não mapeado".
      const effectLearnNote = this.ccMappings.get(this.ccMappingKeyForTarget({ kind: 'effect', bank: this.activeEffectBank, effectNumber: moduleNumber }));
      bodyMarkup = `
        <section
          class="effect-pad-editor${supportsAudioAssignment ? ' has-audio-options' : ''}${hasFixedEffectName ? ' has-fixed-name' : ''}"
          data-effect-color-index="${activeColorIndex}"
          data-effect-mode="${hasFixedEffectName ? 'gate' : effectPadState?.triggerMode ?? 'toggle'}"
          data-effect-gate-release="${effectPadState?.gateRelease ?? 'infinite'}"
        >
          ${hasFixedEffectName ? '' : `
            <label class="effect-pad-editor__field">
              <span>Nome do efeito</span>
              <input type="text" maxlength="12" autocomplete="off" placeholder="Nome do efeito" aria-label="Nome do efeito" data-effect-name-input>
            </label>
          `}
          <div class="effect-pad-editor__preview" aria-label="Prévia do pad">
            <button
              class="performance-pad performance-pad--effect effect-pad-editor__preview-button"
              type="button"
              disabled
              style="--effect-accent: ${activeColors[0]}; --effect-dark: ${activeColors[1]}"
            ><span>${escapeMarkup(effectName)}</span></button>
          </div>
          <div class="effect-color-palette" role="radiogroup" aria-label="Cor do efeito">
            ${EFFECT_PAD_COLORS.map((colors, colorIndex) => `
              <button
                class="effect-color-option${colorIndex === activeColorIndex ? ' is-selected' : ''}"
                type="button"
                data-effect-color-index="${colorIndex}"
                role="radio"
                aria-checked="${colorIndex === activeColorIndex}"
                aria-label="Cor ${colorIndex + 1}"
                style="--effect-accent: ${colors[0]}; --effect-dark: ${colors[1]}"
              ></button>
            `).join('')}
          </div>
          <div class="cc-action-pair effect-pad-editor__cc-actions">
            <button class="effect-pad-editor__learn" type="button" data-modal-action="learn-effect-cc">
              <span>Learn Note</span>
              <small>${effectLearnNote === undefined ? 'Ainda não mapeado' : `Nota ${effectLearnNote} · CH 10`}</small>
            </button>
            <button class="cc-action-pair__clean" type="button" data-modal-action="clean-effect-cc">Clean</button>
          </div>
          ${supportsAudioAssignment ? `
            <div class="effect-pad-editor__options">
              <button type="button" data-modal-action="toggle-effect-mode-options">
                <span>Modo · <b data-effect-mode-label>${effectPadState?.triggerMode === 'gate' ? 'Gate' : 'Toggle'}</b></span>
              </button>
              <button type="button" data-modal-action="choose-effect-audio">
                <span>Escolher FX</span>
              </button>
              <input
                type="file"
                accept="audio/wav,audio/x-wav,audio/aiff,audio/x-aiff,audio/mpeg,.wav,.wave,.aif,.aiff,.mp3"
                data-effect-audio-file
                hidden
              >
            </div>
            <div class="effect-mode-options" data-effect-mode-options hidden>
              <div class="effect-mode-options__primary">
                <button class="${effectPadState?.triggerMode === 'toggle' ? 'is-selected' : ''}" type="button" data-effect-mode="toggle">Toggle</button>
                <button class="${effectPadState?.triggerMode === 'gate' ? 'is-selected' : ''}" type="button" data-effect-mode="gate">Gate</button>
              </div>
              <div class="effect-mode-options__gate" data-effect-gate-options ${effectPadState?.triggerMode === 'gate' ? '' : 'hidden'}>
                <button class="${effectPadState?.gateRelease === 'infinite' ? 'is-selected' : ''}" type="button" data-effect-gate-release="infinite">Infinite Release</button>
                <button class="${effectPadState?.gateRelease === 'continue-press' ? 'is-selected' : ''}" type="button" data-effect-gate-release="continue-press">Continue Press</button>
              </div>
            </div>
            <p class="effect-pad-editor__file" data-effect-audio-label>${effectPadState?.audioFileName ? 'Arquivo importado' : 'Nenhum arquivo'}</p>
            <button class="effect-pad-editor__rename-bank" type="button" data-modal-action="rename-effect-bank">Renomear banco</button>
          ` : ''}
        </section>
      `;
    } else if (kind === 'user') {
      bodyMarkup = `
        <section class="user-panel">
          <div class="user-panel__identity">
            <button class="user-profile-photo" type="button" data-user-profile-action="choose-photo" aria-label="Escolher foto do perfil">
              <span data-user-photo-fallback aria-hidden="true"></span>
              <img data-user-photo alt="Foto do perfil" hidden>
              <b aria-hidden="true">+</b>
            </button>
            <div class="user-panel__identity-copy">
              <span>Perfil</span>
              <div class="user-panel__name-row">
                <strong data-user-name></strong>
                <button class="user-profile-edit-name" type="button" data-user-profile-action="edit-name" aria-label="Editar nome">
                  <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 16.5V20h3.5L18.8 8.7l-3.5-3.5L4 16.5Zm17-10.6a1 1 0 0 0 0-1.4l-1.5-1.5a1 1 0 0 0-1.4 0l-1.7 1.7 3.5 3.5L21 5.9Z"/></svg>
                </button>
              </div>
              <small data-user-created>Carregando data da conta...</small>
            </div>
            <input type="file" accept="image/*" data-user-profile-file hidden>
          </div>
          <div class="user-panel__profile-body">
            <nav class="user-panel__buttons" aria-label="Opções da conta">
              <button class="user-panel__action-button" type="button" data-modal-action="make-backup">Salvar backup</button>
              <button class="user-panel__action-button" type="button" data-modal-action="restore-backup">Restaurar backup</button>
              <input type="file" accept=".zip,application/zip,.json,application/json" data-player-backup-file hidden>
              <button class="user-panel__action-button" type="button" data-modal-action="reset-password">Redefinir senha</button>
              <button class="user-panel__action-button" type="button" data-modal-action="show-devices">Dispositivos</button>
            </nav>
            <div class="user-panel__licenses" data-user-licenses>
              <span class="loading-orbit" aria-hidden="true"></span>
              <p>Carregando suas licenças...</p>
            </div>
          </div>
          <p class="user-profile-message" data-user-profile-message role="status" aria-live="polite"></p>
          <div class="user-photo-preview" data-user-photo-preview hidden>
            <div class="user-photo-preview__dialog" role="dialog" aria-modal="true" aria-labelledby="user-photo-preview-title">
              <strong id="user-photo-preview-title">Prévia da foto</strong>
              <div class="user-photo-preview__editor" data-user-photo-crop>
                <canvas width="720" height="405" data-user-photo-canvas aria-label="Ajuste da foto do perfil"></canvas>
                <span class="user-photo-preview__mask" aria-hidden="true"></span>
                <div class="user-photo-preview__zoom" aria-label="Zoom da foto">
                  <button type="button" data-user-photo-zoom="in" aria-label="Aumentar foto">+</button>
                  <button type="button" data-user-photo-zoom="out" aria-label="Diminuir foto">−</button>
                </div>
              </div>
              <p>Arraste a imagem e ajuste o zoom. A área dentro do círculo será usada no perfil.</p>
              <div class="user-photo-preview__actions">
                <button type="button" data-modal-action="cancel-user-photo">Escolher outra</button>
                <button type="button" data-modal-action="save-user-photo">Usar esta foto</button>
              </div>
            </div>
          </div>
        </section>
      `;
    } else if (kind === 'user-name') {
      bodyMarkup = `
        <section class="user-name-editor">
          <label>
            <span>Nome do usuário</span>
            <input type="text" maxlength="80" autocomplete="name" autocapitalize="words" spellcheck="false" data-user-name-input>
          </label>
          <p data-user-name-message role="alert" aria-live="polite"></p>
        </section>
      `;
    } else if (kind === 'tracks') {
      bodyMarkup = createTracksPanelMarkup();
    }
    const processorKind = kind === 'module-eq' ? 'eq'
      : kind === 'module-compressor' ? 'compressor'
        : kind === 'module-reverb' ? 'reverb'
          : kind === 'module-delay' ? 'delay'
            : kind === 'module-rotary' ? 'rotary'
              : kind === 'module-chorus' ? 'chorus'
                : kind === 'module-wah' ? 'wah'
                : kind === 'module-phaser' ? 'phaser'
                : kind === 'module-amp' ? 'amp'
                : kind === 'module-lofi' ? 'lofi'
                : kind === 'module-env-filter' ? 'cutoffEnvelope' : null;
    const patternKind = kind === 'module-arpeggiator' ? 'arpeggiator'
      : kind === 'module-trance-gate' ? 'trance-gate' : null;
    const processorEnabled = patternKind === 'arpeggiator'
      ? readArpeggiatorSettings(moduleState?.settings.arpeggiator).enabled
      : patternKind === 'trance-gate'
        ? readTranceGateSettings(moduleState?.settings.tranceGate).enabled
      : processorKind === 'eq'
      ? moduleState?.settings.eqEnabled !== false
      : processorKind === 'compressor'
        ? readModuleCompressorSettings(moduleState?.settings.compressor).enabled
        : processorKind === 'reverb'
          ? readModuleReverbSettings(moduleState?.settings.reverb).enabled
          : processorKind === 'delay'
            ? readModuleDelaySettings(moduleState?.settings.delay).enabled
            : processorKind === 'rotary'
              ? readModuleRotarySettings(moduleState?.settings.rotary).enabled
              : processorKind === 'chorus'
                ? readModuleChorusSettings(moduleState?.settings.chorus).enabled
                : processorKind === 'wah' ? readModuleWahSettings(moduleState?.settings.wah).enabled
                : processorKind === 'phaser' ? readModulePhaserSettings(moduleState?.settings.phaser).enabled
                : processorKind === 'amp' ? readModuleAmpSettings(moduleState?.settings.amp).enabled
                : processorKind === 'lofi'
                  ? readModuleLoFiSettings(moduleState?.settings.lofi).enabled
                : processorKind === 'cutoffEnvelope'
                  ? readModuleCutoffEnvelopeSettings(moduleState?.settings.cutoffEnvelope).enabled : false;
    const settingsPagePower = kind === 'module-settings'
      ? moduleSettingsPagePower(this.moduleConfigPage, moduleState?.settings ?? {})
      : null;
    const footerMarkup = kind === 'user'
      ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>
        `
      : kind === 'user-name'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Cancelar</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="save-user-name">Aplicar</button>
        `
      : kind === 'password-reset'
        ? `<button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>`
      : kind === 'tracks'
        ? `
          <button class="player-modal__back-button tracks-footer-button--back" type="button" data-modal-action="cancel"><svg class="tracks-footer-icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M15 5l-7 7 7 7"/></svg>Voltar</button>
          <button class="tracks-footer-button tracks-footer-button--delete-all" type="button" data-tracks-action="delete-all" disabled aria-disabled="true"><svg class="tracks-footer-icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M4 7h16M9 7V4.5h6V7M6.5 7l1 13h9l1-13M10 11v6M14 11v6"/></svg>Delete All</button>
          <button class="tracks-footer-button tracks-footer-button--add" type="button" data-tracks-action="add-music"><svg class="tracks-footer-icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M12 5v14M5 12h14"/></svg>Add música</button>
          <button class="tracks-footer-button tracks-footer-button--create" type="button" data-tracks-action="create-playlist"><svg class="tracks-footer-icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M4 6h10M4 11h10M4 16h6"/><path d="M18 18.5V6l3-1"/><circle cx="16" cy="18.5" r="2"/></svg>Create playlist</button>
        `
      : kind === 'compatibility-mode'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel-compatibility">Cancelar</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="apply-compatibility">${this.pendingCompatibilityMode ? 'Aplicar' : 'Sim'}</button>
        `
      : kind === 'compatibility-preset-learn-blocked'
        ? `<button class="player-modal__confirm-button" type="button" data-modal-action="dismiss-compatibility-preset-block">OK</button>`
      : kind === 'library-terms'
        ? `<button class="player-modal__confirm-button" type="button" data-modal-action="accept-library-terms">Aceitar os termos</button>`
      : kind === 'library-blocked'
        ? `<button class="player-modal__confirm-button" type="button" data-modal-action="dismiss-library-blocked">OK</button>`
      : kind === 'backup-download'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="skip-backup-download">Agora não</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="download-backup-sounds">Baixar timbres</button>
        `
      : kind === 'sound-download' || kind === 'performance-download'
        ? `<button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>`
      : kind === 'module-power-learn-choice' || kind === 'module-solo-learn-menu'
        ? `<button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>`
      : kind === 'cc-learn'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>
          <button class="player-modal__clean-button" type="button" data-modal-action="open-cc-clear">Clean</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="confirm-cc-learn"${
            this.pendingCcController === null ? ' disabled' : ''
          }>OK</button>
        `
      // BronzeNativeSynthPresetEditor: Cancelar (cinza) e OK (verde), sem Learn CC.
      : kind === 'synth-preset-name'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Cancelar</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="confirm">OK</button>
        `
      : kind === 'module-favorite-save'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Cancelar</button>
          <button class="player-modal__back-button" type="button" data-modal-action="favorite-copy-settings">Copiar ajustes</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="save-module-favorite" ${moduleState?.timbreId || hasVocoder(moduleState?.settings) ? '' : 'disabled'}>Salvar</button>
        `
      : kind === 'module-config-copy-confirm'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Cancelar</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="confirm-module-config-copy">Copiar</button>
        `
      : kind === 'cc-clear-confirm'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel-cc-clear">Cancelar</button>
          <button class="player-modal__confirm-button is-danger" type="button" data-modal-action="confirm-cc-clear">Limpar</button>
        `
      // Bronze B3: como o BronzeNativeModal do Swift, o Voltar fica no topo e não há ON.
      : kind === 'module-organ'
        ? ''
      : kind === 'organ-map-keyboard'
        ? '<button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>'
      // Synth: ON/OFF do OSC aberto à esquerda e Reset Preset à direita (BronzeNativeSynthEditor).
      : kind === 'module-synth'
        ? `${this.synthOscillatorPowerMarkup(moduleState)}<button class="player-modal__reset-button" type="button" data-modal-action="reset-synth-preset">Reset Preset</button>`
      : kind === 'module-settings'
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>
          <button class="module-effect-power ${settingsPagePower ? 'is-on' : 'is-off'}" type="button"
            data-module-effect-power="${this.moduleConfigPage}"
            aria-pressed="${settingsPagePower === true}"${settingsPagePower === null ? ' hidden' : ''}>${
  settingsPagePower ? 'ON' : 'OFF'}</button>
          <button class="player-modal__reset-button" type="button"
            data-modal-action="reset-processor" data-reset-processor="${this.moduleConfigPage}">Reset</button>
        `
      : processorKind || patternKind
        ? `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>
          <button class="module-effect-power ${processorEnabled ? 'is-on' : 'is-off'}" type="button" data-module-effect-power="${processorKind ?? patternKind}" aria-pressed="${processorEnabled}">${processorEnabled ? 'ON' : 'OFF'}</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="confirm">OK</button>
        `
      : kind === 'library-unlock' ? ''
      : `
          <button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>
          <button class="player-modal__confirm-button" type="button" data-modal-action="confirm">OK</button>
        `;

    // Match the iPad's compact editors while leaving the instrument and library workspaces full size.
    const editorHeights: Partial<Record<ModalKind, number>> = {
      'cc-learn': this.pendingCcLearn && isContinuousCcTarget(this.pendingCcLearn) ? 480 : 310,
      'cc-clear-confirm': 230, metronome: 330, 'tempo-edit': 290, 'bank-name': 440,
      'preset-name': 540, 'effect-pad': this.activeEffectBank === '1' ? 360 : 460, 'effect-bank-name': 240, 'synth-preset-name': 368, 'organ-map-keyboard': 320,
      'module-polyphony': 270, 'module-power-learn-choice': 260,
      'module-solo-learn-menu': mobilePlayer || desktopPlayer ? 350 : moduleNumbers.length > 6 ? 340 : 320,
      'module-voice-mode': 300, 'compatibility-mode': 280, 'compatibility-preset-learn-blocked': 240,
      'module-config-copy-confirm': 250, 'module-favorite-save': 430, 'sound-download': 360, 'performance-download': 310,
      'backup-download': 310, 'glide-config': 330, 'library-terms': 330, 'library-blocked': 240,
    };
    if (mobilePlayer || desktopPlayer) {
      const height = editorHeights[kind];
      // No Mac o editor do banco é um .sheet: painel sobre o app escurecido.
      modal.dataset.presentation = desktopPlayer && (kind === 'bank-name' || kind === 'tempo-edit') ? 'sheet' : height ? 'card' : 'workspace';
      if (height) modal.style.setProperty('--editor-height', `${height}px`);
    }
    modal.innerHTML = `
      <div class="player-modal__surface">
        <header class="player-modal__header">
          <p class="player-modal__eyebrow"></p>
          <h2 id="${titleId}"></h2>
          ${kind === 'module-synth' ? '<button class="player-modal__back-button" type="button" data-modal-action="confirm">Voltar</button>' : ''}
          ${kind === 'module-organ' ? '<button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>' : ''}
          ${kind === 'tracks' ? '<span class="tracks-set-badge" data-tracks-set-badge aria-live="polite"></span>' : ''}
          ${(mobilePlayer || desktopPlayer) && (kind === 'bank-name' || kind === 'tempo-edit') ? '<button type="button" class="player-modal__back-button" data-modal-action="cancel">Voltar</button>' : ''}
          ${kind === 'sound-selection' ? `
            <span class="sound-library-total">
              <span data-sound-library-size>Total - ${formatSoundfontTotal(
                this.availableOfficialSounds.reduce(
                  (total, sound) => total + (sound.sf2ObjectKey ? sound.byteSize ?? 0 : 0),
                  0,
                ),
              )}</span>
              <b>${this.libraryTotalSounds} ${this.libraryTotalSounds === 1 ? 'timbre' : 'timbres'}</b>
            </span>
            ${(() => {
              const downloadable = this.availableOfficialSounds.filter((sound) => Boolean(sound.sf2ObjectKey));
              const done = downloadable.length > 0
                && downloadable.every((sound) => this.installedFixedSoundIds.has(sound.id));
              // Tudo já baixado: o mesmo botão vira "Apagar biblioteca" em vez
              // de ficar travado sem fazer mais nada.
              const split = this.libraryLayout !== 'bands';
              return `<span class="sound-library-actions">
              <button class="sound-library-view${split ? '' : ' is-bands'}" type="button" data-modal-action="toggle-library-layout"
                aria-label="${split ? 'View: categorias em coluna' : 'View: faixas'}">View</button>
              <button class="sound-library-download-all${done ? ' is-delete' : ''}" type="button" data-modal-action="${
                done ? 'delete-all-sounds' : 'download-all-sounds'
              }" aria-live="polite"${downloadable.length === 0 ? ' disabled' : ''
              }>${done ? 'Apagar biblioteca' : 'Baixar tudo'}</button></span>`;
            })()}
          ` : ''}
          ${processorKind ? `
            <button class="module-processor-reset-button" type="button" data-modal-action="reset-processor" data-reset-processor="${processorKind}">Reset</button>
          ` : ''}
          ${kind === 'user' ? `
            <button class="player-modal__logout-button player-modal__logout-button--top" type="button" data-action="logout">Sair</button>
          ` : ''}
          <p class="player-modal__description"></p>
        </header>

        <div class="player-modal__body">
          ${bodyMarkup}
        </div>

        <footer class="player-modal__actions">
          ${kind === 'app-settings' ? '<p class="app-settings-contact"><a href="https://www.privacidade.vshook.app/hook-keys/" aria-label="Política de privacidade">Privacidade</a></p>' : ''}
          ${(mobilePlayer || desktopPlayer) && (kind === 'bank-name' || kind === 'tempo-edit')
            ? '<button class="player-modal__confirm-button" type="button" data-modal-action="confirm">Salvar</button>'
            : (mobilePlayer && (kind === 'metronome' || kind === 'app-settings' || settingsDetail)) || (desktopPlayer && kind === 'metronome')
            ? '<button class="player-modal__back-button" type="button" data-modal-action="cancel">Voltar</button>' : footerMarkup}
        </footer>
        ${kind === 'module-synth' && !this.cellularLayout ? createEditorKeyboardMarkup('neon', true, `Teclado do ${SYNTH_NAME}`) : ''}
      </div>
    `;

    const eyebrow = requiredElement<HTMLElement>(modal, '.player-modal__eyebrow');
    const title = requiredElement<HTMLElement>(modal, `#${titleId}`);
    const description = requiredElement<HTMLElement>(modal, '.player-modal__description');
    if (modal.dataset.presentation === 'card' || modal.dataset.presentation === 'sheet') keepLastWordsTogether(modal);
    if (kind === 'module-settings') {
      eyebrow.textContent = '';
      title.textContent = moduleNumber === 8
        ? SYNTH_NAME
        : moduleNumber === 7 ? 'Bronze B3'
        : moduleSoundTitle(moduleState, 'Empty');
    } else if (kind === 'module-polyphony') {
      eyebrow.textContent = moduleSoundTitle(moduleState, 'Timbre');
      title.textContent = 'Polifonia';
    } else if (kind === 'module-velocity') {
      eyebrow.textContent = moduleSoundTitle(moduleState, 'Timbre');
      title.textContent = 'Velocity';
    } else if (kind === 'module-amp-curve') {
      eyebrow.textContent = moduleSoundTitle(moduleState, 'Timbre');
      title.textContent = 'Amp';
    } else if (kind === 'glide-config') {
      eyebrow.textContent = moduleNumber === 8 ? SYNTH_NAME : `Módulo ${moduleDisplayName(moduleNumber ?? 0).padStart(2, '0')}`;
      title.textContent = 'Glide · Velocity';
    } else if (kind === 'module-voice-mode') {
      eyebrow.textContent = moduleNumber === 8 ? SYNTH_NAME : `Módulo ${moduleDisplayName(moduleNumber ?? 0).padStart(2, '0')}`;
      title.textContent = 'Mono · Legato';
    } else if (kind === 'module-filter-velocity') {
      eyebrow.textContent = 'Cutoff';
      title.textContent = 'Velocity do filtro';
    } else if (kind === 'module-env-filter') {
      eyebrow.textContent = 'Cutoff';
      title.textContent = 'Env-Filter';
    } else if (kind === 'module-arpeggiator') {
      eyebrow.textContent = `Módulo ${moduleDisplayName(moduleNumber ?? 0).padStart(2, '0')}`;
      title.textContent = 'Arpeggiator';
    } else if (kind === 'module-trance-gate') {
      eyebrow.textContent = `Módulo ${moduleDisplayName(moduleNumber ?? 0).padStart(2, '0')}`;
      title.textContent = 'Pulse';
    } else if (kind === 'module-synth') {
      title.textContent = SYNTH_NAME;
    } else if (kind === 'organ-map-keyboard') {
      eyebrow.textContent = 'Bronze B3';
      title.textContent = 'Map Keyboard';
    } else if (kind === 'synth-preset-name') {
      eyebrow.textContent = SYNTH_NAME;
      title.textContent = `${SYNTH_NAME} · Preset ${moduleNumber ?? ''}`;
    } else if (kind === 'module-eq') {
      eyebrow.textContent = moduleSoundTitle(moduleState, 'Timbre');
      title.textContent = 'EQ';
    } else if (kind === 'module-compressor' || kind === 'module-reverb' || kind === 'module-delay' || kind === 'module-rotary' || kind === 'module-chorus' || kind === 'module-wah' || kind === 'module-phaser' || kind === 'module-amp' || kind === 'module-lofi') {
      eyebrow.textContent = moduleSoundTitle(moduleState, 'Timbre');
      title.textContent = kind === 'module-compressor'
        ? 'Compressor'
        : kind === 'module-reverb' ? 'Reverb'
          : kind === 'module-rotary' ? 'Rotary Speaker'
            : kind === 'module-chorus' ? 'Chorus'
              : kind === 'module-wah' ? 'Wah'
              : kind === 'module-phaser' ? 'Phaser'
              : kind === 'module-amp' ? 'Amp'
              : kind === 'module-lofi' ? 'Vibes' : 'Delay';
    } else if (kind === 'module-organ') {
      eyebrow.textContent = `Módulo ${moduleDisplayName(moduleNumber ?? 0).padStart(2, '0')}`;
      title.textContent = 'Organ · Bronze B3';
    } else if (kind === 'sound-selection') {
      eyebrow.textContent = `Módulo ${moduleDisplayName(moduleNumber ?? 0).padStart(2, '0')}`;
      title.textContent = 'Biblioteca';
    } else if (kind === 'library-unlock') {
      title.textContent = 'Desbloquear biblioteca';
    } else if (kind === 'sound-download') {
      eyebrow.textContent = 'Biblioteca';
      title.textContent = this.installedFixedSoundIds.has(this.selectedCatalogSoundId ?? '')
        ? 'Timbre instalado' : 'Baixar timbre';
    } else if (kind === 'performance-download') {
      eyebrow.textContent = this.selectedPerformanceAsset?.kind === 'pad' ? 'Pads' : 'Efeitos';
      title.textContent = 'Baixar som';
    } else if (kind === 'backup-download') {
      eyebrow.textContent = 'Backup restaurado';
      title.textContent = 'Baixar timbres usados?';
    } else if (kind === 'about') {
      eyebrow.textContent = 'Version 2.0.0';
      title.textContent = 'ReiVs';
      description.textContent = 'Copyright 2026';
    } else if (kind === 'app-settings') {
      eyebrow.textContent = 'Bronze Keys';
      title.textContent = 'Settings';
    } else if (kind === 'module-view') {
      eyebrow.textContent = 'Settings';
      title.textContent = 'View';
    } else if (kind === 'appearance-background' || kind === 'appearance-fader' || kind === 'appearance-modules') {
      eyebrow.textContent = 'Settings';
      title.textContent = appearanceTitle(appearanceTarget(kind));
    } else if (kind === 'app-settings-record') {
      eyebrow.textContent = 'Settings';
      title.textContent = 'Config Rec';
    } else if (kind === 'app-settings-midi') {
      eyebrow.textContent = 'Settings';
      title.textContent = 'Dispositivos MIDI';
    } else if (kind === 'app-settings-audio') {
      eyebrow.textContent = 'Settings';
      title.textContent = 'Dispositivo de áudio';
    } else if (kind === 'keyboard-settings') {
      eyebrow.textContent = 'Keyboard';
      title.textContent = 'Configurar teclado';
    } else if (kind === 'password-reset') {
      eyebrow.textContent = 'Conta';
      title.textContent = 'Redefinir senha';
    } else if (kind === 'user') {
      eyebrow.textContent = 'Bronze Keys';
      title.textContent = 'Usuário';
    } else if (kind === 'user-name') {
      eyebrow.textContent = 'Perfil';
      title.textContent = 'Editar nome';
    } else if (kind === 'tracks') {
      eyebrow.textContent = 'Bronze Keys';
      title.textContent = 'Playlist';
    } else if (kind === 'output-volume') {
      eyebrow.textContent = 'Bronze Keys';
      title.textContent = 'Volume';
    } else if (kind === 'effect-pad') {
      eyebrow.textContent = `FX ${this.activeEffectBank} · Pad ${(moduleNumber ?? 0).toString().padStart(2, '0')}`;
      // Mesmo título do BronzeNativeFXEditor: "Church · Efeito 1".
      title.textContent = `${this.effectBankNames.get(this.activeEffectBank) ?? `FX ${this.activeEffectBank}`} · Efeito ${moduleNumber ?? 0}`;
    } else if (kind === 'bank-name' && this.pendingBankEdit) {
      eyebrow.textContent = `Banco ${this.pendingBankEdit}`;
      title.textContent = mobilePlayer || desktopPlayer ? `Banco ${this.bankStates.get(this.pendingBankEdit)?.name || this.pendingBankEdit}` : 'Nome do banco';
    } else if (kind === 'effect-bank-name' && this.pendingEffectBankEdit) {
      eyebrow.textContent = `FX ${this.pendingEffectBankEdit}`;
      title.textContent = 'Nome do FX';
    } else if (kind === 'bank-advanced' && this.pendingBankEdit) {
      eyebrow.textContent = `Banco ${this.pendingBankEdit}`;
      title.textContent = 'Advanced';
    } else if (kind === 'module-power-learn-choice') {
      eyebrow.textContent = `Módulo ${moduleDisplayName(moduleNumber ?? 0).padStart(2, '0')}`;
      title.textContent = 'Escolher mapeamento';
    } else if (kind === 'module-solo-learn-menu') {
      eyebrow.textContent = 'MIDI';
      title.textContent = 'SOLO dos módulos';
    } else if (kind === 'cc-learn' && this.pendingCcLearn) {
      eyebrow.textContent = ccLearnTargetLabel(this.pendingCcLearn);
      const presetLearn = this.pendingCcLearn.kind === 'preset';
      title.textContent = mobilePlayer || desktopPlayer ? ccLearnDialogTitle(this.pendingCcLearn) : isPadNoteTarget(this.pendingCcLearn) ? 'Learn Note · CH 10'
        : presetLearn && this.compatibilityMode === 3 ? 'Learn Note' : presetLearn && this.compatibilityMode === 2 ? 'Learn PC' : 'Learn CC';
    } else if (kind === 'cc-clear-confirm' && this.pendingCcClear) {
      eyebrow.textContent = ccLearnTargetLabel(this.pendingCcClear);
      title.textContent = mobilePlayer ? 'Limpar mapeamento?' : 'Clean CC';
    } else if (kind === 'metronome') {
      eyebrow.textContent = `${this.metronome.getBpm()} BPM`;
      title.textContent = 'Metrônomo';
    } else if (kind === 'tempo-edit') {
      eyebrow.textContent = 'Tap Tempo';
      title.textContent = mobilePlayer || desktopPlayer ? 'BPM' : 'Definir tempo';
    } else if (kind === 'module-favorite-save') {
      eyebrow.textContent = 'Settings · Favorites';
      title.textContent = 'Salvar favorito';
    } else if (kind === 'module-config-copy-confirm') {
      eyebrow.textContent = 'Settings · Copy';
      title.textContent = 'Confirmar cópia';
    } else if (kind === 'compatibility-mode') {
      eyebrow.textContent = 'Bronze Keys';
      title.textContent = this.pendingCompatibilityMode ? 'Modo compatibilidade' : 'Confirmar alteração';
    } else if (kind === 'compatibility-preset-learn-blocked') {
      eyebrow.textContent = 'Modo compatibilidade';
      title.textContent = 'Learn CC bloqueado';
    } else if (kind === 'library-terms' || kind === 'library-blocked') {
      eyebrow.textContent = 'Biblioteca';
      title.textContent = kind === 'library-terms' ? 'Termos de uso' : 'Acesso bloqueado';
    } else if (kind === 'preset-name') {
      // Mesmo título do BronzeNativePresetEditor.
      eyebrow.textContent = `Banco ${this.activeBank} · Preset ${(moduleNumber ?? 0).toString().padStart(2, '0')}`;
      title.textContent = `Preset ${moduleNumber ?? 0} · Banco ${this.activeBank}`;
    } else {
      eyebrow.textContent = `Banco ${this.activeBank} · Preset ${(moduleNumber ?? 0).toString().padStart(2, '0')}`;
      title.textContent = 'Nome do preset';
    }

    // Cada página do Config é o mesmo editor que antes abria numa janela: os
    // controles continuam sendo roteados como se aquela janela estivesse aberta,
    // enquanto o topo e o rodapé do painel seguem respondendo como Config.
    const pageKind = (): ModalKind => kind !== 'module-settings' || this.moduleConfigPage === 'envelope' || this.moduleConfigPage === 'general' || this.moduleConfigPage === 'config'
      ? kind
      : `module-${this.moduleConfigPage}` as ModalKind;

    modal.addEventListener('click', (event) => {
      const target = event.target;
      const modulePowerLearnButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-modal-action="learn-module-power"]') : null;
      const moduleSoloLearnButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-modal-action="learn-module-solo"]') : null;
      if (kind === 'module-solo-learn-menu' && moduleSoloLearnButton) {
        const soloModule = Number.parseInt(moduleSoloLearnButton.dataset.module ?? '', 10);
        if (!moduleNumbers.includes(soloModule)) return;
        this.closeModal();
        this.openCcLearn({ kind: 'module-solo', moduleNumber: soloModule }, moduleSoloLearnButton);
        return;
      }
      if (kind === 'module-power-learn-choice' && moduleNumber !== null && modulePowerLearnButton) {
        const choice = modulePowerLearnButton.dataset.moduleLearnChoice;
        const learnTarget: CcLearnTarget | null = choice === 'power'
          ? { kind: 'module-power', moduleNumber }
          : choice === 'solo' ? { kind: 'module-solo', moduleNumber } : null;
        if (!learnTarget) return;
        this.closeModal();
        this.openCcLearn(learnTarget, modulePowerLearnButton);
        return;
      }
      const bankAdvanced = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-modal-action="open-bank-advanced"]') : null;
      if (kind === 'bank-name' && bankAdvanced && this.pendingBankEdit) {
        const choices = modal.querySelector<HTMLElement>('[data-bank-modes]');
        if (choices) {
          choices.hidden = !choices.hidden;
          bankAdvanced.setAttribute('aria-expanded', String(!choices.hidden));
          return;
        }
        this.commitBankName(modal);
        this.openChildModal('bank-advanced', null, bankAdvanced);
        return;
      }
      const bankModeButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-bank-fader-mode]') : null;
      if ((kind === 'bank-advanced' || kind === 'bank-name') && bankModeButton && this.pendingBankEdit) {
        const mode = bankModeButton.dataset.bankFaderMode;
        if (isFaderBehaviorMode(mode)) {
          this.setBankFaderMode(this.pendingBankEdit, mode, modal);
        }
        return;
      }
      // Celular: Limite Velocity abre/fecha o cartão flutuante com o fader.
      if (kind === 'module-settings' && target instanceof Element) {
        const velocityCard = target.closest<HTMLElement>('[data-module-velocity-limit-card]');
        if (velocityCard && target.closest('[data-velocity-limit-open]')) {
          velocityCard.classList.add('is-open');
          return;
        }
        if (velocityCard && target.closest('[data-velocity-limit-close]')) {
          velocityCard.classList.remove('is-open');
          return;
        }
      }
      // Troca de página do Config.
      if (kind === 'module-settings' && moduleNumber !== null && target instanceof Element) {
        if (target.closest('[data-module-config-back]')) {
          const back = this.moduleConfigReturnPages.get(moduleNumber);
          const performance = this.modulePerformanceBeforeConfig;
          this.modulePerformanceBeforeConfig = null;
          this.selectModuleSettingsPage(modal, moduleNumber, back && back !== 'config' ? back : 'envelope');
          if (performance) this.showModulePerformancePage(modal, moduleNumber, performance);
          return;
        }
        // Páginas de performance: Voltar volta para a página inicial (Envelope/Geral), como no Mac.
        if (this.modulePerformanceSection && target.closest('.player-modal__actions [data-modal-action="cancel"]')) {
          this.closeModulePerformancePage(modal, moduleNumber);
          return;
        }
        if (this.modulePerformanceSection && target.closest('[data-studio-performance]')
            && this.handleModulePerformanceClick(modal, moduleNumber, target)) {
          return;
        }
        if (this.handleVocoderClick(modal, moduleNumber, target)) return;
        const pageButton = target.closest<HTMLButtonElement>('[data-module-settings-page]');
        const page = pageButton?.dataset.moduleSettingsPage;
        if (pageButton && isModuleSettingsPage(page)) {
          this.selectModuleSettingsPage(modal, moduleNumber, page);
          return;
        }
      }
      if ((kind === 'module-settings' || kind === 'module-synth' || kind === 'module-voice-mode')
          && moduleNumber !== null && target instanceof Element) {
        const rePedalButton = kind === 'module-settings' ? target.closest<HTMLButtonElement>('[data-module-repedal]') : null;
        if (rePedalButton) {
          const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
          if (!moduleState) return;
          toggleRePedaling(moduleState.settings);
          this.renderModuleNoiseButtons(modal, moduleNumber);
          this.markPlayerStateChanged();
          this.scheduleNativeEngineSync();
          return;
        }
        const noiseButton = kind === 'module-settings' ? target.closest<HTMLButtonElement>('[data-module-noise]') : null;
        const noiseKind = noiseButton?.dataset.moduleNoise;
        if (noiseButton && isModuleNoiseKind(noiseKind)) {
          if (this.suppressNextNoiseClick === noiseButton) {
            this.suppressNextNoiseClick = null;
            return;
          }
          const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
          if (!moduleState || noiseButton.disabled) return;
          toggleModuleNoise(moduleState.settings, noiseKind);
          this.renderModuleNoiseButtons(modal, moduleNumber);
          this.markPlayerStateChanged();
          this.scheduleNativeEngineSync();
          return;
        }
        const noSens = target.closest<HTMLButtonElement>('[data-glide-no-sens]');
        if (noSens) {
          this.updateGlideSettings(moduleNumber, (settings) => {
            settings.noVelocitySensitivity = !readNoVelocitySensitivity(settings, moduleNumber === 8 ? 'synth' : 'module');
          });
          this.renderGlideCard(modal, moduleNumber);
          return;
        }
        const glideSync = target.closest<HTMLButtonElement>('[data-glide-sync]');
        if (glideSync) {
          this.toggleGlideSync(modal, moduleNumber);
          return;
        }
        if (target.closest('[data-glide-mode]')) {
          this.updateGlideSettings(moduleNumber, (settings) => {
            const nextMode = readGlideMode(settings) === 'portamento' ? 'auto' : 'portamento';
            settings.glideMode = nextMode;
            // Porta e Mono andam sempre juntos, nos dois sentidos: Porta liga
            // o Mono, Auto devolve pro Poly.
            settings.voiceMode = nextMode === 'portamento' ? 'mono' : 'poly';
          });
          this.renderGlideCard(modal, moduleNumber);
          this.syncVoiceModeFromGlideMode(modal, moduleNumber);
          return;
        }
        const glideConfig = target.closest<HTMLButtonElement>('[data-glide-config]');
        if (glideConfig) {
          if (desktopPlayer && kind === 'module-settings') this.showModulePerformancePage(modal, moduleNumber, 'glide');
          else this.openChildModal('glide-config', moduleNumber, glideConfig);
          return;
        }
        const legatoButton = target.closest<HTMLButtonElement>('[data-voice-mode-legato]');
        if (legatoButton) {
          this.updateGlideSettings(moduleNumber, (settings) => {
            settings.legato = !readLegato(settings);
          });
          this.renderGlideCard(modal, moduleNumber);
          this.markPlayerStateChanged();
          return;
        }
      }
      if (kind === 'module-settings' && moduleNumber !== null && target instanceof Element) {
        const modulationModeButton = target.closest<HTMLButtonElement>('[data-module-modulation-mode]');
        if (modulationModeButton) {
          if (this.suppressNextModuleModulationClick === modulationModeButton) {
            this.suppressNextModuleModulationClick = null;
            event.preventDefault();
            event.stopPropagation();
            return;
          }
          const mode = modulationModeButton.dataset.moduleModulationMode;
          if (mode === 'user' || mode === 'rotary' || mode === 'lfo' || mode === 'tremolo' || mode === 'pan') {
            const nextMode = moduleNumber === 7 && mode === 'rotary'
              && readModuleModulationMode(this.getActivePresetState()?.modules[6]?.settings ?? {}) === 'rotary'
              ? 'user' : mode;
            this.selectModuleModulationMode(modal, moduleNumber, nextMode);
          }
          return;
        }
      }
      if (target instanceof Element && this.suppressNextCcControlClick?.contains(target)) {
        this.suppressNextCcControlClick = null;
        event.stopPropagation();
        return;
      }
      const rotaryToggleButton = kind === 'module-settings' && moduleNumber === 7 && target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-rotary-toggle]') : null;
      if (rotaryToggleButton) {
        this.toggleModuleRotarySpeed(modal);
        return;
      }
      const aboutTracksButton = kind === 'about' && target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-about-action="open-tracks"]')
        : null;
      if (aboutTracksButton) {
        const brand = this.root.querySelector<HTMLElement>('[data-action="open-about"]') ?? aboutTracksButton;
        this.openModal('tracks', null, brand);
        return;
      }
      const customSelectOption = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-app-select-value]')
        : null;
      if (customSelectOption) {
        const customSelect = customSelectOption.closest<HTMLElement>('.app-select');
        const select = customSelect?.parentElement?.querySelector<HTMLSelectElement>(APP_SELECT_QUERY);
        if (select && !customSelectOption.disabled) {
          select.value = customSelectOption.dataset.appSelectValue ?? '';
          this.syncAppSelect(select);
          select.dispatchEvent(new Event('change', { bubbles: true }));
        }
        this.closeAppSelectMenus(modal);
        return;
      }
      const customSelectToggle = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-app-select-toggle]')
        : null;
      if (customSelectToggle) {
        const customSelect = customSelectToggle.closest<HTMLElement>('.app-select');
        const menu = customSelect?.querySelector<HTMLElement>('.app-select__menu');
        const opening = menu?.hidden ?? false;
        this.closeAppSelectMenus(modal);
        if (menu && opening) {
          menu.hidden = false;
          customSelectToggle.setAttribute('aria-expanded', 'true');
        }
        return;
      }
      this.closeAppSelectMenus(modal);
      const viewButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-setting-view]')
        : null;
      if (kind === 'app-settings' && viewButton) {
        const view = viewButton.dataset.settingView;
        if (view === 'keyboard' && this.suppressNextKeyboardViewClick) {
          this.suppressNextKeyboardViewClick = false;
          return;
        }
        if (view === 'presets' || view === 'keyboard') {
          this.selectBottomView(view, modal);
        }
        return;
      }
      const desktopKeyboardButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-desktop-keyboard-midi-slot]')
        : null;
      if (kind === 'app-settings' && desktopKeyboardButton) {
        const slot = Number(desktopKeyboardButton.dataset.desktopKeyboardMidiSlot);
        if (slot === 1 || slot === 2 || slot === 3) {
          this.keyboardMidiSlot = slot;
          this.syncKeyboardExpressionInput();
          for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-desktop-keyboard-midi-slot]')) {
            const selected = Number(button.dataset.desktopKeyboardMidiSlot) === slot;
            button.classList.toggle('is-selected', selected);
            button.setAttribute('aria-pressed', String(selected));
          }
          this.markPlayerStateChanged();
        }
        return;
      }
      const bluetoothButton = target instanceof Element ? target.closest<HTMLButtonElement>('[data-bluetooth-midi]') : null;
      if (kind === 'app-settings-midi' && bluetoothButton) {
        bluetoothButton.disabled = true;
        const status = modal.querySelector<HTMLElement>('[data-bluetooth-status]');
        if (status) status.textContent = '';
        void hookKeysNative.discoverBluetoothMidi()
          .then(() => this.midiInput.requestAccess())
          .catch((error: unknown) => { if (status) status.textContent = error instanceof Error ? error.message : 'Falha ao conectar MIDI Bluetooth.'; })
          .finally(() => { bluetoothButton.disabled = false; });
        return;
      }
      const settingsPageButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-settings-page]')
        : null;
      if (kind === 'app-settings' && settingsPageButton) {
        const page = settingsPageButton.dataset.settingsPage;
        if (page === 'midi') this.openChildModal('app-settings-midi', null, settingsPageButton);
        if (page === 'audio') this.openChildModal('app-settings-audio', null, settingsPageButton);
        if (page === 'library' && !this.libraryUnlock.unlocked) this.openChildModal('library-unlock', null, settingsPageButton);
        if (page === 'background') this.openChildModal('appearance-background', null, settingsPageButton);
        if (page === 'fader') this.openChildModal('appearance-fader', null, settingsPageButton);
        if (page === 'modules') this.openChildModal('appearance-modules', null, settingsPageButton);
        if (page === 'view') this.openChildModal('module-view', null, settingsPageButton);
        if (page === 'record') this.openChildModal('app-settings-record', null, settingsPageButton);
        return;
      }
      const appearanceButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-appearance-color]')
        : null;
      if ((kind === 'appearance-background' || kind === 'appearance-fader' || kind === 'appearance-modules') && appearanceButton) {
        this.chooseAppearanceColor(modal, appearanceTarget(kind), appearanceButton.dataset.appearanceColor ?? '');
        return;
      }
      const keyboardMidiButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-keyboard-midi-slot]')
        : null;
      if (kind === 'keyboard-settings' && keyboardMidiButton) {
        const slot = Number(keyboardMidiButton.dataset.keyboardMidiSlot);
        if (slot === 1 || slot === 2 || slot === 3) this.selectKeyboardMidiSlot(modal, slot);
        return;
      }
      const keyboardStyleButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-keyboard-style]')
        : null;
      if ((kind === 'keyboard-settings' || kind === 'app-settings') && keyboardStyleButton) {
        const style = keyboardStyleButton.dataset.keyboardStyle;
        if (style === 'standard' || style === 'black' || style === 'hook') {
          this.selectKeyboardStyle(modal, style);
        }
        return;
      }
      const moduleSettingAction = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-module-setting-action]')?.dataset.moduleSettingAction
        : null;
      if (kind === 'module-settings' && moduleSettingAction === 'open-eq' && moduleNumber !== null) {
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('button[data-module-setting-action="open-eq"]')
          : null;
        if (button) this.openChildModal('module-eq', moduleNumber, button);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null && moduleSettingAction) {
        if (moduleSettingAction === 'reset-module') {
          this.showModuleResetConfirmation(modal, moduleNumber);
          return;
        }
        if (moduleSettingAction === 'toggle-voice-mode' && moduleNumber >= 1 && moduleNumber !== 8) {
          // O toque longo já abriu o Legato/Portamento; o clique que vem
          // junto não deve alternar Mono/Poly por cima.
          if (this.suppressNextVoiceModeClick) {
            this.suppressNextVoiceModeClick = false;
            return;
          }
          const button = target instanceof Element
            ? target.closest<HTMLButtonElement>('button[data-module-setting-action="toggle-voice-mode"]')
            : null;
          if (button) this.toggleModuleVoiceMode(modal, button, moduleNumber);
          return;
        }
        // Desktop: Velocity e Amp abrem dentro do Config, no lugar da página (como no Mac).
        if (desktopPlayer && (moduleSettingAction === 'open-velocity' || moduleSettingAction === 'open-amp')) {
          this.showModulePerformancePage(modal, moduleNumber, moduleSettingAction === 'open-velocity' ? 'velocity' : 'amp');
          return;
        }
        const childKind = moduleSettingAction === 'open-compressor'
          ? 'module-compressor'
          : moduleSettingAction === 'open-arpeggiator'
            ? 'module-arpeggiator'
            : moduleSettingAction === 'open-trance-gate'
              ? 'module-trance-gate'
          : moduleSettingAction === 'open-synth'
            ? 'module-synth'
          : moduleSettingAction === 'open-rotary' && moduleNumber === 7
            ? 'module-rotary'
          : moduleSettingAction === 'open-chorus'
            ? 'module-chorus'
          : moduleSettingAction === 'open-reverb'
            ? 'module-reverb'
            : moduleSettingAction === 'open-delay' ? 'module-delay'
              : moduleSettingAction === 'open-polyphony' ? 'module-polyphony'
                : moduleSettingAction === 'open-velocity' ? 'module-velocity'
                : moduleSettingAction === 'open-amp' ? 'module-amp-curve'
                  : moduleSettingAction === 'open-filter-velocity' ? 'module-filter-velocity' : null;
        const button = childKind && target instanceof Element
          ? target.closest<HTMLButtonElement>('button[data-module-setting-action]')
          : null;
        if (childKind && button) this.openChildModal(childKind, moduleNumber, button);
        if (childKind) return;
      }
      if (kind === 'module-synth' && moduleNumber === 8) {
        const pageButton = target instanceof Element ? target.closest<HTMLButtonElement>('[data-synth-page]') : null;
        if (pageButton) {
          const page = Number(pageButton.dataset.synthPage);
          const editor = pageButton.closest<HTMLElement>('[data-synth-editor]');
          if (editor && selectSynthPage(editor, page)) {
            this.synthPage = page;
            this.renderSynthOscillatorPower(modal);
          }
          return;
        }
        const oscillatorPower = target instanceof Element ? target.closest<HTMLButtonElement>('[data-synth-oscillator-power]') : null;
        if (oscillatorPower) {
          this.toggleSynthOscillator(modal);
          return;
        }
        const glideAuto = target instanceof Element ? target.closest<HTMLButtonElement>('[data-synth-glide-auto]') : null;
        if (glideAuto) {
          this.toggleSynthGlideAuto(glideAuto);
          return;
        }
        const voiceModeButton = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-synth-voice-mode]')
          : null;
        if (voiceModeButton) {
          this.toggleSynthMode(modal, voiceModeButton);
          return;
        }
        const presetButton = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-synth-preset]')
          : null;
        const synthPreset = Number(presetButton?.dataset.synthPreset);
        if (presetButton && Number.isInteger(synthPreset)) {
          if (this.suppressNextSynthPresetClick === synthPreset) {
            this.suppressNextSynthPresetClick = 0;
            return;
          }
          this.loadSynthPreset(modal, synthPreset);
          return;
        }
      }
      if (pageKind() === 'module-arpeggiator' && moduleNumber !== null) {
        const modeButton = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-arpeggiator-mode]')
          : null;
        const mode = modeButton?.dataset.arpeggiatorMode;
        if (modeButton && isArpeggiatorModeValue(mode)) {
          this.selectArpeggiatorMode(modal, moduleNumber, mode);
          return;
        }
        if (target instanceof Element && target.closest('[data-arpeggiator-free-rate]')) {
          this.hideStudioContextMenu();
          this.setArpeggiatorSync(moduleNumber, false);
          return;
        }
        if (target instanceof Element && target.closest('[data-arpeggiator-sync]')) {
          this.setArpeggiatorSync(moduleNumber, true);
          return;
        }
        const divisionButton = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-arpeggiator-division]')
          : null;
        const division = divisionButton?.dataset.arpeggiatorDivision;
        if (divisionButton && this.suppressNextArpeggiatorDivisionClick) {
          this.suppressNextArpeggiatorDivisionClick = false;
          return;
        }
        if (divisionButton && isArpeggiatorDivisionValue(division)) {
          this.selectArpeggiatorDivision(modal, moduleNumber, division);
          return;
        }
        const octavesButton = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-arpeggiator-octaves]')
          : null;
        if (octavesButton) {
          this.selectArpeggiatorOctaves(modal, moduleNumber, Number(octavesButton.dataset.arpeggiatorOctaves));
          return;
        }
      }
      if (pageKind() === 'module-trance-gate' && moduleNumber !== null) {
        const gateStep = target instanceof Element ? target.closest<HTMLButtonElement>('[data-trance-gate-step]') : null;
        if (gateStep) { this.toggleTranceGateStep(gateStep, moduleNumber); return; }
        const gateDivision = target instanceof Element ? target.closest<HTMLButtonElement>('[data-trance-gate-division]') : null;
        if (gateDivision) { this.setTranceGateOption(modal, moduleNumber, 'division', gateDivision.dataset.tranceGateDivision ?? ''); return; }
        if (target instanceof Element && target.closest('[data-trance-gate-sync]')) {
          this.toggleTranceGateSync(modal, moduleNumber);
          return;
        }
        const gateLength = target instanceof Element ? target.closest<HTMLButtonElement>('[data-trance-gate-length]') : null;
        if (gateLength) { this.setTranceGateOption(modal, moduleNumber, 'length', gateLength.dataset.tranceGateLength ?? ''); return; }
      }
      if (kind === 'glide-config' && moduleNumber !== null && target instanceof Element) {
        const power = target.closest('[data-glide-velocity-power]');
        const invert = target.closest('[data-glide-velocity-invert]');
        if (power || invert) {
          this.updateGlideVelocity(modal, moduleNumber, (settings) => {
            if (power) settings.glideVelocityEnabled = !readGlideVelocity(settings).enabled;
            else settings.glideVelocityInverted = !readGlideVelocity(settings).inverted;
          });
          return;
        }
      }
      const velocityModeButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-velocity-mode-option]')
        : null;
      if ((kind === 'module-velocity' || kind === 'module-filter-velocity' || kind === 'module-amp-curve') && moduleNumber !== null && velocityModeButton) {
        const mode = velocityModeButton.dataset.velocityModeOption;
        if (isVelocityCurveMode(mode)) this.selectModuleVelocityMode(
          modal, moduleNumber, mode,
          curveSettingKey(kind),
        );
        return;
      }
      const effectPowerButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-effect-power]')
        : null;
      if (
        moduleNumber !== null
        && (pageKind() === 'module-eq' || pageKind() === 'module-compressor' || pageKind() === 'module-reverb' || pageKind() === 'module-delay' || pageKind() === 'module-rotary' || pageKind() === 'module-chorus' || pageKind() === 'module-wah' || pageKind() === 'module-phaser' || pageKind() === 'module-amp' || pageKind() === 'module-lofi' || pageKind() === 'module-arpeggiator' || pageKind() === 'module-trance-gate' || pageKind() === 'module-env-filter' || kind === 'module-organ')
        && effectPowerButton
      ) {
        this.toggleModuleEffectPower(effectPowerButton, moduleNumber);
        return;
      }
      const autoFaderButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-arpeggiator-auto-fader]') : null;
      if (pageKind() === 'module-arpeggiator' && moduleNumber !== null && autoFaderButton) {
        this.selectArpeggiatorAutoFader(modal, moduleNumber, autoFaderButton.dataset.arpeggiatorAutoFader ?? '');
        return;
      }
      const reverbSpaceButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-reverb-space]') : null;
      if (pageKind() === 'module-reverb' && moduleNumber !== null && reverbSpaceButton) {
        this.selectReverbSpace(modal, moduleNumber, reverbSpaceButton.dataset.moduleReverbSpace);
        return;
      }
      const cutoffConfigTabButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-cutoff-config-tab]') : null;
      if ((kind === 'module-filter-velocity' || kind === 'module-env-filter') && moduleNumber !== null && cutoffConfigTabButton) {
        const targetKind = cutoffConfigTabButton.dataset.cutoffConfigTab === 'env-filter'
          ? 'module-env-filter' : 'module-filter-velocity';
        if (targetKind !== kind) this.openModal(targetKind, moduleNumber, cutoffConfigTabButton, true);
        return;
      }
      const cutoffFilterTypeButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-cutoff-filter-type]') : null;
      if (kind === 'module-env-filter' && moduleNumber !== null && cutoffFilterTypeButton) {
        this.selectCutoffFilterType(modal, moduleNumber, cutoffFilterTypeButton.dataset.cutoffFilterType);
        return;
      }
      const rotarySpeedButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-rotary-speed]') : null;
      if ((pageKind() === 'module-rotary' || kind === 'module-organ') && moduleNumber === 7 && rotarySpeedButton) {
        this.selectModuleRotarySpeed(modal, rotarySpeedButton);
        return;
      }
      const rotaryCabinetButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-rotary-cabinet]') : null;
      if (kind === 'module-organ' && moduleNumber === 7 && rotaryCabinetButton) {
        this.toggleModuleRotaryCabinet(rotaryCabinetButton);
        return;
      }
      const organManualTab = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-organ-manual-tab]') : null;
      if (kind === 'module-organ' && organManualTab) {
        this.showOrganManualDrawbars(modal, organManualTab.dataset.organManualTab === 'lower');
        return;
      }
      const vibesVinylButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-vibes-vinyl]') : null;
      if (pageKind() === 'module-lofi' && moduleNumber !== null && vibesVinylButton) {
        this.toggleModuleVibesVinyl(vibesVinylButton, moduleNumber);
        return;
      }
      const delayDivisionButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-delay-division]')
        : null;
      if (pageKind() === 'module-delay' && moduleNumber !== null && delayDivisionButton) {
        this.selectModuleDelayDivision(modal, delayDivisionButton, moduleNumber);
        return;
      }
      const delaySyncButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-delay-sync]')
        : null;
      if (pageKind() === 'module-delay' && moduleNumber !== null && delaySyncButton) {
        this.toggleModuleDelaySync(modal, delaySyncButton, moduleNumber);
        return;
      }
      const eqTypeButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-module-eq-type]')
        : null;
      if (pageKind() === 'module-eq' && moduleNumber !== null && eqTypeButton) {
        this.handleModuleEqTypeButton(eqTypeButton, moduleNumber);
        return;
      }
      const effectColorButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-effect-color-index]')
        : null;
      if (kind === 'effect-pad' && effectColorButton) {
        this.selectEffectPadColor(modal, effectColorButton);
        return;
      }
      const presetColorButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-preset-color-index]')
        : null;
      if (kind === 'preset-name' && presetColorButton) {
        this.selectPresetColor(modal, presetColorButton);
        return;
      }
      const effectModeButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-effect-mode]')
        : null;
      if (kind === 'effect-pad' && effectModeButton) {
        this.selectEffectMode(modal, effectModeButton);
        return;
      }
      const effectGateButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-effect-gate-release]')
        : null;
      if (kind === 'effect-pad' && effectGateButton) {
        this.selectEffectGateRelease(modal, effectGateButton);
        return;
      }
      const metronomeSoundButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-metronome-sound]')
        : null;
      if (kind === 'metronome' && metronomeSoundButton) {
        const sound = Number(metronomeSoundButton.dataset.metronomeSound);
        if (sound === 1 || sound === 2 || sound === 3 || sound === 4 || sound === 5) {
          this.metronome.setClickSound(sound);
          for (const option of modal.querySelectorAll<HTMLButtonElement>('[data-metronome-sound]')) {
            option.classList.toggle('is-selected', option === metronomeSoundButton);
          }
          this.markPlayerStateChanged();
        }
        return;
      }
      const userSoundfontRemoveChoice = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-user-sf2-remove-choice]')
        : null;
      if (kind === 'sound-selection' && userSoundfontRemoveChoice) {
        const confirmation = userSoundfontRemoveChoice.closest<HTMLElement>('[data-user-sf2-remove-confirmation]');
        if (userSoundfontRemoveChoice.dataset.userSf2RemoveChoice === 'confirm') {
          const favoriteId = confirmation?.dataset.moduleFavoriteId;
          if (favoriteId) {
            this.removeModuleFavorite(modal, favoriteId);
            return;
          }
          const presetFavoriteId = confirmation?.dataset.presetFavoriteId;
          if (presetFavoriteId) {
            this.removePresetFavorite(modal, presetFavoriteId);
            return;
          }
          const id = confirmation?.dataset.userSoundfontId;
          if (id) void this.removeUserSoundfont(modal, id, userSoundfontRemoveChoice);
        } else {
          confirmation?.remove();
        }
        return;
      }
      const categoryButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-sound-category]')
        : null;

      if (kind === 'sound-selection' && target instanceof Element) {
        const touchedSound = target.closest<HTMLElement>('[data-fixed-sound-id], [data-user-soundfont-id]');
        const touchedSoundId = touchedSound?.dataset.fixedSoundId ?? null;
        if (touchedSound && this.recentManualDownloadSoundId !== touchedSoundId) {
          this.recentManualDownloadSoundId = null;
          this.syncSoundDownloadButtons(modal);
        }
      }

      if (categoryButton && moduleNumber !== null) {
        const category = categoryButton.dataset.soundCategory;
        if (typeof category === 'string' && category.length > 0) {
          this.librarySection = null;
          this.selectSoundCategory(modal, moduleNumber, category);
        }
        return;
      }

      // Segunda coluna da biblioteca: a categoria dentro da pasta, ou Timbres/Presets em Favorites.
      const sectionButton = kind === 'sound-selection' && target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-sound-section], button[data-favorites-kind]') : null;
      if (sectionButton && moduleNumber !== null) {
        const favoritesKind = sectionButton.dataset.favoritesKind;
        if (favoritesKind === 'timbres' || favoritesKind === 'presets') {
          this.favoritesKind = favoritesKind;
          this.selectSoundCategory(modal, moduleNumber, FAVORITES_CATEGORY);
        } else {
          const folder = sectionButton.closest<HTMLElement>('[data-sound-folder]')?.dataset.soundFolder;
          this.librarySection = Number(sectionButton.dataset.soundSection);
          if (folder) this.selectSoundCategory(modal, moduleNumber, folder as SoundCategoryId);
        }
        return;
      }

      const presetFavoriteButton = kind === 'sound-selection' && target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-preset-favorite-id]') : null;
      if (presetFavoriteButton) {
        if (this.suppressNextUserSoundfontClick) {
          this.suppressNextUserSoundfontClick = false;
          return;
        }
        const favoriteId = presetFavoriteButton.dataset.presetFavoriteId;
        if (favoriteId) this.applyPresetFavorite(favoriteId);
        return;
      }

      if (kind === 'sound-selection' && moduleNumber !== null &&
          target instanceof Element && target.closest('[data-sound-clean]')) {
        void this.clearModuleTimbre(moduleNumber);
        return;
      }

      const drummerButton = kind === 'sound-selection' && target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-drummer-open]') : null;
      if (drummerButton && moduleNumber !== null) {
        void this.chooseDrummer(moduleNumber, drummerButton);
        return;
      }

      const vocoderButton = kind === 'sound-selection' && target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-vocoder-open]') : null;
      if (vocoderButton && moduleNumber !== null) {
        this.selectVocoder(moduleNumber);
        return;
      }

      const favoriteButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-module-favorite-id]')
        : null;
      if (kind === 'sound-selection' && moduleNumber !== null && favoriteButton) {
        if (this.suppressNextUserSoundfontClick) {
          this.suppressNextUserSoundfontClick = false;
          return;
        }
        const favoriteId = favoriteButton.dataset.moduleFavoriteId;
        if (favoriteId) this.applyModuleFavorite(moduleNumber, favoriteId);
        return;
      }

      const fixedSoundButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-fixed-sound-id]')
        : null;
      if (kind === 'sound-selection' && moduleNumber !== null && fixedSoundButton) {
        if (this.suppressNextFixedSoundClick) {
          this.suppressNextFixedSoundClick = false;
          return;
        }
        const soundId = fixedSoundButton.dataset.fixedSoundId;
        if (!soundId) return;
        if (this.isLockedLibrarySound(soundId)) {
          this.openChildModal('library-unlock', null, fixedSoundButton);
          return;
        }
        if (this.recentManualDownloadSoundId && this.recentManualDownloadSoundId !== soundId) {
          this.recentManualDownloadSoundId = null;
          this.syncSoundDownloadButtons(modal);
        }
        // A fila já é o estado desse timbre. Não reabre a tela de download ao
        // tocar em um item que está baixando ou aguardando.
        if (this.activeSoundDownloads.has(soundId)) return;
        this.markSoundSeen(soundId, fixedSoundButton, modal);
        if (this.installedFixedSoundIds.has(soundId)) {
          void this.selectFixedSound(moduleNumber, soundId, fixedSoundButton);
        } else {
          // Janela do timbre igual à do Mac em todas as plataformas (Android também).
          this.openLibrarySoundSheet(soundId);
        }
        return;
      }

      const userProfileAction = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-user-profile-action]')?.dataset.userProfileAction
        : null;
      if (kind === 'user' && userProfileAction === 'choose-photo') {
        modal.querySelector<HTMLInputElement>('[data-user-profile-file]')?.click();
        return;
      }
      if (kind === 'user' && userProfileAction === 'edit-name') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('[data-user-profile-action="edit-name"]') : null;
        if (button) this.openChildModal('user-name', null, button);
        return;
      }

      const userSoundfontAction = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-user-sf2-action]')?.dataset.userSf2Action
        : null;
      if (kind === 'sound-selection' && userSoundfontAction) {
        this.handleUserSoundfontAction(modal, userSoundfontAction);
        return;
      }

      const userSoundfontButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-user-soundfont-id]')
        : null;
      if (kind === 'sound-selection' && moduleNumber !== null && userSoundfontButton) {
        void this.selectUserSoundfont(moduleNumber, userSoundfontButton);
        return;
      }

      const missingUserSoundfontButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-missing-user-soundfont-id]')
        : null;
      if (kind === 'sound-selection' && missingUserSoundfontButton) {
        const input = modal.querySelector<HTMLInputElement>('[data-user-sf2-file]');
        const id = missingUserSoundfontButton.dataset.missingUserSoundfontId;
        const name = missingUserSoundfontButton.dataset.missingUserSoundfontName;
        if (input && id && name) {
          input.accept = Capacitor.isNativePlatform() ? 'application/octet-stream,.sf2' : '.sf2';
          input.dataset.restoreSoundfontId = id;
          input.dataset.soundfontName = name;
          input.click();
        }
        return;
      }

      const modalAction = target instanceof Element
        ? target.closest<HTMLButtonElement>('button[data-modal-action]')?.dataset.modalAction
        : null;
      if (kind === 'sound-selection' && modalAction === 'toggle-library-layout') {
        this.libraryLayout = this.libraryLayout === 'bands' ? 'split' : 'bands';
        this.markPlayerStateChanged();
        const view = modal.querySelector<HTMLButtonElement>('.sound-library-view');
        view?.classList.toggle('is-bands', this.libraryLayout === 'bands');
        view?.setAttribute('aria-label', this.libraryLayout === 'bands' ? 'View: faixas' : 'View: categorias em coluna');
        const current = modal.querySelector<HTMLButtonElement>('.sound-category-button.is-selected')?.dataset.soundCategory;
        if (moduleNumber !== null && current) this.selectSoundCategory(modal, moduleNumber, current as SoundCategoryId);
        return;
      }
      if (kind === 'sound-selection' && modalAction === 'download-all-sounds') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) this.showDownloadAllConfirmation(modal, button);
        return;
      }
      if (kind === 'sound-selection' && modalAction === 'cancel-all-sounds') {
        this.cancelSoundDownloadBatch(modal);
        return;
      }
      if (kind === 'sound-selection' && modalAction === 'delete-all-sounds') {
        this.showDeleteAllConfirmation(modal);
        return;
      }
      const deleteAllChoice = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-delete-all-choice]')?.dataset.deleteAllChoice
        : null;
      if (kind === 'sound-selection' && deleteAllChoice) {
        const confirmation = modal.querySelector<HTMLElement>('[data-delete-all-confirmation]');
        if (deleteAllChoice === 'confirm') {
          const button = modal.querySelector<HTMLButtonElement>('[data-modal-action="delete-all-sounds"]');
          confirmation?.remove();
          if (button) void this.deleteAllOfficialSounds(modal, button);
        } else {
          confirmation?.remove();
        }
        return;
      }
      const downloadAllChoice = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-download-all-choice]')?.dataset.downloadAllChoice
        : null;
      if (kind === 'sound-selection' && downloadAllChoice) {
        const confirmation = modal.querySelector<HTMLElement>('[data-download-all-confirmation]');
        if (downloadAllChoice === 'confirm') {
          const button = modal.querySelector<HTMLButtonElement>('[data-modal-action="download-all-sounds"]');
          confirmation?.remove();
          if (button) this.downloadAllOfficialSounds(modal, button);
        } else {
          confirmation?.remove();
        }
        return;
      }
      if (kind === 'module-synth' && modalAction === 'reset-synth-preset') {
        this.showSynthPresetResetConfirmation(modal);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null && modalAction === 'reset-processor' && this.modulePerformanceSection) {
        this.showProcessorResetConfirmation(modal, moduleNumber, 'performance');
        return;
      }
      if (moduleNumber !== null && modalAction === 'reset-processor') {
        const requested = target instanceof Element
          ? target.closest<HTMLElement>('[data-reset-processor]')?.dataset.resetProcessor
          : undefined;
        const processor = isModuleSettingsPage(requested) || isModuleEffectKind(requested)
          ? requested : processorKind;
        if (processor) {
          this.showProcessorResetConfirmation(modal, moduleNumber, processor);
          return;
        }
      }
      const moduleResetChoice = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-module-reset-choice]')?.dataset.moduleResetChoice
        : null;
      if (kind === 'module-settings' && moduleNumber !== null && moduleResetChoice) {
        if (moduleResetChoice === 'confirm') this.confirmModuleReset(moduleNumber);
        else modal.querySelector('[data-module-reset-confirmation]')?.remove();
        return;
      }
      const processorResetChoice = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-processor-reset-choice]')?.dataset.processorResetChoice
        : null;
      if (processorResetChoice && moduleNumber !== null) {
        // No Config em páginas, processorKind não segue a aba (fica preso ao
        // "kind" do modal, sempre 'module-settings'): o processador certo é o
        // que ficou guardado na própria confirmação ao abrir.
        const confirmationProcessor = target instanceof Element
          ? target.closest<HTMLElement>('[data-processor-reset-confirmation]')?.dataset.processorResetConfirmation
          : undefined;
        if (confirmationProcessor === 'performance') {
          modal.querySelector('[data-processor-reset-confirmation]')?.remove();
          if (processorResetChoice === 'confirm') this.confirmPerformanceReset(modal, moduleNumber);
          return;
        }
        const processor = isModuleSettingsPage(confirmationProcessor) || isModuleEffectKind(confirmationProcessor)
          ? confirmationProcessor : processorKind;
        if (processor) {
          if (processorResetChoice === 'confirm') this.confirmProcessorReset(moduleNumber, processor);
          else modal.querySelector('[data-processor-reset-confirmation]')?.remove();
          return;
        }
      }
      if (kind === 'preset-name' && moduleNumber !== null && this.compatibilityMode === 1
          && (modalAction === 'learn-preset-cc' || modalAction === 'clean-preset-cc')) {
        this.commitPresetName(modal, moduleNumber);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action]') : null;
        if (button) this.openChildModal('compatibility-preset-learn-blocked', null, button);
        return;
      }
      if (modalAction === 'learn-bank-cc' && this.pendingBankEdit && target instanceof HTMLElement) {
        if (!mobilePlayer) this.commitBankName(modal);
        this.openCcLearn({ kind: 'bank', bank: this.pendingBankEdit }, target);
        return;
      }
      if (modalAction === 'learn-preset-cc' && kind === 'preset-name' && moduleNumber !== null) {
        this.commitPresetName(modal, moduleNumber);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('button[data-modal-action="learn-preset-cc"]')
          : null;
        if (button) {
          this.openCcLearn(
            { kind: 'preset', bank: this.activeBank, presetNumber: moduleNumber },
            button,
          );
        }
        return;
      }
      if (modalAction === 'learn-synth-preset-cc' && kind === 'synth-preset-name' && moduleNumber !== null) {
        this.commitSynthPresetName(modal, moduleNumber);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="learn-synth-preset-cc"]') : null;
        if (button) this.openCcLearn({ kind: 'synth-preset', presetNumber: moduleNumber }, button);
        return;
      }
      if (modalAction === 'learn-effect-cc' && kind === 'effect-pad' && moduleNumber !== null) {
        this.commitEffectPad(modal, moduleNumber);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="learn-effect-cc"]')
          : null;
        if (button) {
          this.openCcLearn(
            { kind: 'effect', bank: this.activeEffectBank, effectNumber: moduleNumber },
            button,
          );
        }
        return;
      }
      if (modalAction === 'clean-preset-cc' && kind === 'preset-name' && moduleNumber !== null) {
        this.commitPresetName(modal, moduleNumber);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="clean-preset-cc"]') : null;
        if (button) {
          this.pendingCcClear = { kind: 'preset', bank: this.activeBank, presetNumber: moduleNumber };
          this.openCcClear(button);
        }
        return;
      }
      if (modalAction === 'clean-synth-preset-cc' && kind === 'synth-preset-name' && moduleNumber !== null) {
        this.commitSynthPresetName(modal, moduleNumber);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="clean-synth-preset-cc"]') : null;
        if (button) {
          this.pendingCcClear = { kind: 'synth-preset', presetNumber: moduleNumber };
          this.openCcClear(button);
        }
        return;
      }
      if (modalAction === 'clean-effect-cc' && kind === 'effect-pad' && moduleNumber !== null) {
        this.commitEffectPad(modal, moduleNumber);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="clean-effect-cc"]') : null;
        if (button) {
          this.pendingCcClear = { kind: 'effect', bank: this.activeEffectBank, effectNumber: moduleNumber };
          this.openCcClear(button);
        }
        return;
      }
      if (modalAction === 'learn-tempo-cc' && kind === 'tempo-edit') {
        if (!mobilePlayer) this.commitTempo(modal);
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="learn-tempo-cc"]')
          : null;
        if (button) this.openCcLearn({ kind: 'tap-tempo' }, button);
        return;
      }
      if (modalAction === 'clean-tempo-cc' && kind === 'tempo-edit') {
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="clean-tempo-cc"]') : null;
        if (button) {
          this.pendingCcClear = { kind: 'tap-tempo' };
          this.openCcClear(button);
        }
        return;
      }
      if (modalAction === 'learn-metronome-cc' && kind === 'metronome') {
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="learn-metronome-cc"]') : null;
        if (button) this.openCcLearn({ kind: 'metronome-toggle' }, button);
        return;
      }
      if (modalAction === 'clean-metronome-cc' && kind === 'metronome') {
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="clean-metronome-cc"]') : null;
        if (button) {
          this.pendingCcClear = { kind: 'metronome-toggle' };
          this.openCcClear(button);
        }
        return;
      }
      if (kind === 'cc-learn' && modalAction === 'toggle-cc-invert' && this.pendingCcLearn &&
          isContinuousCcTarget(this.pendingCcLearn)) {
        this.pendingCcInverted = !this.pendingCcInverted;
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-modal-action="toggle-cc-invert"]') : null;
        button?.classList.toggle('is-selected', this.pendingCcInverted);
        button?.setAttribute('aria-pressed', String(this.pendingCcInverted));
        return;
      }
      if (kind === 'cc-learn' && modalAction === 'select-cc-limit-endpoint' && this.pendingCcLearn &&
          isContinuousCcTarget(this.pendingCcLearn)) {
        const button = target instanceof Element
          ? target.closest<HTMLButtonElement>('[data-cc-limit-endpoint]') : null;
        const endpoint = button?.dataset.ccLimitEndpoint;
        if (endpoint === 'minimum' || endpoint === 'maximum') {
          this.pendingCcLimitEndpoint = endpoint;
          this.renderPendingCcLimits(modal);
        }
        return;
      }
      if (kind === 'cc-learn' && modalAction === 'open-cc-clear' && this.pendingCcLearn) {
        this.pendingCcClear = this.pendingCcLearn;
        this.openCcClear(target instanceof HTMLElement ? target : this.modal ?? this.root, true);
        return;
      }
      if (kind === 'cc-learn' && modalAction === 'confirm-cc-learn') {
        if (this.pendingCcLearn && this.pendingCcController !== null) {
          // Um CC comanda um unico controle: ao confirmar no novo alvo, ele
          // deixa qualquer alvo anterior que usava o mesmo numero.
          const pendingKey = this.ccMappingKeyForTarget(this.pendingCcLearn);
          for (const [targetKey, controller] of this.ccMappings) {
            if (controller === this.pendingCcController && targetKey !== pendingKey
                && (this.ccMappingOptions.get(targetKey)?.program === true) === this.pendingCcProgram
                && (this.ccMappingOptions.get(targetKey)?.note === true) === this.pendingCcNote
                && matchingCcSources(this.ccMappingSources.get(targetKey), this.pendingCcSource)
                && ccMappingConflictScope(targetKey) === ccMappingConflictScope(pendingKey)) {
              this.ccMappings.delete(targetKey);
              this.ccMappingOptions.delete(targetKey);
              this.ccMappingSources.delete(targetKey);
            }
          }
          this.ccMappings.set(pendingKey, this.pendingCcController);
          if (this.pendingCcSource) this.ccMappingSources.set(pendingKey, this.pendingCcSource);
          else this.ccMappingSources.delete(pendingKey);
          if (this.pendingCcNote) {
            this.ccMappingOptions.set(pendingKey, { ...DEFAULT_CC_MAPPING_OPTIONS, note: true });
          } else if (this.pendingCcProgram) {
            this.ccMappingOptions.set(pendingKey, { ...DEFAULT_CC_MAPPING_OPTIONS, program: true });
          } else if (isContinuousCcTarget(this.pendingCcLearn)) {
            this.ccMappingOptions.set(pendingKey, {
              inverted: this.pendingCcInverted,
              minimumPercent: this.pendingCcMinimumPercent,
              maximumPercent: this.pendingCcMaximumPercent,
            });
          } else this.ccMappingOptions.delete(pendingKey);
          this.markPlayerStateChanged(false);
        }
        if (this.modalHistory.length > 0) this.returnToPreviousModal();
        else this.closeModal();
        return;
      }
      if (kind === 'preset-name' && moduleNumber !== null && modalAction === 'save-preset-favorite') {
        this.savePresetFavorite(modal, moduleNumber);
        return;
      }
      if ((kind === 'preset-name' || kind === 'bank-name')
          && (modalAction === 'export-preset-file' || modalAction === 'import-preset-file')) {
        const transferKind: PresetTransferKind = kind === 'bank-name' ? 'bank' : 'preset';
        const bankId = kind === 'bank-name' ? this.pendingBankEdit : this.activeBank;
        if (!bankId || (transferKind === 'preset' && moduleNumber === null)) return;
        if (modalAction === 'export-preset-file') void this.exportPresetTransfer(modal, transferKind, bankId, moduleNumber);
        else modal.querySelector<HTMLInputElement>('[data-preset-transfer-file]')?.click();
        return;
      }
      if (kind === 'bank-name' && this.pendingBankEdit && modalAction === 'copy-bank') {
        this.copyPresetBank(this.pendingBankEdit);
        this.closeModal();
        return;
      }
      if (kind === 'bank-name' && this.pendingBankEdit && modalAction === 'paste-bank') {
        const bank = this.pendingBankEdit;
        if (this.bankClipboard && this.bankClipboard.source !== bank) {
          this.closeModal(false);
          this.pastePresetBank(bank);
        }
        return;
      }
      if (kind === 'module-favorite-save' && moduleNumber !== null && modalAction === 'save-module-favorite') {
        const typed = modal.querySelector<HTMLInputElement>('[data-module-favorite-name-input]')?.value;
        if (this.saveModuleFavorite(moduleNumber, typed)) this.closeModal();
        return;
      }
      if (kind === 'module-favorite-save' && moduleNumber !== null && modalAction === 'favorite-copy-settings') {
        this.closeModal(false);
        this.beginModuleConfigCopy(moduleNumber);
        return;
      }
      if (kind === 'module-config-copy-confirm' && modalAction === 'confirm-module-config-copy'
          && moduleNumber !== null && this.moduleConfigCopySource !== null) {
        const sourceNumber = this.moduleConfigCopySource;
        this.closeModal(false);
        this.copyModuleConfiguration(sourceNumber, moduleNumber);
        return;
      }
      if (kind === 'cc-clear-confirm' && modalAction === 'cancel-cc-clear') {
        this.leaveCcClearConfirmation();
        return;
      }
      if (kind === 'cc-clear-confirm' && modalAction === 'confirm-cc-clear') {
        if (this.pendingCcClear) this.clearCcMapping(this.pendingCcClear);
        this.leaveCcClearConfirmation(true);
        return;
      }
      if (kind === 'sound-download' && modalAction === 'preview-sound') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.toggleSoundPreview(button);
        return;
      }
      if (kind === 'sound-download' && modalAction === 'download-sound' && moduleNumber !== null) {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) this.downloadSelectedSound(button);
        return;
      }
      if (kind === 'sound-download' && modalAction === 'select-installed-sound' && moduleNumber !== null) {
        if (this.selectedCatalogSoundId) void this.selectFixedSound(moduleNumber, this.selectedCatalogSoundId);
        return;
      }
      if (kind === 'sound-download' && modalAction === 'uninstall-sound') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.uninstallSelectedSound(button);
        return;
      }
      if (kind === 'performance-download' && modalAction === 'download-performance') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.downloadSelectedPerformanceAsset(button);
        return;
      }
      if (kind === 'backup-download' && modalAction === 'skip-backup-download') {
        this.returnToPreviousModal();
        return;
      }
      if (kind === 'backup-download' && modalAction === 'download-backup-sounds') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.downloadBackupSounds(modal, button);
        return;
      }
      if (kind === 'effect-pad' && modalAction === 'toggle-effect-mode-options') {
        const options = modal.querySelector<HTMLElement>('[data-effect-mode-options]');
        if (options) options.hidden = !options.hidden;
        // Como no Mac: o editor cresce de 460 para 570 com as opções do modo abertas.
        if (options && modal.style.getPropertyValue('--editor-height')) {
          modal.style.setProperty('--editor-height', `${options.hidden ? 460 : 570}px`);
        }
        return;
      }
      if (kind === 'effect-pad' && modalAction === 'rename-effect-bank' && moduleNumber !== null && this.activeEffectBank !== '1') {
        // Como o Learn: guarda o efeito e volta para ele depois do nome do banco.
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (!button) return;
        this.commitEffectPad(modal, moduleNumber);
        this.pendingEffectBankEdit = this.activeEffectBank;
        this.openChildModal('effect-bank-name', null, button);
        return;
      }
      if (kind === 'effect-pad' && modalAction === 'choose-effect-audio') {
        modal.querySelector<HTMLInputElement>('[data-effect-audio-file]')?.click();
        return;
      }
      if ((kind === 'library-terms' && modalAction === 'accept-library-terms')
          || (kind === 'library-blocked' && modalAction === 'dismiss-library-blocked')) {
        if (this.modalHistory.length > 0) this.returnToPreviousModal();
        else this.closeModal();
        return;
      }
      if (kind === 'compatibility-preset-learn-blocked'
          && modalAction === 'dismiss-compatibility-preset-block') {
        this.returnToPreviousModal();
        return;
      }
      if (kind === 'compatibility-mode' && modalAction === 'cancel-compatibility') {
        this.pendingCompatibilityMode = null;
        this.returnToPreviousModal();
        return;
      }
      if (kind === 'compatibility-mode' && modalAction === 'apply-compatibility') {
        if (this.pendingCompatibilityMode !== null) {
          this.compatibilityMode = this.pendingCompatibilityMode;
          // A entrada MIDI nativa alimenta o DSP diretamente antes de avisar a
          // interface. Portanto, atualizar apenas o filtro da interface deixa
          // o motor usando o modo anterior até a próxima reinicialização do
          // áudio. Propague a escolha imediatamente para todas as plataformas.
          void hookKeysNative.setCompatibilityMode(this.compatibilityMode === 1 || this.compatibilityMode === 2).catch(() => undefined);
          this.pendingCompatibilityMode = null;
          this.markPlayerStateChanged();
        }
        this.returnToPreviousModal();
        return;
      }
      if (kind === 'metronome' && modalAction === 'toggle-metronome-accent') {
        this.metronome.setAccentEnabled(!this.metronome.isAccentEnabled());
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        button?.classList.toggle('is-selected', this.metronome.isAccentEnabled());
        button?.setAttribute('aria-pressed', String(this.metronome.isAccentEnabled()));
        this.markPlayerStateChanged();
        return;
      }
      if (kind === 'metronome' && modalAction === 'toggle-metronome-double') {
        this.metronome.setDoubleTimeEnabled(!this.metronome.isDoubleTimeEnabled());
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        button?.classList.toggle('is-selected', this.metronome.isDoubleTimeEnabled());
        button?.setAttribute('aria-pressed', String(this.metronome.isDoubleTimeEnabled()));
        this.markPlayerStateChanged();
        return;
      }
      if (kind === 'user-name' && modalAction === 'save-user-name') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.saveUserProfileName(modal, button);
        return;
      }
      if (kind === 'user' && modalAction === 'cancel-user-photo') {
        this.closeUserProfilePhotoPreview(modal, true);
        return;
      }
      if (kind === 'user' && modalAction === 'save-user-photo') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.saveUserProfilePhoto(modal, button);
        return;
      }
      if (modalAction === 'confirm' || modalAction === 'cancel') {
        if (kind === 'library-unlock') {
          this.returnToPreviousModal();
          return;
        }
        if (modalAction === 'cancel' && kind === 'password-reset') {
          if (this.modalHistory.length > 0) this.returnToPreviousModal();
          else this.closeModal();
          return;
        }
        if (modalAction === 'confirm' && kind === 'preset-name' && moduleNumber !== null) {
          this.commitPresetName(modal, moduleNumber);
        }
        if (modalAction === 'confirm' && kind === 'synth-preset-name' && moduleNumber !== null) {
          this.commitSynthPresetName(modal, moduleNumber);
        }
        if (modalAction === 'confirm' && kind === 'bank-name') this.commitBankName(modal);
        if (modalAction === 'confirm' && kind === 'effect-bank-name') this.commitEffectBankName(modal);
        if (modalAction === 'confirm' && kind === 'effect-pad' && moduleNumber !== null) {
          this.commitEffectPad(modal, moduleNumber);
        }
        if (modalAction === 'confirm' && kind === 'tempo-edit' && !this.commitTempo(modal)) return;
        if (modalAction === 'confirm' && kind === 'module-polyphony' && moduleNumber !== null) {
          this.commitModulePolyphony(modal, moduleNumber);
        }
        if ((modalAction === 'cancel' || modalAction === 'confirm') && ((kind === 'bank-advanced' || kind === 'effect-bank-name' || kind === 'synth-preset-name' || kind === 'organ-map-keyboard' || kind === 'module-polyphony' || kind === 'module-velocity' || kind === 'module-filter-velocity' || kind === 'module-env-filter' || kind === 'glide-config' || kind === 'module-voice-mode' || kind === 'module-arpeggiator' || kind === 'module-trance-gate' || kind === 'module-synth' || kind === 'module-rotary') || (modalAction === 'cancel' && (kind === 'user-name' || kind === 'sound-download' || kind === 'cc-learn' || kind === 'keyboard-settings' || kind === 'app-settings-midi' || kind === 'app-settings-audio' || kind === 'module-eq' || kind === 'module-compressor' || kind === 'module-reverb' || kind === 'module-delay' || kind === 'module-chorus' || kind === 'module-lofi'))) && this.modalHistory.length > 0) {
          this.returnToPreviousModal();
        } else {
          this.closeModal();
        }
        return;
      }

      if (modalAction === 'show-devices') {
        modal.dataset.showDevices = 'true';
        if (target instanceof Element) target.closest<HTMLButtonElement>('button')?.setAttribute('hidden', '');
        const deviceList = modal.querySelector<HTMLElement>('.user-device-list');
        if (deviceList) deviceList.hidden = false;
        return;
      }

      if (kind === 'module-organ' && modalAction === 'open-organ-map-keyboard') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) this.openChildModal('organ-map-keyboard', 7, button);
        return;
      }

      if ((kind === 'user' || kind === 'app-settings') && modalAction === 'make-backup') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.makePlayerBackup(modal, button);
        return;
      }

      if ((kind === 'user' || kind === 'app-settings') && modalAction === 'restore-backup') {
        const input = modal.querySelector<HTMLInputElement>('[data-player-backup-file]');
        if (input) {
          input.value = '';
          input.click();
        }
        return;
      }

      if (kind === 'user' && modalAction === 'reset-password') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.beginPasswordReset(button);
        return;
      }

      if (kind === 'password-reset' && modalAction === 'save-password-reset') {
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('button') : null;
        if (button) void this.saveNewPassword(modal, button);
        return;
      }

      const removeDeviceButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-remove-device]')
        : null;
      if (kind === 'user' && removeDeviceButton?.dataset.removeDevice) {
        void this.requestUserDeviceRemoval(modal, removeDeviceButton.dataset.removeDevice, removeDeviceButton);
        return;
      }

      const confirmRemovalButton = target instanceof Element
        ? target.closest<HTMLButtonElement>('[data-confirm-device-removal]')
        : null;
      if (kind === 'user' && confirmRemovalButton?.dataset.confirmDeviceRemoval) {
        void this.confirmUserDeviceRemoval(
          modal,
          confirmRemovalButton.dataset.confirmDeviceRemoval,
          confirmRemovalButton,
        );
      }
    });
    // Config troca as abas dentro deste mesmo modal. Registre o arrasto desde
    // a abertura; fora da aba EQ nao existem handles e o handler nao age.
    if ((kind === 'module-settings' || pageKind() === 'module-eq') && moduleNumber !== null) {
      modal.addEventListener('pointerdown', (event) => this.startEqBandDrag(event, moduleNumber));
      modal.addEventListener('pointermove', (event) => this.moveEqBandDrag(event));
      modal.addEventListener('pointerup', (event) => this.endEqBandDrag(event));
      modal.addEventListener('pointercancel', (event) => this.endEqBandDrag(event));
      modal.addEventListener('lostpointercapture', (event) => this.endEqBandDrag(event));
      modal.addEventListener('wheel', (event) => {
        const drag = this.eqBandDrag;
        if (!drag || !event.deltaY) return;
        event.preventDefault();
        const unit = event.deltaMode === 1 ? 16 : event.deltaMode === 2 ? drag.plot.clientHeight : 1;
        drag.adjustingQuality = true;
        this.adjustHeldBandQuality(drag, -event.deltaY * unit);
      }, { passive: false });
      modal.addEventListener('change', (event) => {
        const select = event.target;
        if (!(select instanceof HTMLSelectElement) || !select.matches('[data-module-eq-slope]')) return;
        const state = this.getActivePresetState()?.modules[moduleNumber - 1];
        if (!state) return;
        const bands = readModuleEqBands(state.settings.eqBands);
        const index = Number(select.dataset.moduleEqSlope);
        if (!bands[index] || !isEqCutType(bands[index].type)) return;
        bands[index].cutSlope = Math.max(1, Math.min(8, Number(select.value)));
        state.settings.eqBands = bands;
        this.updateModuleEqCurve(modal, bands, index);
        this.markPlayerStateChanged();
      });
    }
    if (kind === 'module-filter-velocity' && moduleNumber !== null) {
      modal.querySelector<HTMLButtonElement>('[data-filter-velocity-power]')?.addEventListener('click', (event) => {
        event.stopPropagation();
        this.toggleFilterVelocity(modal, moduleNumber);
      });
    }
    if (kind === 'module-settings' && moduleNumber !== null && desktopPlayer) {
      // Páginas de performance: o ponto anda livre (User/Global) ou move a linha inteira (Fixed).
      let performanceDrag: { pointerId: number; index: number; editor: HTMLElement; graph: HTMLElement } | null = null;
      modal.addEventListener('pointerdown', (event) => {
        if (event.pointerType === 'mouse' && event.button !== 0) return;
        const point = event.target instanceof Element ? event.target.closest<SVGCircleElement>('[data-performance-point]') : null;
        const graph = point?.closest<HTMLElement>('[data-performance-graph]');
        const editor = graph?.closest<HTMLElement>('[data-studio-performance]');
        const index = Number(point?.dataset.performancePoint);
        if (!point || !graph || !editor || !Number.isInteger(index)) return;
        event.preventDefault();
        capturePointer(graph, event.pointerId);
        performanceDrag = { pointerId: event.pointerId, index, editor, graph };
        this.dragModulePerformancePoint(moduleNumber, editor, index, event.clientX, event.clientY);
      });
      modal.addEventListener('pointermove', (event) => {
        if (performanceDrag?.pointerId !== event.pointerId) return;
        event.preventDefault();
        this.dragModulePerformancePoint(moduleNumber, performanceDrag.editor, performanceDrag.index, event.clientX, event.clientY);
      });
      const endPerformanceDrag = (event: PointerEvent) => {
        if (performanceDrag?.pointerId !== event.pointerId) return;
        releasePointer(performanceDrag.graph, event.pointerId);
        performanceDrag = null;
      };
      modal.addEventListener('pointerup', endPerformanceDrag);
      modal.addEventListener('pointercancel', endPerformanceDrag);
      modal.addEventListener('input', (event) => {
        const input = event.target instanceof HTMLInputElement ? event.target : null;
        if (!input?.closest('[data-studio-performance]')) return;
        event.stopPropagation();
        this.updateModulePerformanceInput(moduleNumber, input);
      });
    }
    if ((kind === 'module-velocity' || kind === 'module-filter-velocity' || kind === 'module-amp-curve') && moduleNumber !== null) {
      const velocitySettingKey = curveSettingKey(kind);
      for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-velocity-mode-option]')) {
        button.addEventListener('click', (event) => {
          event.stopPropagation();
          const mode = button.dataset.velocityModeOption;
          if (isVelocityCurveMode(mode)) this.selectModuleVelocityMode(modal, moduleNumber, mode, velocitySettingKey);
        });
      }
      const fixedInput = modal.querySelector<HTMLInputElement>('[data-velocity-fixed-value]');
      fixedInput?.addEventListener('input', (event) => {
        event.stopPropagation();
        this.setFixedModuleVelocity(modal, moduleNumber, Number(fixedInput.value), velocitySettingKey);
      });
      fixedInput?.addEventListener('change', (event) => {
        event.stopPropagation();
        this.setFixedModuleVelocity(modal, moduleNumber, Number(fixedInput.value), velocitySettingKey);
        this.markPlayerStateChanged();
      });
      modal.addEventListener('pointerdown', (event) => {
        if (event.pointerType === 'mouse' && event.button !== 0) return;
        const target = event.target instanceof Element ? event.target : null;
        const plot = target?.closest<HTMLElement>('[data-velocity-curve-plot]');
        const editor = plot?.closest<HTMLElement>('.velocity-curve-editor');
        // User move cada ponto; Fixed move a linha inteira.
        if (!plot || (editor?.dataset.velocityMode !== 'user' && editor?.dataset.velocityMode !== 'fixed')) return;
        // O primeiro e o último ponto ficam nos cantos e a borda da curva corta
        // quase todo o círculo: tocar só nele era impossível. Qualquer toque na
        // curva pega o ponto mais próximo na horizontal (5 faixas iguais).
        const handle = target?.closest<SVGCircleElement>('[data-velocity-point]');
        const bounds = plot.getBoundingClientRect();
        const pointIndex = handle
          ? Number(handle.dataset.velocityPoint)
          : Math.round(Math.min(1, Math.max(0, (event.clientX - bounds.left) / Math.max(1, bounds.width))) * 4);
        if (!Number.isInteger(pointIndex)) return;
        event.preventDefault();
        capturePointer(plot, event.pointerId);
        velocityCurveDrag = { pointerId: event.pointerId, pointIndex, plot };
        this.setModuleVelocityPoint(modal, moduleNumber, pointIndex, event.clientY, false, velocitySettingKey);
      });
      modal.addEventListener('pointermove', (event) => {
        if (velocityCurveDrag?.pointerId !== event.pointerId) return;
        event.preventDefault();
        this.setModuleVelocityPoint(modal, moduleNumber, velocityCurveDrag.pointIndex, event.clientY, false, velocitySettingKey);
      });
      const endVelocityDrag = (event: PointerEvent) => {
        if (velocityCurveDrag?.pointerId !== event.pointerId) return;
        // A cancelled pointer carries no meaningful position: keep the point
        // where the last move left it and just persist that.
        if (event.type === 'pointercancel') this.markPlayerStateChanged();
        else this.setModuleVelocityPoint(modal, moduleNumber, velocityCurveDrag.pointIndex, event.clientY, true, velocitySettingKey);
        releasePointer(velocityCurveDrag.plot, event.pointerId);
        velocityCurveDrag = null;
      };
      modal.addEventListener('pointerup', endVelocityDrag);
      modal.addEventListener('pointercancel', endVelocityDrag);
      const ceilingSlider = modal.querySelector<HTMLElement>('[data-velocity-ceiling]');
      const ceilingTrack = ceilingSlider?.querySelector<HTMLElement>('[data-velocity-ceiling-track]');
      if (kind === 'module-velocity' && moduleNumber !== 8 && ceilingSlider && ceilingTrack) {
        let ceilingPointer: number | null = null;
        const setCeiling = (value: number) => this.setModuleVelocityCeiling(modal, moduleNumber, value);
        ceilingSlider.addEventListener('pointerdown', (event) => {
          if (event.pointerType === 'mouse' && event.button !== 0) return;
          event.preventDefault();
          event.stopPropagation();
          ceilingPointer = event.pointerId;
          ceilingSlider.setPointerCapture(event.pointerId);
          setCeiling(velocityCeilingFromClientY(ceilingTrack, event.clientY));
        });
        ceilingSlider.addEventListener('pointermove', (event) => {
          if (ceilingPointer !== event.pointerId) return;
          event.preventDefault();
          setCeiling(velocityCeilingFromClientY(ceilingTrack, event.clientY));
        });
        const endCeiling = (event: PointerEvent) => {
          if (ceilingPointer !== event.pointerId) return;
          if (ceilingSlider.hasPointerCapture(event.pointerId)) ceilingSlider.releasePointerCapture(event.pointerId);
          ceilingPointer = null;
        };
        ceilingSlider.addEventListener('pointerup', endCeiling);
        ceilingSlider.addEventListener('pointercancel', endCeiling);
        ceilingSlider.addEventListener('keydown', (event) => {
          const step = event.key === 'ArrowUp' || event.key === 'ArrowRight' ? 1
            : event.key === 'ArrowDown' || event.key === 'ArrowLeft' ? -1
              : event.key === 'PageUp' ? 10 : event.key === 'PageDown' ? -10 : 0;
          if (!step) return;
          event.preventDefault();
          event.stopPropagation();
          const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
          setCeiling(readVelocityLimit(moduleState?.settings.velocityCeiling) + step);
        });
      }
    }
    modal.addEventListener('pointerdown', (event) => {
      if (this.startOrganDrawbarDrag(event, moduleNumber)) return;
      if (this.startVelocityRangeDrag(event, moduleNumber)) return;
      this.startKnobDrag(event, moduleNumber);
    });
    modal.addEventListener('pointermove', (event) => {
      // Sempre primeiro: se não, o Learn no drawbar nunca era cancelado por
      // um arrasto de verdade, já que o retorno antecipado pulava esta linha.
      this.knobCcLearnGesture.move(event);
      if (this.moveOrganDrawbarDrag(event)) return;
      if (this.moveVelocityRangeDrag(event)) return;
      this.moveKnobDrag(event);
    });
    modal.addEventListener('pointerup', (event) => {
      this.endOrganDrawbarDrag(event);
      this.endVelocityRangeDrag(event);
      this.knobCcLearnGesture.end(event);
      this.endKnobDrag(event);
    });
    modal.addEventListener('pointercancel', (event) => {
      this.endOrganDrawbarDrag(event);
      this.endVelocityRangeDrag(event);
      this.knobCcLearnGesture.end(event);
      this.endKnobDrag(event);
    });
    if ((pageKind() === 'module-rotary' || kind === 'module-organ') && moduleNumber === 7) {
      modal.addEventListener('pointerdown', (event) => {
        const button = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('[data-module-rotary-speed]') : null;
        const learnTarget = button ? this.ccLearnTargetForRotarySpeed(button) : null;
        if (button && learnTarget) this.startRotarySpeedLearn(event, button, learnTarget);
      });
    }
    if (kind === 'module-settings' && moduleNumber !== null) {
      modal.addEventListener('pointerdown', (event) => {
        const button = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>(
            '[data-module-modulation-mode="lfo"], [data-module-modulation-mode="pan"], [data-module-modulation-mode="tremolo"]',
          ) : null;
        if (!button || (event.pointerType === 'mouse' && event.button !== 0)) return;
        const mode = button.dataset.moduleModulationMode;
        if (!isModuleModulationIntensityMode(mode)) return;
        this.moduleModulationIntensityHoldGesture.start(event, () => {
          this.suppressNextModuleModulationClick = button;
          window.setTimeout(() => {
            if (this.suppressNextModuleModulationClick === button) {
              this.suppressNextModuleModulationClick = null;
            }
          }, 900);
          const input = modal.querySelector<HTMLInputElement>(
            `[data-module-modulation-intensity="${mode}"]`,
          );
          if (input) this.showKnobFocus(input);
        });
      });
      modal.addEventListener('pointerdown', (event) => {
        const button = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('[data-module-noise]') : null;
        const noiseKind = button?.dataset.moduleNoise;
        if (!button || button.disabled || !isModuleNoiseKind(noiseKind) || (event.pointerType === 'mouse' && event.button !== 0)) return;
        // Desktop (Windows / macOS antigo): o volume abre no clique direito, não segurando o esquerdo.
        if (this.desktopRuntime && event.pointerType === 'mouse') return;
        // Segurar Pedal Noise ou Release Noise abre o volume dele, como no iPad.
        this.moduleModulationIntensityHoldGesture.start(event, () => {
          this.suppressNextNoiseClick = button;
          window.setTimeout(() => {
            if (this.suppressNextNoiseClick === button) this.suppressNextNoiseClick = null;
          }, 900);
          const input = modal.querySelector<HTMLInputElement>(`[data-module-noise-volume="${noiseKind}"]`);
          if (input) this.showKnobFocus(input);
        });
      });
      if (this.desktopRuntime) {
        // Clique direito em Pedal Noise, Release Noise ou Felt abre o knob de volume.
        modal.addEventListener('contextmenu', (event) => {
          const button = event.target instanceof Element
            ? event.target.closest<HTMLButtonElement>('[data-module-noise]') : null;
          const noiseKind = button?.dataset.moduleNoise;
          if (!button || button.disabled || !isModuleNoiseKind(noiseKind)) return;
          event.preventDefault();
          event.stopPropagation();
          const input = modal.querySelector<HTMLInputElement>(`[data-module-noise-volume="${noiseKind}"]`);
          if (input) this.showKnobFocus(input);
        });
      }
      modal.addEventListener('pointermove', (event) => this.moduleModulationIntensityHoldGesture.move(event));
      modal.addEventListener('pointerup', (event) => this.moduleModulationIntensityHoldGesture.end(event));
      modal.addEventListener('pointercancel', (event) => this.moduleModulationIntensityHoldGesture.end(event));
      // Segurar as divisões do arpejo abre o menu "Rate livre" (no mouse é o clique direito).
      modal.addEventListener('pointerdown', (event) => {
        const divisions = event.target instanceof Element ? event.target.closest('[data-arpeggiator-divisions]') : null;
        if (!divisions || event.pointerType === 'mouse') return;
        const { clientX, clientY } = event;
        this.arpeggiatorRateMenuHoldGesture.start(event, () => {
          this.suppressNextArpeggiatorDivisionClick = true;
          window.setTimeout(() => { this.suppressNextArpeggiatorDivisionClick = false; }, 900);
          this.showArpeggiatorRateMenu(clientX, clientY);
        });
      });
      modal.addEventListener('pointermove', (event) => this.arpeggiatorRateMenuHoldGesture.move(event));
      modal.addEventListener('pointerup', (event) => this.arpeggiatorRateMenuHoldGesture.end(event));
      modal.addEventListener('pointercancel', (event) => this.arpeggiatorRateMenuHoldGesture.end(event));
      modal.addEventListener('pointerdown', (event) => {
        const button = moduleNumber === 7 && event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('[data-module-rotary-toggle]') : null;
        if (!button || (event.pointerType === 'mouse' && event.button !== 0)) return;
        this.startCcControlLearn(event, button, this.ccLearnTargetForRotaryToggle(), true);
      });
      modal.addEventListener('pointerdown', (event) => {
        const button = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('button[data-module-setting-action="toggle-voice-mode"]')
          : null;
        if (!button || (event.pointerType === 'mouse' && event.button !== 0)) return;
        if (!this.desktopRuntime) {
          this.voiceModeHoldGesture.start(event, () => {
            this.suppressNextVoiceModeClick = true;
            window.setTimeout(() => { this.suppressNextVoiceModeClick = false; }, 900);
            this.openChildModal('module-voice-mode', moduleNumber, button);
          });
        }
      });
      modal.addEventListener('pointermove', (event) => this.voiceModeHoldGesture.move(event));
      modal.addEventListener('pointerup', (event) => this.voiceModeHoldGesture.end(event));
      modal.addEventListener('pointercancel', (event) => this.voiceModeHoldGesture.end(event));
    }
    if (kind === 'module-synth' && moduleNumber === 8) {
      modal.addEventListener('pointerdown', (event) => {
        const button = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('[data-synth-preset]')
          : null;
        const slot = Number(button?.dataset.synthPreset);
        if (!button || !Number.isInteger(slot) || (event.pointerType === 'mouse' && event.button !== 0)) return;
        if (!this.desktopRuntime) {
          this.synthPresetHoldGesture.start(event, () => {
            this.suppressNextSynthPresetClick = slot;
            window.setTimeout(() => {
              if (this.suppressNextSynthPresetClick === slot) this.suppressNextSynthPresetClick = 0;
            }, 900);
            this.openChildModal('synth-preset-name', slot, button);
          });
        }
      });
      modal.addEventListener('pointermove', (event) => this.synthPresetHoldGesture.move(event));
      modal.addEventListener('pointerup', (event) => this.synthPresetHoldGesture.end(event));
      modal.addEventListener('pointercancel', (event) => this.synthPresetHoldGesture.end(event));
    }
    if (pageKind() === 'module-delay' && moduleNumber !== null) {
      modal.addEventListener('pointerdown', (event) => {
        const target = event.target;
        const button = target instanceof Element ? target.closest<HTMLButtonElement>('[data-module-delay-tap]') : null;
        if (!button || (event.pointerType === 'mouse' && event.button !== 0)) return;
        event.preventDefault();
        this.tapModuleDelay(modal, moduleNumber, event.timeStamp);
        if (!this.desktopRuntime) {
          this.knobCcLearnGesture.start(event, () => {
            this.openCcLearn({ kind: 'module-control', moduleNumber, control: 'delay:tap', label: 'Tap do Delay' }, button);
          });
        }
      });
    }
    if (kind === 'app-settings') {
      modal.addEventListener('pointerdown', (event) => {
        const target = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('[data-setting-view="keyboard"]')
          : null;
        if (!target || (event.pointerType === 'mouse' && event.button !== 0)) return;
        if (!this.desktopRuntime) {
          this.keyboardSettingsHoldGesture.start(event, () => {
            this.suppressNextKeyboardViewClick = true;
            window.setTimeout(() => { this.suppressNextKeyboardViewClick = false; }, 500);
            this.openChildModal('keyboard-settings', null, target);
          });
        }
      });
      modal.addEventListener('pointermove', (event) => this.keyboardSettingsHoldGesture.move(event));
      modal.addEventListener('pointerup', (event) => this.keyboardSettingsHoldGesture.end(event));
      modal.addEventListener('pointercancel', (event) => this.keyboardSettingsHoldGesture.end(event));
    }
    if ((kind === 'sound-selection' || kind === 'module-settings') && moduleNumber !== null) {
      modal.addEventListener('pointerdown', (event) => {
        const button = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('button[data-fixed-sound-id]')
          : null;
        const soundId = button?.dataset.fixedSoundId;
        if (!button || !soundId || !this.installedFixedSoundIds.has(soundId) || this.isLockedLibrarySound(soundId)) return;
        if (event.pointerType === 'mouse' && event.button !== 0) return;
        if (!this.desktopRuntime) {
          this.fixedSoundHoldGesture.start(event, () => {
            this.suppressNextFixedSoundClick = true;
            window.setTimeout(() => { this.suppressNextFixedSoundClick = false; }, 650);
            this.openLibrarySoundSheet(soundId);
          });
        }
      });
      modal.addEventListener('pointermove', (event) => this.fixedSoundHoldGesture.move(event));
      modal.addEventListener('pointerup', (event) => this.fixedSoundHoldGesture.end(event));
      modal.addEventListener('pointercancel', (event) => this.fixedSoundHoldGesture.end(event));

      modal.addEventListener('pointerdown', (event) => {
        const button = event.target instanceof Element
          ? event.target.closest<HTMLButtonElement>('button[data-user-soundfont-id], button[data-module-favorite-id], button[data-preset-favorite-id]')
          : null;
        if (!button || (event.pointerType === 'mouse' && event.button !== 0)) return;
        if (!this.desktopRuntime) {
          this.userSoundfontHoldGesture.start(event, () => {
            this.suppressNextUserSoundfontClick = true;
            window.setTimeout(() => { this.suppressNextUserSoundfontClick = false; }, 900);
            if (button.dataset.presetFavoriteId) this.showPresetFavoriteRemoveConfirmation(modal, button);
            else if (button.dataset.moduleFavoriteId) this.showModuleFavoriteRemoveConfirmation(modal, button);
            else this.showUserSoundfontRemoveConfirmation(modal, button);
          });
        }
      });
      modal.addEventListener('pointermove', (event) => this.userSoundfontHoldGesture.move(event));
      modal.addEventListener('pointerup', (event) => this.userSoundfontHoldGesture.end(event));
      modal.addEventListener('pointercancel', (event) => this.userSoundfontHoldGesture.end(event));
    }
    const unlockForm = modal.querySelector<HTMLFormElement>('.library-unlock-form');
    unlockForm?.addEventListener('submit', event => {
      event.preventDefault();
      void this.submitLibraryUnlock(unlockForm, modal);
    });
    modal.addEventListener('change', (event) => {
      const input = event.target;
      if (kind === 'app-settings-record' && input instanceof HTMLInputElement && input.dataset.recordSource) {
        // Pelo menos uma fonte fica ligada; gravando, nada muda.
        if (this.recordingController?.recording) { input.checked = !input.checked; return; }
        const sources = setRecordSource(Number(input.dataset.recordSource), input.checked);
        for (const box of modal.querySelectorAll<HTMLInputElement>('[data-record-source]')) {
          box.checked = (sources & Number(box.dataset.recordSource)) !== 0;
        }
        return;
      }
      if (kind === 'module-synth' && moduleNumber === 8 && input instanceof HTMLInputElement && input.checked && input.dataset.synthOption) {
        this.updateSynthParameter(input);
        return;
      }
      if (kind === 'sound-selection' && input instanceof HTMLInputElement && input.matches('[data-user-sf2-file]')) {
        void this.importUserSoundfont(modal, input);
        return;
      }
      if (kind === 'effect-pad' && moduleNumber !== null && input instanceof HTMLInputElement && input.matches('[data-effect-audio-file]')) {
        void this.importEffectAudio(modal, moduleNumber, input);
        return;
      }
      if (kind === 'user' && input instanceof HTMLInputElement && input.matches('[data-user-profile-file]')) {
        void this.previewUserProfilePhoto(modal, input);
        return;
      }
      if ((kind === 'preset-name' || kind === 'bank-name') && input instanceof HTMLInputElement
          && input.matches('[data-preset-transfer-file]')) {
        const file = input.files?.[0];
        input.value = '';
        const bankId = kind === 'bank-name' ? this.pendingBankEdit : this.activeBank;
        if (file && bankId) {
          void this.importPresetTransfer(modal, kind === 'bank-name' ? 'bank' : 'preset', bankId, moduleNumber, file);
        }
        return;
      }
      if ((kind === 'user' || kind === 'app-settings') && input instanceof HTMLInputElement && input.matches('[data-player-backup-file]')) {
        const file = input.files?.[0];
        if (file) void this.restorePlayerBackup(modal, file);
        return;
      }
      if ((kind === 'module-velocity' || kind === 'module-filter-velocity' || kind === 'module-amp-curve') && moduleNumber !== null && input instanceof HTMLInputElement && input.matches('[data-velocity-fixed-value]')) {
        this.setFixedModuleVelocity(
          modal, moduleNumber, Number(input.value),
          curveSettingKey(kind),
        );
        this.markPlayerStateChanged();
        return;
      }
      if (kind === 'module-filter-velocity' && moduleNumber !== null && input instanceof HTMLInputElement && input.matches('[data-filter-velocity-cutoff]')) {
        this.updateFilterVelocityCutoff(modal, input, moduleNumber);
        this.markPlayerStateChanged();
        return;
      }
      if (kind === 'about' || kind === 'app-settings' || kind === 'app-settings-midi' || kind === 'app-settings-audio') this.handleAppSettingsChange(event);
      if (kind === 'organ-map-keyboard' && input instanceof HTMLSelectElement && input.matches('[data-organ-manual]')) {
        this.setOrganManualInput(input.dataset.organManual === 'lower', Number(input.value));
      }
      if ((kind === 'module-settings' || kind === 'module-voice-mode') && moduleNumber !== null) {
        this.handleModuleSettingsChange(event, moduleNumber);
      }
    });
    modal.addEventListener('input', (event) => {
      const input = event.target;
      if (!(input instanceof HTMLInputElement)) return;
      if (kind === 'module-view' && input.matches('[data-module-view]')) {
        setModuleView({ ...moduleView(), [input.dataset.moduleView as ModuleViewOption]: input.checked });
        this.schedulePlayerStateSave();
        return;
      }
      if ((kind === 'appearance-background' || kind === 'appearance-fader' || kind === 'appearance-modules') && input.matches('[data-appearance-custom]')) {
        this.chooseAppearanceColor(modal, appearanceTarget(kind), input.value);
        return;
      }
      if (kind === 'cc-learn' && input.matches('[data-cc-limit]')) {
        const endpoint = input.dataset.ccLimit;
        if (endpoint !== 'minimum' && endpoint !== 'maximum') return;
        this.pendingCcLimitEndpoint = endpoint;
        const value = Math.round(boundedNumber(input.value, 0, 100, 100) * 10) / 10;
        if (endpoint === 'minimum') {
          this.pendingCcMinimumPercent = value;
          if (value > this.pendingCcMaximumPercent) this.pendingCcMaximumPercent = value;
        } else {
          this.pendingCcMaximumPercent = value;
          if (value < this.pendingCcMinimumPercent) this.pendingCcMinimumPercent = value;
        }
        this.renderPendingCcLimits(modal);
        return;
      }
      if ((kind === 'module-settings' || kind === 'module-synth' || kind === 'module-voice-mode')
          && moduleNumber !== null && input.matches('[data-glide-time]')) {
        this.updateGlideControl(modal, input, moduleNumber);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null && moduleNumber !== 8
          && input.matches('[data-module-velocity-limit], [data-module-velocity-floor]')) {
        this.updateModuleVelocityLimit(input, moduleNumber);
      }
      if (kind === 'module-settings' && moduleNumber !== null && input.matches('[data-module-modulation-rate]')) {
        this.updateModuleModulationRate(input, moduleNumber);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null
          && input.matches('[data-module-modulation-intensity]')) {
        this.updateModuleModulationIntensity(input, moduleNumber);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null && input.matches('[data-module-noise-volume]')) {
        this.updateModuleNoiseVolume(input, moduleNumber);
        return;
      }
      if (kind === 'module-amp-curve' && moduleNumber !== null && input.matches('[data-amp-depth]')) {
        this.updateModuleAmpDepth(modal, input, moduleNumber);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null && input.matches('[data-module-gain]')) {
        this.updateModuleGain(input, moduleNumber);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null && input.matches('[data-module-sustain]')) {
        this.updateModuleSustain(input, moduleNumber);
        return;
      }
      if (kind === 'module-settings' && moduleNumber !== null && hasNoiseControls(moduleNumber)
          && input.matches('[data-module-tuning], [data-module-low-cut]')) {
        this.updateModulePitchControl(input, moduleNumber);
        return;
      }
      if (kind === 'module-synth' && moduleNumber === 8 && input.matches('[data-synth-parameter]')) {
        this.updateSynthParameter(input);
      } else if (pageKind() === 'module-arpeggiator' && moduleNumber !== null && input.matches('[data-pattern-kind="arpeggiator"]')) {
        this.updateArpeggiatorParameter(input, moduleNumber);
      } else if (pageKind() === 'module-trance-gate' && moduleNumber !== null && input.matches('[data-trance-gate-parameter]')) {
        this.updateTranceGateParameter(input, moduleNumber);
      } else if (kind === 'module-settings' && moduleNumber !== null && input.matches('[data-module-envelope]')) {
        this.updateModuleEnvelopeControl(modal, input, moduleNumber);
      } else if ((kind === 'module-settings' || kind === 'module-env-filter') && moduleNumber !== null && input.matches('[data-module-cutoff]')) {
        this.updateModuleCutoffControl(modal, input, moduleNumber);
        // `input` dispara durante o movimento. Sem esta sincronização o valor
        // só chegava ao motor no `change`, depois que o fader era solto.
        this.scheduleNativeEngineSync();
      } else if (kind === 'module-filter-velocity' && moduleNumber !== null && input.matches('[data-filter-velocity-cutoff]')) {
        this.updateFilterVelocityCutoff(modal, input, moduleNumber);
        this.scheduleNativeEngineSync();
      } else if (kind === 'metronome' && input.matches('[data-metronome-signature]')) {
        const numeratorInput = modal.querySelector<HTMLInputElement>('[data-metronome-signature="numerator"]');
        const denominatorInput = modal.querySelector<HTMLInputElement>('[data-metronome-signature="denominator"]');
        const numerator = Number(numeratorInput?.value);
        const denominator = Number(denominatorInput?.value);
        if (Number.isFinite(numerator) && Number.isFinite(denominator)) {
          this.setMetronomeSignature(numerator, denominator);
        }
      } else if (input.matches('[data-module-favorite-name-input]') && moduleNumber !== null) {
        const label = modal.querySelector<HTMLElement>('[data-module-favorite-label]');
        const timbre = this.getActivePresetState()?.modules[moduleNumber - 1]?.timbreName ?? '';
        if (label) label.textContent = favoriteLabel(this.moduleFavorites.length,
          (input.value.trim() || timbre.trim()).slice(0, 40) || 'Favorito');
      } else if (input.matches('[data-preset-name-input]')) {
        const preview = modal.querySelector<HTMLElement>('.preset-name-editor__preview .player-preset-button__label');
        if (preview) preview.textContent = input.value || 'Preset';
      } else if (input.matches('[data-effect-name-input]')) {
        const preview = modal.querySelector<HTMLElement>('.effect-pad-editor__preview-button span');
        if (preview) preview.textContent = input.value || `FX ${moduleNumber ?? ''}`;
      } else if (kind === 'effect-pad' && input.matches('[data-effect-pad-volume]')) {
        this.updateEffectPadVolumeControl(modal, input);
      } else if (kind === 'glide-config' && moduleNumber !== null && input.matches('[data-glide-velocity-threshold]')) {
        this.updateGlideVelocity(modal, moduleNumber, (settings) => {
          settings.glideVelocityThreshold = Number(input.value);
        });
      } else if ((kind === 'module-velocity' || kind === 'module-filter-velocity' || kind === 'module-amp-curve') && moduleNumber !== null && input.matches('[data-velocity-fixed-value]')) {
        this.setFixedModuleVelocity(
          modal, moduleNumber, Number(input.value),
          curveSettingKey(kind),
        );
      } else if (kind === 'password-reset' && input.matches('[data-new-password], [data-confirm-new-password]')) {
        const password = modal.querySelector<HTMLInputElement>('[data-new-password]');
        const confirmation = modal.querySelector<HTMLInputElement>('[data-confirm-new-password]');
        const save = modal.querySelector<HTMLButtonElement>('[data-modal-action="save-password-reset"]');
        if (save) save.disabled = !password || !confirmation || password.value.length < 8 || confirmation.value.length < 8;
      } else if (kind === 'user-name' && input.matches('[data-user-name-input]')) {
        const save = modal.querySelector<HTMLButtonElement>('[data-modal-action="save-user-name"]');
        if (save) save.disabled = input.value.trim().length === 0;
      }
      if (pageKind() === 'module-eq' && moduleNumber !== null && input.matches('[data-module-eq-q]')) {
        this.updateModuleEqQ(modal, input, moduleNumber);
      }
      if ((pageKind() === 'module-compressor' || pageKind() === 'module-reverb' || pageKind() === 'module-delay' || pageKind() === 'module-rotary' || pageKind() === 'module-organ' || pageKind() === 'module-chorus' || pageKind() === 'module-wah' || pageKind() === 'module-phaser' || pageKind() === 'module-amp' || pageKind() === 'module-lofi' || pageKind() === 'module-env-filter') && moduleNumber !== null && input.matches('[data-module-effect-control]')) {
        this.updateModuleEffectControl(modal, input, moduleNumber);
      }
    });
    modal.addEventListener('keydown', this.handleModalKeydown);

    const screen = requiredElement<HTMLElement>(this.root, '.player-screen');
    screen.setAttribute('aria-hidden', 'true');
    this.root.append(modal);
    this.modal = modal;
    this.mountEditorKeyboards(modal);
    if (moduleNumber !== null) this.startEqSpectrum(modal, moduleNumber);
    if (kind === 'module-settings' && moduleNumber !== null) this.renderVocoderPage(modal, moduleNumber);
    // Barra de páginas com rolagem: a aba lembrada aparece já à vista.
    modal.querySelector<HTMLElement>('.module-settings-pages [role="tablist"] button.is-selected')
      ?.scrollIntoView({ block: 'nearest', inline: 'center' });
    this.bindModuleSettingsScrollbar(modal);
    if (kind === 'module-settings' && moduleNumber !== null && this.modulePerformanceSection) {
      this.showModulePerformancePage(modal, moduleNumber, this.modulePerformanceSection);
    }
    if (kind === 'app-settings') {
      const selector = modal.querySelector<HTMLSelectElement>('[data-setting="compatibility-mode"]');
      if (selector) selector.value = String(this.compatibilityMode);
    }
    if (kind === 'app-settings' || kind === 'app-settings-midi' || kind === 'app-settings-audio' || kind === 'module-settings' || kind === 'organ-map-keyboard') {
      this.enhanceAppSelects(modal);
    }
    if (!this.desktopRuntime && !mobilePlayer) {
      this.tabletInputKeyboardController = new TabletInputKeyboardController(modal);
      this.tabletInputKeyboardController.mount();
      if (kind === 'tempo-edit') {
        const input = modal.querySelector<HTMLInputElement>('[data-tempo-input]');
        if (input) this.tabletInputKeyboardController.openFor(input);
      }
      if (kind === 'user-name') {
        const input = modal.querySelector<HTMLInputElement>('[data-user-name-input]');
        if (input) this.tabletInputKeyboardController.openFor(input);
      }
      if (kind === 'bank-name') {
        const input = modal.querySelector<HTMLInputElement>('[data-bank-name-input]');
        if (input) this.tabletInputKeyboardController.openFor(input);
      }
      if (kind === 'effect-bank-name') {
        const input = modal.querySelector<HTMLInputElement>('[data-effect-bank-name-input]');
        if (input) this.tabletInputKeyboardController.openFor(input);
      }
    }
    if (kind === 'tracks') {
      this.tracksPanelController = new TracksPanelController(
        modal,
        this.trackLibrary,
        {
          initialPlaylistId: this.tracksActivePlaylistId,
          getPlaybackSnapshot: () => this.trackTransport?.getSnapshot() ?? this.trackPlaybackSnapshot,
          onActivePlaylistChanged: (id) => this.setActiveTracksPlaylist(id),
          autoEnabled: this.tracksAutoEnabled,
          loopEnabled: this.tracksLoopEnabled,
          onAutoEnabledChanged: (enabled) => this.setTracksAutoEnabled(enabled),
          onLoopEnabledChanged: (enabled) => this.setTracksLoopEnabled(enabled),
          onVisibleTracksChanged: (tracks) => this.updateVisibleTrackSequence(tracks),
          loopClickEnabled: this.loopClickEnabled,
          onLoopPlaylistChanged: (isLoop) => this.setLoopPlaylistSelected(isLoop),
          onLoopClickChanged: (enabled) => {
            this.loopClickEnabled = enabled;
            this.trackTransport?.setLoopClickEnabled(enabled);
            this.markPlayerStateChanged();
          },
          onTrackSelected: (track) => this.selectTrack(track),
          onTrackPlayToggled: (track) => { void this.trackTransport?.playTrackNow(track); },
          onTracksDeleting: (tracks) => this.deleteStoredTracks(tracks),
          onRecordingExport: (track, format) => exportRecording(track, format),
          onRecordingDelete: (track) => this.deleteRecordingTrack(track),
          isLibraryUnlocked: () => this.libraryUnlock.unlocked,
          downloadCatalogLoop: (url) => fetchCatalogLoop(url),
          onAddMusicRequested: () => {
            if (!hookKeysNative.audioPicker.isAvailable()) return false;
            void this.importTracksFromNativePicker();
            return true;
          },
        },
      );
      this.tracksPanelController.mount();
    } else if (kind === 'output-volume') {
      this.outputFaderController = new OutputFaderPanelController(
        modal,
        this.outputLevels,
        this.outputEnabled,
        () => {
          this.renderOutputLevels();
          this.applyMusicOutput();
          this.markPlayerStateChanged();
        },
        (bus, trigger) => this.openCcLearn({ kind: 'output-volume', bus }, trigger),
      );
      this.outputFaderController.mount();
    }
    if (kind === 'sound-selection') {
      this.syncSoundDownloadButtons(modal);
      void this.renderSoundLibraryTotals(modal);
    }
    const userName = modal.querySelector<HTMLElement>('[data-user-name]');
    const immediateUserName = this.account.name?.trim() || this.account.email;
    if (userName) userName.textContent = immediateUserName;
    const userPhotoFallback = modal.querySelector<HTMLElement>('[data-user-photo-fallback]');
    if (userPhotoFallback) userPhotoFallback.textContent = initialsFor(immediateUserName);
    if (kind === 'user-name') {
      const input = requiredElement<HTMLInputElement>(modal, '[data-user-name-input]');
      input.value = this.account.name?.trim() || '';
      const apply = modal.querySelector<HTMLButtonElement>('[data-modal-action="save-user-name"]');
      if (apply) apply.disabled = input.value.length === 0;
      if (this.desktopRuntime) input.focus();
      else this.tabletInputKeyboardController?.openFor(input);
    }
    if (kind === 'preset-name') {
      const input = requiredElement<HTMLInputElement>(modal, '[data-preset-name-input]');
      input.value = presetState?.name ?? 'Preset';
      const preview = requiredElement<HTMLElement>(modal, '.preset-name-editor__preview .player-preset-button__label');
      preview.textContent = input.value;
    } else if (kind === 'synth-preset-name') {
      const input = requiredElement<HTMLInputElement>(modal, '[data-synth-preset-name-input]');
      const originalName = input.value;
      // Como o TextField do BronzeNativeSynthPresetEditor: abre sem foco nem seleção.
      modal.addEventListener('input', () => updateSynthPresetPreview(modal, originalName));
    } else if (kind === 'bank-name') {
      // O TextField do editor do banco (Swift) abre sem foco.
      requiredElement<HTMLInputElement>(modal, '[data-bank-name-input]');
    } else if (kind === 'effect-bank-name') {
      const input = requiredElement<HTMLInputElement>(modal, '[data-effect-bank-name-input]');
      if (this.desktopRuntime) input.focus();
    } else if (kind === 'effect-pad') {
      const preview = requiredElement<HTMLElement>(modal, '.effect-pad-editor__preview-button span');
      const input = modal.querySelector<HTMLInputElement>('[data-effect-name-input]');
      if (input) {
        input.value = effectPadState?.name ?? `FX ${moduleNumber ?? ''}`;
        preview.textContent = input.value;
      }
      const volumeInput = modal.querySelector<HTMLInputElement>('[data-effect-pad-volume]');
      volumeInput?.addEventListener('dblclick', () => {
        volumeInput.value = String(EFFECT_PAD_MAX_DB);
        this.updateEffectPadVolumeControl(modal, volumeInput);
      });
    } else if (kind === 'cc-learn') {
      modal.querySelector<HTMLButtonElement>('[data-modal-action="confirm-cc-learn"]')?.focus();
    } else if (kind !== 'tempo-edit' || this.desktopRuntime) {
      const firstAction = modal.querySelector<HTMLButtonElement>('.player-modal__back-button')
        ?? modal.querySelector<HTMLButtonElement>('.player-modal__actions button:not(:disabled)');
      firstAction?.focus({ preventScroll: true });
    }
    if (kind === 'app-settings-midi') {
      void this.midiInput.requestAccess().then(() => this.refreshMidiDeviceOptions(modal));
    } else if (kind === 'app-settings-audio') {
      void this.refreshAudioDeviceOptions(modal);
      void this.refreshAudioInputOptions(modal);
    } else if (kind === 'module-settings') {
      void this.midiInput.requestAccess().then(() => this.refreshModuleMidiOptions(modal, moduleNumber));
    } else if (kind === 'sound-selection' && moduleState?.category === 'user') {
      void this.renderUserSoundfonts(modal);
    } else if (kind === 'sound-selection') {
      this.showCurrentLibrarySound(modal);
    } else if (kind === 'user') {
      void this.loadUserDevices(modal);
      void this.loadUserProfile(modal);
    }
  }

  private async loadUserProfile(modal: HTMLElement): Promise<void> {
    try {
      const profile = await this.onlineAccount().getProfile();
      if (modal.isConnected) this.renderUserProfile(modal, profile);
    } catch {
      const created = modal.querySelector<HTMLElement>('[data-user-created]');
      if (created) created.textContent = 'Data da conta indisponível sem conexão.';
    }
  }

  private async makePlayerBackup(modal: HTMLElement, button: HTMLButtonElement): Promise<void> {
    const message = modal.querySelector<HTMLElement>('[data-user-profile-message]');
    button.disabled = true;
    if (message) message.textContent = 'Preparando backup...';
    this.saveActivePresetState();
    try {
      const zip = await writePortableBackup(this.createBackupState(), this.soundLibrary, this.effectAudioLibrary, this.trackLibrary);
      const result = { saved: await hookKeysNative.savePortableBackup(zip, portableBackupName), fileName: portableBackupName };
      if (!modal.isConnected) return;
      if (message) message.textContent = result.saved
        ? `Backup salvo em ${result.fileName}.`
        : 'Salvamento do backup cancelado.';
    } catch (error) {
      const detail = nativeErrorMessage(error);
      if (message) {
        message.textContent = detail === 'backup_file_too_large'
          ? 'O backup ficou maior que 16 MB.'
          : detail && !detail.includes('_')
            ? detail
            : 'Não foi possível salvar o backup.';
      }
    } finally {
      if (button.isConnected) button.disabled = false;
    }
  }

  private portableBackupBusy = false;
  private presetTransferBusy = false;

  private setPresetTransferBusy(modal: HTMLElement, busy: boolean): void {
    this.presetTransferBusy = busy;
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-preset-transfer-actions] button')) button.disabled = busy;
  }

  /** Export preset / Exportar banco: a ZIP with the presets and the user SF2s, without MIDI mappings. */
  private async exportPresetTransfer(modal: HTMLElement, kind: PresetTransferKind, bankId: BankId,
    presetNumber: number | null): Promise<void> {
    if (this.presetTransferBusy) return;
    const message = (text: string) => setPresetTransferMessage(modal, text);
    const bank = this.bankStates.get(bankId);
    if (!bank) return;
    if (bankId === this.activeBank) this.saveActivePresetState();
    const preset = presetNumber === null ? null : bank.presets[presetNumber - 1];
    if (kind === 'preset' && !preset) return;
    this.setPresetTransferBusy(modal, true);
    try {
      message('Criando o arquivo…');
      const slots = kind === 'preset' ? [transferSlot(preset)] : bank.presets.map(transferSlot);
      const zip = await writePresetTransfer(kind, slots, kind === 'bank'
        ? { name: bank.name || bankId, faderMode: bank.faderMode, masterVolumes: [...bank.masterVolumes] } : null, this.soundLibrary);
      const fileName = presetTransferFileName(kind, kind === 'bank' ? bank.name || bankId : slots[0]?.name ?? 'Preset');
      const saved = await hookKeysNative.savePortableBackup(zip, fileName);
      message(saved ? `${fileName} exportado. Os mapeamentos MIDI não vão no arquivo.` : 'Exportação cancelada.');
    } catch (error) {
      message('Não foi possível exportar. ' + (error instanceof Error ? error.message : ''));
    } finally {
      if (modal.isConnected) this.setPresetTransferBusy(modal, false);
      else this.presetTransferBusy = false;
    }
  }

  /** Import preset / Importar banco. A preset whose timbre is locked (library
   * not unlocked) or missing is not loaded, and the message says why. */
  private async importPresetTransfer(modal: HTMLElement, kind: PresetTransferKind, bankId: BankId,
    presetNumber: number | null, file: File): Promise<void> {
    if (this.presetTransferBusy || (kind === 'preset' && presetNumber === null)) return;
    let message = (text: string) => setPresetTransferMessage(modal, text);
    this.setPresetTransferBusy(modal, true);
    let archive: Awaited<ReturnType<typeof readPresetTransfer>> | undefined;
    try {
      message('Lendo o arquivo…');
      archive = await readPresetTransfer(file);
      if (archive.kind !== kind) {
        throw new Error(archive.kind === 'bank'
          ? 'Este arquivo é de um banco. Use Importar banco no menu do banco.'
          : 'Este arquivo é de um preset. Use Import preset no menu do preset.');
      }
      const source = archive;
      const permitted = new Set(this.availableOfficialSounds.map(sound => sound.id));
      const installed = await this.soundLibrary.listInstalledFixedIds().catch(() => new Set<string>());
      const users = new Set((await this.soundLibrary.listUser()).map(user => 'user:' + user.id));
      const soundName = (ref: string) => ref.startsWith('user:')
        ? (source.assets.get(ref)?.name ?? ref.slice(5)).replace(/\.sf2$/i, '')
        : this.soundCatalog.get(ref.slice(6))?.name ?? ref.slice(6);
      const reasons: (string | null)[] = source.presets.map((slot) => {
        const refs = transferSlotSounds(slot);
        const locked = refs.filter(ref => ref.startsWith('fixed:') && !permitted.has(ref.slice(6)));
        if (locked.length) {
          return (this.libraryUnlock.unlocked ? 'timbre fora da biblioteca: ' : 'precisa da biblioteca desbloqueada: ')
            + locked.map(soundName).join(', ');
        }
        const lost = refs.filter(ref => ref.startsWith('user:') && !users.has(ref) && !source.assets.has(ref));
        return lost.length ? 'o SF2 do usuário não veio no arquivo: ' + lost.map(soundName).join(', ') : null;
      });
      const label = (index: number) => `${String(index + 1).padStart(2, '0')} ${source.presets[index]?.name ?? ''}`.trim();
      if (kind === 'preset' && reasons[0]) {
        message(`O preset "${source.presets[0]?.name}" não foi carregado: ${reasons[0]}.`);
        return;
      }
      if (reasons.every(Boolean)) {
        message('Nenhum preset deste banco foi carregado: ' + reasons.map((reason, i) => `${label(i)} (${reason})`).join('; ') + '.');
        return;
      }
      const accepted = source.presets.map((_, index) => !reasons[index]);
      const needed = new Set(source.presets.flatMap((slot, index) => accepted[index] ? transferSlotSounds(slot) : []));
      const downloads = [...needed].filter(ref => ref.startsWith('fixed:') && !installed.has(ref.slice(6)));
      const refused = reasons.flatMap((reason, i) => reason ? [`${label(i)} (${reason})`] : []);
      const prompt = (kind === 'preset'
        ? `Substituir o ${presetSlotLabel(bankId, presetNumber ?? 1)} pelo preset "${source.presets[0]?.name}"?`
        : `Substituir os presets do Banco ${bankId} pelo banco "${source.bank?.name || 'importado'}"?`)
        + ' Os mapeamentos MIDI deste lugar continuam como estão.'
        + (downloads.length ? ' Timbres a baixar: ' + downloads.slice(0, 6).map(soundName).join(', ') + (downloads.length > 6 ? '…' : '.') : '')
        + (refused.length ? ` Não serão carregados (${refused.length}): ${refused.join('; ')}.` : '');
      if (!modal.isConnected || !window.confirm(prompt)) { message('Importação cancelada.'); return; }
      const failures = new Map<string, string>();
      for (const ref of needed) {
        if (!ref.startsWith('user:') || users.has(ref)) continue;
        const asset = source.assets.get(ref);
        try {
          if (!asset || !await hasStorageFor(asset.entry.uncompressedSize)) throw new Error('sem espaço');
          await this.soundLibrary.addUser(asset.name.replace(/\.sf2$/i, ''), await source.extract(ref), ref.slice(5));
          users.add(ref);
        } catch { failures.set(ref, 'não foi possível guardar o SF2 ' + soundName(ref)); }
      }
      for (const ref of downloads) {
        const sound = this.soundCatalog.get(ref.slice(6));
        try {
          if (!sound) throw new Error('Timbre indisponível.');
          message('Baixando ' + sound.name + '…');
          await this.soundLibraryEngine.install(sound.id);
          this.installedFixedSoundIds.add(sound.id);
        } catch { failures.set(ref, 'não foi possível baixar ' + soundName(ref)); }
      }
      source.presets.forEach((slot, index) => {
        if (!accepted[index]) return;
        const failed = transferSlotSounds(slot).map(ref => failures.get(ref)).filter(Boolean);
        if (!failed.length) return;
        accepted[index] = false;
        refused.push(`${label(index)} (${failed.join(', ')})`);
      });
      if (!accepted.some(Boolean)) {
        message((kind === 'preset' ? `O preset "${source.presets[0]?.name}" não foi carregado: ` : 'Nenhum preset foi carregado: ')
          + refused.join('; ') + '.');
        return;
      }
      this.saveActivePresetState();
      const state = this.createSavedPlayerState() as { banks?: Record<string, { name?: string; faderMode?: string;
        masterVolumes?: number[]; presets?: unknown[] } | null> };
      const target = state.banks?.[bankId];
      if (!target?.presets) throw new Error('Banco indisponível.');
      const place = (slot: TransferSlot, index: number) => {
        const { name, colorIndex, modules } = slot;
        target.presets![index] = { ...slot, name: name.slice(0, 20) || 'Preset', colorIndex,
          modules: modules.map(module => ({ ...module, midiInputId: null })) };
      };
      if (kind === 'preset') {
        const slot = source.presets[0];
        if (slot) place(slot, (presetNumber ?? 1) - 1);
      } else {
        source.presets.forEach((slot, index) => { if (accepted[index]) place(slot, index); });
        if (source.bank?.name) target.name = source.bank.name;
        if (source.bank && isFaderBehaviorMode(storedFaderMode(source.bank.faderMode))) {
          target.faderMode = storedFaderMode(source.bank.faderMode);
        }
        if (source.bank?.masterVolumes.length === MODULE_COUNT) target.masterVolumes = [...source.bank.masterVolumes];
      }
      if (bankId === this.activeBank) {
        if (this.liveMidiEnabled) this.nativePresetTransitionPending = true;
        this.soundfontSelectionRevision += 1;
        this.cancelNoteLearn();
        this.preparePatternPlaybackForPresetTransition();
      }
      this.applySavedPlayerState(state);
      this.restoreActivePresetState();
      this.updateVisibleView();
      this.markPlayerStateChanged();
      this.flushPlayerStateSave(true);
      // Reopen the menu with the imported name and color, so OK does not write the old ones back.
      if (kind === 'preset') {
        const button = this.root.querySelector<HTMLElement>(`.player-preset-button[data-preset="${presetNumber}"]`);
        if (button && presetNumber !== null) this.openModal('preset-name', presetNumber, button);
      } else {
        const button = this.root.querySelector<HTMLElement>(`[data-action="show-bank"][data-bank="${bankId}"]`);
        if (button) this.openBankNameEditor(bankId, button);
      }
      if (this.modal) {
        const reopened = this.modal;
        message = (text: string) => setPresetTransferMessage(reopened, text);
      }
      message((kind === 'preset' ? `Preset "${source.presets[0]?.name}" importado.` : `Banco "${source.bank?.name || bankId}" importado.`)
        + (refused.length ? ` Não foram carregados (${refused.length}): ${refused.join('; ')}.` : ''));
    } catch (error) {
      message('Não foi possível importar. ' + (error instanceof Error ? error.message : ''));
    } finally {
      await archive?.close();
      if (modal.isConnected) this.setPresetTransferBusy(modal, false);
      this.presetTransferBusy = false;
    }
  }

  private async importPortableBackup(modal: HTMLElement, file: File): Promise<void> {
    if (this.portableBackupBusy) return;
    this.portableBackupBusy = true;
    const buttons = modal.querySelectorAll<HTMLButtonElement>('[data-modal-action="make-backup"],[data-modal-action="restore-backup"]');
    const message = modal.querySelector<HTMLElement>('[data-user-profile-message]');
    const status = (value: string) => { if (message) message.textContent = value; };
    const quotaError = (error: unknown) => error instanceof Error && /quota|out of space|storage full|no space/i.test(error.name + ' ' + error.message);
    buttons.forEach(button => { button.disabled = true; });
    let archive: Awaited<ReturnType<typeof readPortableBackup>> | undefined;
    try {
      status('Lendo o backup…');
      archive = await readPortableBackup(file);
      const state = archive.state;
      const refs = backupSoundIDs(state);
      const available = new Set<string>();
      for (const id of await this.soundLibrary.listInstalledFixedIds()) available.add('fixed:' + id);
      for (const user of await this.soundLibrary.listUser()) available.add('user:' + user.id);
      const missing = [...refs].filter(ref => ref.startsWith('fixed:') && !available.has(ref));
      const permitted = new Set(this.availableOfficialSounds.map(sound => 'fixed:' + sound.id));
      const downloadable = missing.filter(ref => permitted.has(ref));
      const soundName = (ref: string) => this.soundCatalog.get(ref.slice(6))?.name ?? ref.slice(6);
      const prompt = 'Restaurar os bancos, presets e configurações deste backup?'
        + (state.playlistLibrary ? ' As playlists e os áudios atuais serão substituídos.' : '')
        + (downloadable.length ? ' Timbres a baixar: ' + downloadable.slice(0, 6).map(soundName).join(', ')
          + (downloadable.length > 6 ? '…' : '.') : '')
        + (missing.length > downloadable.length ? ' Alguns timbres precisam da biblioteca desbloqueada.' : '')
        + (missing.length ? ' Presets cujo timbre não puder ser baixado serão ignorados.' : '');
      if (!modal.isConnected || !window.confirm(prompt)) { status('Importação cancelada.'); return; }
      const songs = new Map<string, File>();
      for (const track of state.playlistLibrary?.tracks ?? []) {
        songs.set(track.id, await archive.extract('track:' + track.id));
      }
      const skippedFX = new Set<string>();
      const effects: { bank: EffectBankId; slot: number; file: File | null }[] = [];
      const pads = isRecord(state.effectPads) ? state.effectPads : {};
      // Read and verify the embedded audio before changing the live FX assignments.
      for (const [bank, slots] of Object.entries(pads)) {
        if (!Array.isArray(slots) || !EFFECT_BANK_IDS.includes(bank as EffectBankId) || bank === '1') continue;
        for (let index = 0; index < slots.length; index++) {
          const id = 'fx:' + bank + ':' + (index + 1), asset = archive.assets.get(id);
          if (asset && !await hasStorageFor(asset.entry.uncompressedSize)) { skippedFX.add(id); continue; }
          effects.push({ bank: bank as EffectBankId, slot: index + 1, file: asset ? await archive.extract(id) : null });
        }
      }
      for (const ref of refs) {
        if (!ref.startsWith('user:') || available.has(ref)) continue;
        const asset = archive.assets.get(ref);
        if (!asset || !await hasStorageFor(asset.entry.uncompressedSize)) continue;
        const bytes = await archive.extract(ref);
        try {
          await this.soundLibrary.addUser(asset.name.replace(/\.sf2$/i, ''), bytes, ref.slice(5));
          available.add(ref);
        } catch (error) { if (!quotaError(error)) throw error; }
      }
      const size = (ref: string) => this.soundCatalog.get(ref.slice(6))?.byteSize ?? 0;
      for (const ref of downloadable.sort((a, b) => size(a) - size(b))) {
        const sound = this.soundCatalog.get(ref.slice(6));
        if (!sound) continue;
        status('Baixando ' + sound.name + '…');
        try {
          await this.soundLibraryEngine.install(sound.id);
          this.installedFixedSoundIds.add(sound.id);
          available.add(ref);
        } catch { continue; }
      }
      try { await this.effectAudioLibrary.restoreSlots(effects); }
      catch (error) {
        if (!quotaError(error)) throw error;
        // IndexedDB rolls the whole batch back. Apply smaller slots independently.
        for (const change of effects.sort((a, b) => (a.file?.size ?? 0) - (b.file?.size ?? 0))) {
          try { await this.effectAudioLibrary.restoreSlots([change]); }
          catch (retry) {
            if (!quotaError(retry)) throw retry;
            skippedFX.add('fx:' + change.bank + ':' + change.slot);
          }
        }
      }
      this.saveActivePresetState();
      const previous = this.createSavedPlayerState();
      const merged = restoreAvailablePresets(state, previous, available);
      if (isRecord(previous) && isRecord(previous.effectPads) && isRecord(merged.state.effectPads)) {
        for (const ref of skippedFX) {
          const [, bank, slot] = ref.split(':');
          if (!bank || !slot) continue;
          const before = previous.effectPads[bank], after = merged.state.effectPads[bank];
          if (Array.isArray(before) && Array.isArray(after)) after[Number(slot) - 1] = before[Number(slot) - 1];
        }
      }
      if (state.playlistLibrary) {
        const oldTracks = await this.trackLibrary.list();
        const ids = await this.trackLibrary.restoreLibrary(state.playlistLibrary, songs);
        this.trackTransport?.removeTracks(oldTracks.map(track => track.id));
        merged.state.tracksActivePlaylistId = ids.get(String(state.tracksActivePlaylistId)) ?? null;
        merged.state.tracksSelectedId = ids.get(String(state.tracksSelectedId)) ?? null;
      }
      this.applySavedPlayerState(merged.state);
      this.drummer?.restoreBackup(state.appleDrummer);
      if (isRecord(state.moduleView)) setModuleView(normalizeModuleView(state.moduleView));
      if (state.playlistLibrary) {
        await this.restoreSongSelection(merged.state.tracksSelectedId);
        await Promise.all([this.tracksPanelController?.refreshLibrary(), this.splitTracksController?.refreshLibrary()]);
      }
      for (const pad of effects) this.disposeEffectPadAudio(pad.bank + ':' + pad.slot);
      await this.restoreEffectAudioAssignments();
      this.restoreActivePresetState(); this.renderActivePadBank(); this.renderActiveEffectBank();
      this.updateVisibleView(); this.markPlayerStateChanged(); this.flushPlayerStateSave(true);
      status('Backup importado.' + (merged.skipped.length ? ' Presets ignorados por falta de timbre (' + merged.skipped.length + '): ' + merged.skipped.join(', ') + '.' : '')
        + (skippedFX.size ? ' Efeitos preservados por falta de espaço: ' + skippedFX.size + '.' : ''));
    } catch (error) { status('Não foi possível importar o backup. ' + (error instanceof Error ? error.message : '')); }
    finally {
      await archive?.close();
      this.portableBackupBusy = false;
      buttons.forEach(button => { button.disabled = false; });
    }
  }

  private async restorePlayerBackup(modal: HTMLElement, file: File): Promise<void> {
    if (file.name.toLowerCase().endsWith('.zip')) { await this.importPortableBackup(modal, file); return; }
    const message = modal.querySelector<HTMLElement>('[data-user-profile-message]');
    const button = modal.querySelector<HTMLButtonElement>('[data-modal-action="restore-backup"]');
    if (!button) return;
    button.disabled = true;
    if (message) message.textContent = 'Restaurando backup...';
    try {
      const state = await this.playerBackup.restore(file);
      if (!modal.isConnected) return;
      this.applySavedPlayerState(state);
      if (isRecord(state)) this.drummer?.restoreBackup(state.appleDrummer);
      if (isRecord(state) && isRecord(state.moduleView)) setModuleView(normalizeModuleView(state.moduleView));
      const restorePlan = await new PresetBackupPlanner(this.soundCatalog, this.soundLibrary).createPlan(state);
      this.missingUserSoundfonts = restorePlan.missingUserSoundfonts;
      this.restoreActivePresetState();
      this.renderActivePadBank();
      this.renderActiveEffectBank();
      this.updateVisibleView();
      this.syncNativeEngine();
      this.markPlayerStateChanged();
      const permitted = new Set(this.availableOfficialSounds.map(sound => sound.id));
      this.pendingBackupDownloads = restorePlan.fixedSoundsToDownload.filter(sound => permitted.has(sound.id));
      if (message) {
        const missingUserCount = restorePlan.missingUserSoundfonts.length;
        message.textContent = missingUserCount > 0
          ? `Backup restaurado. Ainda faltam ${missingUserCount} timbre(s) User; abra um módulo e adicione os arquivos novamente.`
          : 'Backup restaurado.';
      }
      if (this.pendingBackupDownloads.length > 0) {
        this.openChildModal('backup-download', null, button);
      }
    } catch {
      if (message) message.textContent = 'Não foi possível restaurar o backup agora.';
    } finally {
      if (button.isConnected) button.disabled = false;
    }
  }

  private renderUserProfile(modal: HTMLElement, profile: AccountProfile): void {
    const name = profile.name.trim() || profile.email;
    this.account.name = profile.name.trim();
    const nameElement = modal.querySelector<HTMLElement>('[data-user-name]');
    const createdElement = modal.querySelector<HTMLElement>('[data-user-created]');
    const fallback = modal.querySelector<HTMLElement>('[data-user-photo-fallback]');
    const image = modal.querySelector<HTMLImageElement>('[data-user-photo]');
    if (nameElement) nameElement.textContent = name;
    if (createdElement) {
      const date = profile.createdAt ? new Date(profile.createdAt) : null;
      createdElement.textContent = date && !Number.isNaN(date.getTime())
        ? `Conta criada em ${date.toLocaleDateString('pt-BR')}`
        : 'Data de criação indisponível';
    }
    if (fallback) fallback.textContent = initialsFor(name);
    if (image) {
      image.src = profile.photoDataUrl || '';
      image.hidden = !profile.photoDataUrl;
    }
    if (fallback) fallback.hidden = Boolean(profile.photoDataUrl);
  }

  private async saveUserProfileName(modal: HTMLElement, button: HTMLButtonElement): Promise<void> {
    const input = modal.querySelector<HTMLInputElement>('[data-user-name-input]');
    const message = modal.querySelector<HTMLElement>('[data-user-name-message]');
    const name = input?.value.replace(/\s+/g, ' ').trim() ?? '';
    if (!input || !name) {
      if (message) message.textContent = 'Digite o nome do usuário.';
      return;
    }
    if (!navigator.onLine) {
      if (message) message.textContent = 'Sem conexão com a internet.';
      return;
    }
    button.disabled = true;
    if (message) message.textContent = 'Salvando nome...';
    try {
      const profile = await this.onlineAccount().saveProfileName(name);
      this.account.name = profile.name;
      if (!modal.isConnected) return;
      this.returnToPreviousModal();
    } catch (error) {
      if (message) {
        message.textContent = !navigator.onLine || (error instanceof ApiError && error.status === 0)
          ? 'Sem conexão com a internet.'
          : 'Não foi possível atualizar o nome.';
      }
      if (button.isConnected) button.disabled = false;
    }
  }

  private async previewUserProfilePhoto(modal: HTMLElement, input: HTMLInputElement): Promise<void> {
    const file = input.files?.[0];
    input.value = '';
    if (!file) return;
    const message = modal.querySelector<HTMLElement>('[data-user-profile-message]');
    if (message) message.textContent = 'Preparando prévia...';
    try {
      const image = await loadProfilePhoto(file);
      if (!modal.isConnected) return;
      const preview = modal.querySelector<HTMLElement>('[data-user-photo-preview]');
      const canvas = modal.querySelector<HTMLCanvasElement>('[data-user-photo-canvas]');
      const editor = modal.querySelector<HTMLElement>('[data-user-photo-crop]');
      if (!preview || !canvas || !editor) return;
      this.userPhotoCrop = { image, canvas, zoom: 1, offsetX: 0, offsetY: 0, drag: null };
      this.bindUserProfilePhotoCrop(editor);
      this.renderUserProfilePhotoCrop();
      preview.hidden = false;
      if (message) message.textContent = '';
      modal.querySelector<HTMLButtonElement>('[data-modal-action="save-user-photo"]')?.focus();
    } catch {
      if (message) message.textContent = 'Não foi possível abrir esta imagem.';
    }
  }

  private closeUserProfilePhotoPreview(modal: HTMLElement, chooseAgain = false): void {
    const preview = modal.querySelector<HTMLElement>('[data-user-photo-preview]');
    if (preview) preview.hidden = true;
    this.userPhotoCrop = null;
    if (chooseAgain) modal.querySelector<HTMLInputElement>('[data-user-profile-file]')?.click();
  }

  private bindUserProfilePhotoCrop(editor: HTMLElement): void {
    const canvas = this.userPhotoCrop?.canvas;
    if (!canvas) return;
    canvas.onpointerdown = (event) => {
      if (!this.userPhotoCrop) return;
      canvas.setPointerCapture(event.pointerId);
      this.userPhotoCrop.drag = { pointerId:event.pointerId, x:event.clientX, y:event.clientY };
      canvas.classList.add('is-dragging');
    };
    canvas.onpointermove = (event) => {
      const state = this.userPhotoCrop;
      if (!state?.drag || state.drag.pointerId !== event.pointerId) return;
      const rect = canvas.getBoundingClientRect();
      state.offsetX += (event.clientX - state.drag.x) * canvas.width / Math.max(1, rect.width);
      state.offsetY += (event.clientY - state.drag.y) * canvas.height / Math.max(1, rect.height);
      state.drag.x = event.clientX;
      state.drag.y = event.clientY;
      this.renderUserProfilePhotoCrop();
    };
    const endDrag = (event: PointerEvent) => {
      if (this.userPhotoCrop?.drag?.pointerId !== event.pointerId) return;
      this.userPhotoCrop.drag = null;
      canvas.classList.remove('is-dragging');
    };
    canvas.onpointerup = endDrag;
    canvas.onpointercancel = endDrag;
    editor.querySelectorAll<HTMLButtonElement>('[data-user-photo-zoom]').forEach((button) => {
      button.onclick = () => {
        const state = this.userPhotoCrop;
        if (!state) return;
        const previous = state.zoom;
        state.zoom = button.dataset.userPhotoZoom === 'in'
          ? Math.min(4, state.zoom * 1.18)
          : Math.max(1, state.zoom / 1.18);
        const ratio = state.zoom / previous;
        state.offsetX *= ratio;
        state.offsetY *= ratio;
        this.renderUserProfilePhotoCrop();
      };
    });
  }

  private renderUserProfilePhotoCrop(): void {
    const state = this.userPhotoCrop;
    if (!state) return;
    const { canvas, image } = state;
    const context = canvas.getContext('2d');
    if (!context) return;
    const diameter = canvas.height * .68;
    const radius = diameter / 2;
    const scale = Math.max(diameter / image.naturalWidth, diameter / image.naturalHeight) * state.zoom;
    const width = image.naturalWidth * scale;
    const height = image.naturalHeight * scale;
    state.offsetX = Math.min(Math.max(state.offsetX, radius - width / 2), width / 2 - radius);
    state.offsetY = Math.min(Math.max(state.offsetY, radius - height / 2), height / 2 - radius);
    context.fillStyle = '#090604';
    context.fillRect(0, 0, canvas.width, canvas.height);
    context.drawImage(
      image,
      canvas.width / 2 + state.offsetX - width / 2,
      canvas.height / 2 + state.offsetY - height / 2,
      width,
      height,
    );
  }

  private async saveUserProfilePhoto(modal: HTMLElement, button: HTMLButtonElement): Promise<void> {
    const imageDataUrl = createProfilePhotoCrop(this.userPhotoCrop);
    const message = modal.querySelector<HTMLElement>('[data-user-profile-message]');
    if (!imageDataUrl.startsWith('data:image/')) return;
    if (!navigator.onLine) {
      if (message) message.textContent = 'Sem conexão com a internet.';
      return;
    }
    const cancel = modal.querySelector<HTMLButtonElement>('[data-modal-action="cancel-user-photo"]');
    button.disabled = true;
    if (cancel) cancel.disabled = true;
    button.textContent = 'Salvando...';
    if (message) message.textContent = 'Salvando foto...';
    try {
      const profile = await this.onlineAccount().saveProfilePhoto(imageDataUrl);
      if (!modal.isConnected) return;
      this.renderUserProfile(modal, profile);
      this.closeUserProfilePhotoPreview(modal);
      if (message) message.textContent = 'Foto atualizada.';
    } catch (error) {
      if (message) {
        message.textContent = !navigator.onLine || (error instanceof ApiError && error.status === 0)
          ? 'Sem conexão com a internet.'
          : 'Não foi possível atualizar a foto.';
      }
    } finally {
      if (button.isConnected) {
        button.disabled = false;
        button.textContent = 'Usar esta foto';
      }
      if (cancel?.isConnected) cancel.disabled = false;
    }
  }

  private handleUserSoundfontAction(modal: HTMLElement, action: string): void {
    if (modal.dataset.userSf2Importing === 'true') return;
    if (action !== 'choose-file' && action !== 'name') return;
    const fileInput = modal.querySelector<HTMLInputElement>('[data-user-sf2-file]');
    if (!fileInput) return;
    // Contagem guardada no render: o seletor de arquivo precisa abrir ainda dentro do toque.
    if (userSoundfontLimitReached(Number(modal.dataset.userSf2Count ?? 0), this.libraryUnlock.unlocked)) {
      const message = modal.querySelector<HTMLElement>('[data-user-sf2-load-status]');
      if (message) message.textContent = LOCKED_USER_SOUNDFONT_MESSAGE;
      return;
    }
    fileInput.value = '';
    delete fileInput.dataset.restoreSoundfontId;
    delete fileInput.dataset.soundfontName;
    // iOS only skips Foto/Tirar foto when `accept` resolves to a non-media
    // document type. Android then opens its document picker as well. Keep the
    // strict extension-only filter on desktop, where octet-stream is displayed
    // as unrelated executable extensions by the Windows picker.
    fileInput.accept = Capacitor.isNativePlatform() ? 'application/octet-stream,.sf2' : '.sf2';
    fileInput.click();
  }

  private async importUserSoundfont(modal: HTMLElement, input: HTMLInputElement): Promise<void> {
    if (modal.dataset.userSf2Importing === 'true') return;
    const file = input.files?.[0];
    const restoredId = input.dataset.restoreSoundfontId;
    const restoredName = input.dataset.soundfontName?.trim().slice(0, 120) ?? '';
    const fileName = file ? withoutSoundfontExtension(file.name).trim().slice(0, 120) : '';
    const name = restoredId && restoredName ? restoredName : fileName;
    input.value = '';
    delete input.dataset.restoreSoundfontId;
    delete input.dataset.soundfontName;
    if (!file || !name) return;
    const message = modal.querySelector<HTMLElement>('[data-user-sf2-load-status]');
    if (!file.name.toLowerCase().endsWith('.sf2')) {
      if (message) message.textContent = 'Escolha um arquivo SF2.';
      return;
    }
    if (!restoredId && userSoundfontLimitReached(Number(modal.dataset.userSf2Count ?? 0), this.libraryUnlock.unlocked)) {
      if (message) message.textContent = LOCKED_USER_SOUNDFONT_MESSAGE;
      return;
    }
    modal.dataset.userSf2Importing = 'true';
    const buttons = [...modal.querySelectorAll<HTMLButtonElement>('[data-user-sf2-action]')];
    const previouslyDisabled = buttons.map(button => button.disabled);
    buttons.forEach(button => { button.disabled = true; });
    modal.setAttribute('aria-busy', 'true');
    if (message) message.textContent = 'Adicionando SF2… Aguarde.';
    try {
      await this.soundLibrary.addUser(name, file, restoredId);
      if (restoredId) {
        this.missingUserSoundfonts = this.missingUserSoundfonts.filter(({ id }) => id !== restoredId);
      }
      if (!modal.isConnected) return;
      await this.renderUserSoundfonts(modal);
      const libraryMessage = modal.querySelector<HTMLElement>('[data-user-sf2-load-status]');
      if (libraryMessage) libraryMessage.textContent = `${name} adicionado. Toque no timbre para selecionar neste módulo.`;
    } catch {
      if (message) message.textContent = 'Não foi possível adicionar este SF2.';
    } finally {
      delete modal.dataset.userSf2Importing;
      modal.removeAttribute('aria-busy');
      buttons.forEach((button, index) => { button.disabled = previouslyDisabled[index] ?? false; });
    }
  }

  private async renderUserSoundfonts(modal: HTMLElement): Promise<void> {
    const list = modal.querySelector<HTMLElement>('[data-user-sf2-list]');
    if (!list) return;
    try {
      const soundfonts = await this.soundLibrary.listUser();
      if (!modal.isConnected) return;
      this.renderSoundLibraryTotals(modal, soundfonts);
      modal.dataset.userSf2Count = String(soundfonts.length);
      const count = modal.querySelector<HTMLElement>('[data-user-sf2-count]');
      if (count) {
        count.hidden = this.libraryUnlock.unlocked;
        count.textContent = `${soundfonts.length}/${LOCKED_USER_SOUNDFONT_LIMIT}`;
      }
      const selectedTimbreId = this.currentModalModuleNumber === null
        ? null
        : this.getActivePresetState()?.modules[this.currentModalModuleNumber - 1]?.timbreId ?? null;
      const installedMarkup = soundfonts.map((soundfont) => {
        const selected = selectedTimbreId === `user:${soundfont.id}`;
        return `
            <button class="${selected ? 'is-current-timbre' : ''}" type="button" data-user-soundfont-id="${escapeMarkup(soundfont.id)}" data-user-soundfont-name="${escapeMarkup(soundfont.name)}" style="--user-sf2-color-a:${USER_SOUNDFONT_COLOR};--user-sf2-color-b:${USER_SOUNDFONT_COLOR}" aria-current="${selected}">
              <strong>${escapeMarkup(soundfont.name)}</strong>
              <small>${escapeMarkup(withoutSoundfontExtension(soundfont.fileName))}</small>
            </button>
          `;
      }).join('');
      const missingMarkup = this.missingUserSoundfonts.map((soundfont) => `
        <button class="is-missing" type="button" data-missing-user-soundfont-id="${escapeMarkup(soundfont.id)}" data-missing-user-soundfont-name="${escapeMarkup(soundfont.name)}">
          <strong>${escapeMarkup(soundfont.name)}</strong>
          <small>Arquivo não encontrado</small>
        </button>
      `).join('');
      list.innerHTML = installedMarkup || missingMarkup
        ? installedMarkup + missingMarkup
        : '<p>Nenhum SF2 adicionado.</p>';
    } catch {
      list.innerHTML = '<p>Não foi possível carregar seus SF2.</p>';
    }
  }

  // Sair da conta pede confirmação: o botão fica no alto da janela do User e
  // um toque errado tirava a pessoa do app no meio do show.
  private showLogoutConfirmation(): void {
    const modal = this.modal;
    if (!modal) return;
    modal.querySelector('[data-logout-confirmation]')?.remove();
    const confirmation = document.createElement('section');
    confirmation.className = 'user-sf2-remove-confirmation logout-confirmation';
    confirmation.dataset.logoutConfirmation = '';
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.setAttribute('aria-label', 'Confirmar saída da conta');
    confirmation.innerHTML = `
      <div>
        <small>Bronze Keys</small>
        <strong>Sair da conta?</strong>
        <p>Os timbres baixados e os presets continuam neste aparelho. Para voltar, é só entrar de novo.</p>
        <span>
          <button type="button" data-action="cancel-logout">Cancelar</button>
          <button type="button" data-action="confirm-logout">Sair</button>
        </span>
      </div>
    `;
    modal.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-action="cancel-logout"]')?.focus();
  }

  private showUserSoundfontRemoveConfirmation(modal: HTMLElement, button: HTMLButtonElement): void {
    const id = button.dataset.userSoundfontId;
    const name = button.dataset.userSoundfontName;
    if (!id || !name) return;
    modal.querySelector('[data-user-sf2-remove-confirmation]')?.remove();
    const confirmation = document.createElement('section');
    confirmation.className = 'user-sf2-remove-confirmation';
    confirmation.dataset.userSf2RemoveConfirmation = '';
    confirmation.dataset.userSoundfontId = id;
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.innerHTML = `
      <div>
        <small>SF2 do usuário</small>
        <strong>Remover ${escapeMarkup(name)}?</strong>
        <p>O timbre será apagado deste dispositivo e retirado dos presets que o utilizam.</p>
        <span>
          <button type="button" data-user-sf2-remove-choice="cancel">Cancelar</button>
          <button type="button" data-user-sf2-remove-choice="confirm">Remover</button>
        </span>
      </div>
    `;
    modal.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-user-sf2-remove-choice="cancel"]')?.focus();
  }

  private async removeUserSoundfont(modal: HTMLElement, id: string, button: HTMLButtonElement): Promise<void> {
    button.disabled = true;
    try {
      if (!await this.soundLibrary.removeUser(id)) throw new Error('soundfont_not_found');
      const reference = `user:${id}`;
      for (const bank of this.bankStates.values()) {
        for (const preset of bank.presets) {
          for (const moduleIndex of moduleIndices) {
            const module = preset.modules[moduleIndex];
            if (!module || module.timbreId !== reference) continue;
            module.settings = settingsForSoundSelection(module.settings, false);
            module.timbreId = null;
            module.timbreName = moduleEmptySoundName(moduleIndex + 1);
            module.timbreColor = null;
          }
        }
      }
      this.nativeLoadedTimbres.fill(null);
    this.nativeBankSignature = '';
      modal.querySelector('[data-user-sf2-remove-confirmation]')?.remove();
      this.restoreActivePresetState();
      this.markPlayerStateChanged();
      await this.renderUserSoundfonts(modal);
    } catch {
      button.disabled = false;
      const message = modal.querySelector<HTMLElement>('[data-user-sf2-message]');
      if (message) message.textContent = 'Não foi possível remover este SF2.';
    }
  }

  private async renderSoundLibraryTotals(
    modal: HTMLElement,
    knownUserSoundfonts?: Awaited<ReturnType<SoundLibraryStore['listUser']>>,
  ): Promise<void> {
    try {
      const userSoundfonts = knownUserSoundfonts ?? await this.soundLibrary.listUser();
      if (!modal.isConnected) return;
      const userBytes = userSoundfonts.reduce((total, soundfont) => total + soundfont.size, 0);
      const officialBytes = this.availableOfficialSounds.reduce(
        (total, sound) => total + (sound.sf2ObjectKey ? sound.byteSize ?? 0 : 0),
        0,
      );
      const libraryTotal = modal.querySelector<HTMLElement>('[data-sound-library-size]');
      if (libraryTotal) libraryTotal.textContent = `Total - ${formatSoundfontTotal(officialBytes + userBytes)}`;
      const userTotal = modal.querySelector<HTMLElement>('[data-user-sf2-total]');
      if (userTotal) userTotal.textContent = `Total - ${formatSoundfontTotal(userBytes)}`;
      this.syncDownloadAllButton(modal);
    } catch {
      // Mantém o valor visual inicial quando o armazenamento local não responder.
    }
  }

  // Andamento do download na faixa do topo. Vale para um timbre sozinho e
  // para a biblioteca inteira do "Baixar tudo".
  private showBackgroundDownload(name: string, percent: number | null): void {
    const banner = this.root.querySelector<HTMLElement>('[data-track-download]');
    const transport = this.root.querySelector<HTMLElement>('.track-transport');
    if (!banner || !transport) return;
    banner.hidden = false;
    transport.hidden = true;
    const label = banner.querySelector<HTMLElement>('[data-track-download-name]');
    if (label && label.textContent !== name) label.textContent = name;
    const bounded = percent === null ? null : Math.max(0, Math.min(100, Math.round(percent)));
    banner.style.setProperty('--download-progress', `${bounded ?? 0}%`);
    const output = banner.querySelector<HTMLOutputElement>('[data-track-download-percent]');
    const text = bounded === null ? '...' : `${bounded}%`;
    if (output && output.value !== text) output.value = text;
  }

  private hideBackgroundDownload(): void {
    const banner = this.root.querySelector<HTMLElement>('[data-track-download]');
    const transport = this.root.querySelector<HTMLElement>('.track-transport');
    if (banner) banner.hidden = true;
    if (transport) transport.hidden = false;
  }

  private renderActiveSoundDownloadsBanner(): void {
    this.refreshLibrarySoundSheet();
    this.renderLibraryDownloadStatus();
    const entries = [...this.activeSoundDownloads.values()];
    const active = entries.find((entry) => entry.state === 'downloading') ?? entries[0];
    if (!active) {
      this.hideBackgroundDownload();
      return;
    }
    const label = entries.length > 1 ? `${active.sound.name} (1/${entries.length})` : active.sound.name;
    this.showBackgroundDownload(label, active.percentage);
  }

  // A janela do timbre (Baixar / Selecionar / Apagar) por cima da biblioteca, igual ao Mac (desktop e Android).
  private openLibrarySoundSheet(soundId: string): void {
    const modal = this.modal;
    if (!modal || !this.showingSoundLibrary()) return;
    this.selectedCatalogSoundId = soundId;
    this.librarySoundSheetId = soundId;
    this.librarySoundSheetError = '';
    let sheet = modal.querySelector<HTMLElement>('[data-library-sound-sheet]');
    if (!sheet) {
      sheet = document.createElement('div');
      sheet.className = 'library-sound-sheet';
      sheet.dataset.librarySoundSheet = '';
      sheet.addEventListener('click', (event) => {
        event.stopPropagation();
        const button = event.target instanceof Element ? event.target.closest<HTMLButtonElement>('button[data-sheet-action]') : null;
        if (button && !button.disabled) void this.handleLibrarySoundSheetAction(button.dataset.sheetAction ?? '');
      });
      sheet.addEventListener('contextmenu', (event) => { event.preventDefault(); event.stopPropagation(); });
      modal.appendChild(sheet);
    }
    sheet.dataset.signature = '';
    this.refreshLibrarySoundSheet();
  }

  private closeLibrarySoundSheet(): void {
    this.librarySoundSheetId = null;
    this.modal?.querySelector('[data-library-sound-sheet]')?.remove();
  }

  private refreshLibrarySoundSheet(): void {
    const sheet = this.modal?.querySelector<HTMLElement>('[data-library-sound-sheet]');
    const soundId = this.librarySoundSheetId;
    if (!sheet || !soundId) return;
    const sound = this.soundCatalog.get(soundId);
    if (!sound) {
      this.closeLibrarySoundSheet();
      return;
    }
    const installed = this.installedFixedSoundIds.has(soundId);
    const state = this.activeSoundDownloads.get(soundId)?.state ?? null;
    const signature = `${soundId}|${installed}|${state}|${this.librarySoundSheetError}`;
    if (sheet.dataset.signature !== signature) {
      sheet.dataset.signature = signature;
      sheet.innerHTML = createLibrarySoundSheetMarkup(sound, installed, state, this.librarySoundSheetError);
    }
    this.renderLibraryDownloadStatus();
  }

  private async handleLibrarySoundSheetAction(action: string): Promise<void> {
    const soundId = this.librarySoundSheetId;
    const moduleNumber = this.currentModalModuleNumber;
    if (action === 'back') {
      this.closeLibrarySoundSheet();
      return;
    }
    if (action === 'cancel-download') {
      this.cancelAllSoundDownloads();
      return;
    }
    if (!soundId) return;
    const sound = this.soundCatalog.get(soundId);
    if (!sound) return;
    if (action === 'download') {
      if (this.activeSoundDownloads.has(soundId)) return;
      this.librarySoundSheetError = '';
      this.activeSoundDownloads.set(soundId, {
        sound, percentage: 0, abort: new AbortController(), state: 'queued', source: 'manual',
      });
      this.refreshLibrarySoundSheet();
      this.renderActiveSoundDownloadsBanner();
      this.syncSoundDownloadButtons();
      void this.processSoundDownloadQueue();
      return;
    }
    if (action === 'select' && moduleNumber !== null && this.installedFixedSoundIds.has(soundId)) {
      this.closeLibrarySoundSheet();
      const tile = this.modal?.querySelector<HTMLButtonElement>(`[data-fixed-sound-id="${CSS.escape(soundId)}"]`) ?? undefined;
      void this.selectFixedSound(moduleNumber, soundId, tile, this.showingVocoderLibrary());
      return;
    }
    if (action === 'remove') {
      try {
        await this.removeInstalledFixedSound(soundId);
        this.librarySoundSheetError = '';
      } catch {
        this.librarySoundSheetError = 'Não foi possível apagar este timbre.';
      }
      if (this.modal) {
        this.syncSoundDownloadButtons(this.modal);
        this.syncDownloadAllButton(this.modal);
        void this.renderSoundLibraryTotals(this.modal);
      }
      this.refreshLibrarySoundSheet();
    }
  }

  // Cancelar (como no Mac): para o timbre baixando e tira os que estão na fila.
  private cancelAllSoundDownloads(): void {
    this.soundDownloadBatchIds = null;
    for (const [id, entry] of [...this.activeSoundDownloads]) {
      entry.abort.abort();
      if (entry.state === 'queued') this.activeSoundDownloads.delete(id);
    }
    this.syncSoundDownloadButtons();
    this.syncDownloadAllButton();
    this.renderActiveSoundDownloadsBanner();
    this.refreshLibrarySoundSheet();
  }

  // Barra de download do Mac: no topo da biblioteca e dentro da janela do timbre que está baixando.
  private renderLibraryDownloadStatus(): void {
    if (!this.modal || !this.showingSoundLibrary()) return;
    const entries = [...this.activeSoundDownloads.entries()];
    const current = entries.find(([, entry]) => entry.state === 'downloading') ?? entries[0];
    const header = this.currentModalKind === 'sound-selection' ? this.modal.querySelector<HTMLElement>('.player-modal__header') : null;
    const sheetSlot = this.modal.querySelector<HTMLElement>('[data-library-sound-sheet] [data-sheet-status]');
    const slots: HTMLElement[] = [];
    if (header) {
      let slot = header.querySelector<HTMLElement>(':scope > [data-library-download-status]');
      if (!slot) {
        slot = document.createElement('div');
        slot.dataset.libraryDownloadStatus = '';
        header.appendChild(slot);
      }
      slot.hidden = !current;
      slots.push(slot);
    }
    const headerSlot = slots[0] && header ? slots[0] : null;
    if (sheetSlot) {
      sheetSlot.hidden = !current || current[0] !== this.librarySoundSheetId;
      slots.push(sheetSlot);
    }
    if (!current) {
      header?.style.removeProperty('--library-status-h');
      return;
    }
    const [currentId, entry] = current;
    const batch = this.soundDownloadBatchIds;
    const total = batch ? batch.size : entries.length;
    const completed = batch ? [...batch].filter((id) => this.installedFixedSoundIds.has(id)).length : 0;
    const fraction = entry.percentage === null || entry.state !== 'downloading' ? null : entry.percentage / 100;
    const overall = total > 0 ? Math.min(1, (completed + (fraction ?? 0)) / total) : 0;
    const percentText = entry.saving ? 'Salvando…' : fraction === null ? 'Baixando…' : `${Math.round(fraction * 100)}%`;
    const received = entry.received ?? 0;
    const expected = entry.total ?? entry.sound.byteSize ?? 0;
    const bytesText = formatAppleBytes(received) + (expected > 0 ? ` / ${formatAppleBytes(expected)}` : '');
    for (const slot of slots) {
      if (slot.hidden) continue;
      if (!slot.firstElementChild) {
        slot.className = 'library-download-status';
        slot.innerHTML = `
          <div class="library-download-status__row">
            <span data-status-name></span><span data-status-percent></span>
            <button type="button" data-sheet-action="cancel-download" data-library-download-cancel>Cancelar</button>
          </div>
          <div class="library-download-status__bar"><i data-status-bar></i></div>
          <div class="library-download-status__row library-download-status__row--small">
            <span data-status-bytes></span><span data-status-batch></span>
          </div>
          <div class="library-download-status__bar library-download-status__bar--bronze" data-status-overall><i></i></div>
        `;
        slot.querySelector('[data-library-download-cancel]')?.addEventListener('click', (event) => {
          event.stopPropagation();
          this.cancelAllSoundDownloads();
        });
      }
      const set = (selector: string, text: string) => {
        const element = slot.querySelector<HTMLElement>(selector);
        if (element && element.textContent !== text) element.textContent = text;
      };
      set('[data-status-name]', this.soundCatalog.get(currentId)?.name ?? entry.sound.name);
      set('[data-status-percent]', percentText);
      set('[data-status-bytes]', bytesText);
      set('[data-status-batch]', total > 1 ? `${completed}/${total} timbres · Total ${Math.round(overall * 100)}%` : '');
      slot.querySelector<HTMLElement>('[data-status-bar]')?.style.setProperty('width', `${Math.round((fraction ?? 0) * 1000) / 10}%`);
      const overallBar = slot.querySelector<HTMLElement>('[data-status-overall]');
      if (overallBar) {
        overallBar.hidden = total <= 1;
        overallBar.querySelector('i')?.style.setProperty('width', `${Math.round(overall * 1000) / 10}%`);
      }
    }
    if (header && headerSlot) header.style.setProperty('--library-status-h', `${headerSlot.offsetHeight}px`);
  }

  private syncSoundDownloadButtons(container: ParentNode = this.root): void {
    for (const button of container.querySelectorAll<HTMLButtonElement>('[data-fixed-sound-id]')) {
      const soundId = button.dataset.fixedSoundId ?? '';
      if (button.hasAttribute('data-fixed-sound-locked')) continue;
      const entry = this.activeSoundDownloads.get(soundId);
      const downloading = entry?.state === 'downloading';
      const queued = entry?.state === 'queued';
      button.classList.toggle('is-downloading', downloading);
      button.classList.toggle('is-download-queued', queued);
      button.classList.toggle(
        'is-manual-download-complete',
        !entry && soundId === this.recentManualDownloadSoundId && this.installedFixedSoundIds.has(soundId),
      );
      button.style.setProperty('--fixed-sound-progress', String((entry?.percentage ?? 0) / 100));
      if (entry) {
        const status = button.querySelector<HTMLElement>('small');
        if (status) status.textContent = downloading ? 'Baixando' : 'Aguardando';
      } else {
        const installed = this.installedFixedSoundIds.has(soundId);
        button.classList.toggle('is-installed', installed);
        button.classList.toggle('is-downloadable', !installed);
        button.setAttribute('aria-label', `${this.soundCatalog.get(soundId)?.name ?? 'Timbre'}. ${installed ? 'Baixado' : 'Não baixado'}`);
        const status = button.querySelector<HTMLElement>('small');
        if (status) status.textContent = installed ? 'No dispositivo' : 'Baixar';
      }
    }
  }

  private syncDownloadAllButton(container: ParentNode = this.root): void {
    const button = container.querySelector<HTMLButtonElement>('.sound-library-download-all');
    if (!button) return;
    const batch = this.soundDownloadBatchIds;
    const active = [...this.activeSoundDownloads.entries()];
    const batchActive = batch && active.some(([id]) => batch.has(id));
    if (batchActive) {
      const completed = [...batch].filter((id) => this.installedFixedSoundIds.has(id)).length;
      const canCancel = androidCatalogStorage.isAvailable()
        && active.some(([id, entry]) => batch.has(id) && entry.source === 'batch' && !entry.abort.signal.aborted);
      button.classList.remove('is-delete');
      button.dataset.modalAction = canCancel ? 'cancel-all-sounds' : 'download-all-sounds';
      button.disabled = !canCancel;
      if (canCancel) button.textContent = `Cancelar (${completed}/${batch.size})`;
      else button.textContent = `Baixado ${completed}/${batch.size}`;
      button.setAttribute('aria-label', `${canCancel ? 'Cancelar download. ' : ''}${completed} de ${batch.size} timbres baixados`);
      return;
    }
    this.soundDownloadBatchIds = null;
    const downloadable = this.availableOfficialSounds.filter((sound) => Boolean(sound.sf2ObjectKey));
    const allDownloaded = downloadable.length > 0 && downloadable.every((sound) => this.installedFixedSoundIds.has(sound.id));
    const cancelling = active.some(([, entry]) => entry.source === 'batch' && entry.abort.signal.aborted);
    button.disabled = downloadable.length === 0 || cancelling;
    button.classList.toggle('is-delete', allDownloaded);
    button.dataset.modalAction = allDownloaded ? 'delete-all-sounds' : 'download-all-sounds';
    button.textContent = cancelling ? 'Cancelando…' : allDownloaded ? 'Apagar biblioteca' : 'Baixar tudo';
    button.removeAttribute('aria-label');
  }

  private cancelSoundDownloadBatch(modal: HTMLElement): void {
    const batch = this.soundDownloadBatchIds;
    if (!batch) return;
    this.soundDownloadBatchIds = null;
    for (const [id, entry] of this.activeSoundDownloads) {
      if (!batch.has(id) || entry.source !== 'batch') continue;
      entry.abort.abort();
      if (entry.state === 'queued') this.activeSoundDownloads.delete(id);
    }
    this.syncSoundDownloadButtons(modal);
    this.syncDownloadAllButton(modal);
    this.renderActiveSoundDownloadsBanner();
  }

  private async processSoundDownloadQueue(): Promise<void> {
    if (this.soundDownloadQueueRunning) return;
    this.soundDownloadQueueRunning = true;
    try {
      while (this.activeSoundDownloads.size > 0 && this.mounted) {
        const pair = [...this.activeSoundDownloads.entries()].find(([, entry]) => entry.state === 'queued');
        if (!pair) break;
        const [soundId, entry] = pair;
        let installed = false;
        entry.state = 'downloading';
        entry.percentage = 0;
        this.renderActiveSoundDownloadsBanner();
        this.syncSoundDownloadButtons();
        try {
          await this.soundLibraryEngine.install(soundId, (progress) => {
            entry.percentage = progress.percentage;
            entry.received = progress.receivedBytes;
            entry.total = progress.totalBytes;
            entry.saving = progress.phase === 'saving';
            this.renderActiveSoundDownloadsBanner();
            this.syncSoundDownloadButtons();
            if (this.currentModalKind === 'sound-download' && this.selectedCatalogSoundId === soundId) {
              const label = progress.percentage === null
                ? `${formatBytes(progress.receivedBytes)} baixados`
                : `${progress.percentage}%`;
              this.updateSoundDownloadProgress(progress.percentage ?? 0, label);
            }
          }, entry.abort.signal);
          this.installedFixedSoundIds.add(soundId);
          installed = true;
          if (entry.source === 'manual') this.recentManualDownloadSoundId = soundId;
          if (this.currentModalKind === 'sound-download' && this.selectedCatalogSoundId === soundId) {
            const body = this.modal?.querySelector<HTMLElement>('.player-modal__body');
            if (body) body.innerHTML = createSoundDownloadMarkup(entry.sound, true);
            const title = this.modal?.querySelector<HTMLElement>('.player-modal__header h2');
            if (title) title.textContent = 'Timbre instalado';
            this.updateSoundDownloadMessage('Download concluído.');
          }
        } catch (error) {
          if (!(error instanceof DOMException && error.name === 'AbortError')) {
            const storageFull = error instanceof Error &&
              (error.message === 'sound_storage_full' || error.name === 'QuotaExceededError');
            if (entry.source === 'batch' && storageFull) {
              this.cancelSoundDownloadBatch(this.modal ?? this.root);
              this.setStatus('Armazenamento insuficiente. Os timbres já baixados foram mantidos.');
            }
            console.error('[Bronze Keys] Falha ao baixar timbre', soundId, entry.sound.sf2ObjectKey, error);
            if (this.selectedCatalogSoundId === soundId) {
              this.updateSoundDownloadMessage(soundDownloadErrorMessage(error));
              const installButton = this.modal?.querySelector<HTMLButtonElement>('[data-modal-action="download-sound"]');
              if (installButton) {
                installButton.disabled = false;
                installButton.textContent = 'Tentar novamente';
              }
            }
          }
        } finally {
          this.activeSoundDownloads.delete(soundId);
          this.syncSoundDownloadButtons();
          this.syncDownloadAllButton();
          this.renderActiveSoundDownloadsBanner();
          this.refreshLibrarySoundSheet();
          if (installed) void this.syncNativeEngine();
        }
      }
    } finally {
      this.soundDownloadQueueRunning = false;
      if (this.activeSoundDownloads.size === 0) this.hideBackgroundDownload();
    }
  }

  private downloadAllOfficialSounds(modal: HTMLElement, button: HTMLButtonElement): void {
    const sounds = this.availableOfficialSounds.filter(
      (sound) => Boolean(sound.sf2ObjectKey) && !this.installedFixedSoundIds.has(sound.id),
    );
    if (sounds.length === 0) {
      const hasPublishedSounds = this.availableOfficialSounds.some((sound) => Boolean(sound.sf2ObjectKey));
      button.textContent = hasPublishedSounds ? 'Tudo baixado' : 'Baixar tudo';
      button.disabled = true;
      return;
    }

    const notQueued = sounds.filter((sound) => !this.activeSoundDownloads.has(sound.id));
    this.soundDownloadBatchIds = new Set(sounds.map((sound) => sound.id));
    for (const sound of notQueued) {
      this.activeSoundDownloads.set(sound.id, {
        sound, percentage: 0, abort: new AbortController(), state: 'queued', source: 'batch',
      });
    }
    this.syncSoundDownloadButtons(modal);
    this.syncDownloadAllButton(modal);
    this.renderActiveSoundDownloadsBanner();
    void this.processSoundDownloadQueue();
  }

  private showDownloadAllConfirmation(modal: HTMLElement, button: HTMLButtonElement): void {
    const sounds = this.availableOfficialSounds.filter(
      (sound) => Boolean(sound.sf2ObjectKey) && !this.installedFixedSoundIds.has(sound.id),
    );
    if (sounds.length === 0) {
      button.textContent = 'Tudo baixado';
      button.disabled = true;
      return;
    }

    const toQueue = sounds.filter((sound) => !this.activeSoundDownloads.has(sound.id));
    const knownTotalBytes = toQueue.reduce((total, sound) => total + (sound.byteSize ?? 0), 0);
    modal.querySelector('[data-download-all-confirmation]')?.remove();
    const confirmation = document.createElement('section');
    confirmation.className = 'user-sf2-remove-confirmation sound-library-download-confirmation';
    confirmation.dataset.downloadAllConfirmation = '';
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.setAttribute('aria-label', 'Confirmar download de todos os timbres');
    confirmation.innerHTML = `
      <div>
        <small>Biblioteca Bronze Keys</small>
        <strong>Baixar todos os timbres?</strong>
        <p>${toQueue.length} timbres serão adicionados à fila (cerca de ${formatBytes(knownTotalBytes)}). O download atual continuará normalmente.</p>
        <span>
          <button type="button" data-download-all-choice="cancel">Cancelar</button>
          <button type="button" data-download-all-choice="confirm">Baixar</button>
        </span>
      </div>
    `;
    modal.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-download-all-choice="cancel"]')?.focus();
  }

  private showDeleteAllConfirmation(modal: HTMLElement): void {
    const installedOfficial = this.availableOfficialSounds.filter(
      (sound) => Boolean(sound.sf2ObjectKey) && this.installedFixedSoundIds.has(sound.id),
    );
    if (installedOfficial.length === 0) return;
    const knownBytes = installedOfficial.reduce((total, sound) => total + (sound.byteSize ?? 0), 0);
    modal.querySelector('[data-delete-all-confirmation]')?.remove();
    const confirmation = document.createElement('section');
    confirmation.className = 'user-sf2-remove-confirmation sound-library-download-confirmation';
    confirmation.dataset.deleteAllConfirmation = '';
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.setAttribute('aria-label', 'Confirmar apagar toda a biblioteca');
    confirmation.innerHTML = `
      <div>
        <small>Biblioteca Bronze Keys</small>
        <strong>Apagar todos os timbres baixados?</strong>
        <p>Serão apagados ${installedOfficial.length} timbres (${formatBytes(knownBytes)}) deste aparelho. Módulos que os usam ficam sem timbre.</p>
        <span>
          <button type="button" data-delete-all-choice="cancel">Cancelar</button>
          <button type="button" data-delete-all-choice="confirm">Apagar</button>
        </span>
      </div>
    `;
    modal.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-delete-all-choice="cancel"]')?.focus();
  }

  private async deleteAllOfficialSounds(modal: HTMLElement, button: HTMLButtonElement): Promise<void> {
    const installedOfficial = this.availableOfficialSounds.filter(
      (sound) => Boolean(sound.sf2ObjectKey) && this.installedFixedSoundIds.has(sound.id),
    );
    if (installedOfficial.length === 0) return;
    button.disabled = true;
    let removed = 0;
    try {
      for (const sound of installedOfficial) {
        if (button.isConnected) button.textContent = `Apagando ${removed + 1}/${installedOfficial.length}`;
        await this.soundLibraryEngine.remove(sound.id);
        this.installedFixedSoundIds.delete(sound.id);
        const reference = `fixed:${sound.id}`;
        for (const bank of this.bankStates.values()) {
          for (const preset of bank.presets) {
            for (const moduleIndex of moduleIndices) {
              const module = preset.modules[moduleIndex];
              if (!module || module.timbreId !== reference) continue;
              module.settings = settingsForSoundSelection(module.settings, false);
              module.timbreId = null;
              module.timbreName = moduleEmptySoundName(moduleIndex + 1);
              module.timbreColor = null;
            }
          }
        }
        removed += 1;
        const soundButton = Array.from(modal.querySelectorAll<HTMLButtonElement>('[data-fixed-sound-id]'))
          .find((candidate) => candidate.dataset.fixedSoundId === sound.id);
        if (soundButton) {
          soundButton.classList.remove('is-installed');
          soundButton.classList.add('is-downloadable');
          soundButton.setAttribute('aria-label', `${sound.name}. Não baixado`);
          const state = soundButton.querySelector<HTMLElement>('small');
          if (state) state.textContent = 'Baixar';
        }
      }
      this.nativeLoadedTimbres.fill(null);
      this.nativeBankSignature = '';
      this.restoreActivePresetState();
      this.markPlayerStateChanged();
      void this.syncNativeEngine();
      await this.renderSoundLibraryTotals(modal);
    } catch {
      this.updateSoundDownloadMessage('Não foi possível apagar toda a biblioteca.');
    } finally {
      if (button.isConnected) {
        button.disabled = false;
        button.textContent = 'Apagar biblioteca';
      }
    }
  }

  private async selectUserSoundfont(moduleNumber: number, button: HTMLButtonElement): Promise<void> {
    if (this.suppressNextUserSoundfontClick) {
      this.suppressNextUserSoundfontClick = false;
      return;
    }
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const id = button.dataset.userSoundfontId;
    const name = button.dataset.userSoundfontName;
    if (!moduleState || !id || !name) return;
    const previousSelection = {
      settings: moduleState.settings,
      category: moduleState.category,
      timbreId: moduleState.timbreId,
      timbreName: moduleState.timbreName,
      timbreColor: moduleState.timbreColor,
    };
    const selectionRevision = ++this.soundfontSelectionRevision;
    if (this.liveMidiEnabled) {
      this.nativePresetTransitionPending = true;
      this.preparePatternPlaybackForPresetTransition();
    }
    // Pela biblioteca normal, o timbre entra no lugar do Vocoder.
    moduleState.settings = withoutVocoder(this.librarySoundSettings(moduleState, moduleNumber, null));
    moduleState.category = 'user';
    moduleState.timbreId = `user:${id}`;
    moduleState.timbreName = name;
    moduleState.timbreColor = USER_SOUNDFONT_COLOR;
    // O carregamento nativo pode levar alguns instantes. Marque a escolha no
    // DOM antes de desabilitar o botão para o usuário nunca enxergar um card
    // cinza enquanto o SF2 é preparado.
    for (const candidate of button.parentElement?.querySelectorAll<HTMLButtonElement>('[data-user-soundfont-id]') ?? []) {
      const selected = candidate === button;
      candidate.classList.toggle('is-current-timbre', selected);
      candidate.setAttribute('aria-current', String(selected));
    }
    this.restoreActivePresetState();
    this.markPlayerStateChanged();
    if (!hookKeysNative.isAvailable()) {
      this.closeModal();
      return;
    }
    const message = this.modal?.querySelector<HTMLElement>('[data-user-sf2-load-status]');
    const loading = this.showSoundLoadingOverlay(this.modal, name, moduleNumber);
    button.disabled = true;
    button.setAttribute('aria-busy', 'true');
    if (message) message.textContent = `Carregando ${name} no módulo ${moduleDisplayName(moduleNumber)}...`;
    if (this.nativeSyncTimer !== null) {
      window.clearTimeout(this.nativeSyncTimer);
      this.nativeSyncTimer = null;
    }
    await this.syncNativeEngine();
    if (selectionRevision !== this.soundfontSelectionRevision) {
      button.disabled = false;
      button.removeAttribute('aria-busy');
      return;
    }
    if (!button.isConnected) return;
    button.disabled = false;
    button.removeAttribute('aria-busy');
    if (this.nativeLoadedTimbres[moduleNumber - 1] !== moduleState.timbreId) {
      Object.assign(moduleState, previousSelection);
      this.restoreActivePresetState();
      this.markPlayerStateChanged();
      if (message) message.textContent = `Não foi possível carregar ${name}. Confira se o arquivo SF2 é válido.`;
      this.showSoundLoadingError(loading, `Não foi possível carregar ${name}. Confira se o arquivo SF2 é válido.`);
      return;
    }
    this.setStatus(`${name} carregado no módulo ${moduleDisplayName(moduleNumber)}.`);
    this.closeModal();
  }

  private beginPasswordReset(button: HTMLButtonElement): void {
    this.openChildModal('password-reset', null, button);
  }

  private async saveNewPassword(modal: HTMLElement, button: HTMLButtonElement): Promise<void> {
    const password = modal.querySelector<HTMLInputElement>('[data-new-password]');
    const confirmation = modal.querySelector<HTMLInputElement>('[data-confirm-new-password]');
    const message = modal.querySelector<HTMLElement>('.user-device-message');
    if (!password || !confirmation) return;
    if (password.value !== confirmation.value) {
      if (message) message.textContent = 'As senhas não são iguais.';
      return;
    }
    if (password.value.length < 8) return;
    button.disabled = true;
    try {
      await this.onlineAccount().changePassword(password.value, confirmation.value);
      if (message) {
        message.classList.remove('is-error');
        message.textContent = 'Senha alterada com sucesso.';
      }
      window.setTimeout(() => {
        if (this.currentModalKind === 'password-reset') this.returnToPreviousModal();
      }, 650);
    } catch {
      if (message) message.textContent = 'Não foi possível alterar a senha. Tente novamente.';
      button.disabled = false;
    }
  }

  private async loadUserDevices(modal: HTMLElement): Promise<void> {
    const container = modal.querySelector<HTMLElement>('[data-user-licenses]');
    if (!container) return;
    try {
      const overview = await this.onlineAccount().listDevices();
      if (!modal.isConnected) return;
      const items = overview.devices.map((device) => `
        <article class="user-device${device.current ? ' is-current' : ''}">
          <span><strong>${escapeMarkup(device.name)}</strong><small>${device.current ? 'Este dispositivo' : escapeMarkup(device.platform || 'Dispositivo')}</small></span>
          <button type="button" data-remove-device="${device.id}">Remover</button>
        </article>
      `).join('');
      container.innerHTML = `
        <div class="user-license-summary">
          <strong>${overview.usedLicenses} de ${overview.totalLicenses}</strong>
          <span>licenças utilizadas</span>
        </div>
        <div class="user-device-list"${modal.dataset.showDevices === 'true' ? '' : ' hidden'}>${items || '<p>Nenhum dispositivo conectado.</p>'}</div>
        <p class="user-device-message" role="status" aria-live="polite"></p>
      `;
    } catch {
      container.innerHTML = `
        <p class="user-device-message is-error">Conecte-se à internet para carregar e gerenciar seus dispositivos.</p>
        <button class="user-device-retry" type="button" data-action="reload-devices">Tentar novamente</button>
      `;
      container.querySelector<HTMLButtonElement>('[data-action="reload-devices"]')?.addEventListener('click', () => {
        void this.loadUserDevices(modal);
      });
    }
  }

  private async requestUserDeviceRemoval(
    modal: HTMLElement,
    deviceId: string,
    button: HTMLButtonElement,
  ): Promise<void> {
    button.disabled = true;
    const message = modal.querySelector<HTMLElement>('.user-device-message');
    if (message) message.textContent = '';
    const container = requiredElement<HTMLElement>(modal, '[data-user-licenses]');
    container.innerHTML = `
      <div class="user-removal-confirmation">
        <strong>Remover dispositivo?</strong>
        <p>Digite sua senha para confirmar a remoção.</p>
        <input type="password" minlength="8" maxlength="128" autocomplete="current-password" data-device-removal-password>
        <p class="user-device-message is-error" role="alert" aria-live="polite"></p>
        <button type="button" data-confirm-device-removal="${deviceId}" disabled>Confirmar remoção</button>
        <button type="button" class="user-device-cancel" data-action="reload-devices">Cancelar</button>
      </div>
    `;
    const input = requiredElement<HTMLInputElement>(container, '[data-device-removal-password]');
    const confirm = requiredElement<HTMLButtonElement>(container, '[data-confirm-device-removal]');
    input.addEventListener('input', () => { confirm.disabled = input.value.length < 8; });
    container.querySelector<HTMLButtonElement>('[data-action="reload-devices"]')?.addEventListener('click', () => {
      void this.loadUserDevices(modal);
    });
  }

  private async confirmUserDeviceRemoval(
    modal: HTMLElement,
    deviceId: string,
    button: HTMLButtonElement,
  ): Promise<void> {
    const input = modal.querySelector<HTMLInputElement>('[data-device-removal-password]');
    const message = modal.querySelector<HTMLElement>('.user-device-message');
    if (!input || input.value.length < 8) return;
    button.disabled = true;
    try {
      const result = await this.onlineAccount().confirmDeviceRemoval(deviceId, input.value);
      input.value = '';
      if (result.currentDeviceRemoved) {
        await this.onlineAccount().finishCurrentDeviceRemoval();
        return;
      }
      await this.loadUserDevices(modal);
    } catch {
      if (message) message.textContent = 'Senha incorreta. Tente novamente.';
      input.value = '';
      input.disabled = false;
      button.disabled = true;
    }
  }

  private handleAppSettingsChange(event: Event): void {
    const target = event.target;
    if (target instanceof HTMLSelectElement && target.dataset.setting === 'compatibility-mode') {
      const selected = Number(target.value);
      target.value = String(this.compatibilityMode);
      if ((selected !== 0 && selected !== 1 && selected !== 2 && selected !== 3) || selected === this.compatibilityMode) return;
      this.pendingCompatibilityMode = selected;
      this.openChildModal('compatibility-mode', null, target);
      return;
    }
    if (target instanceof HTMLInputElement && target.dataset.setting === 'lite-mode') {
      this.liteMode = target.checked;
      this.applyLiteMode();
      void hookKeysNative.setLiteMode(this.liteMode).catch(() => {
        this.setStatus('Não foi possível aplicar o modo Lite ao motor.');
      });
      this.markPlayerStateChanged();
      return;
    }
    if (target instanceof HTMLInputElement && target.dataset.setting === 'seamless-preset-switching') {
      this.seamlessPresetSwitching = target.checked;
      if (!target.checked) {
        this.nativePresetTransitionPending = false;
        void hookKeysNative.stopAllNotes();
      }
      this.markPlayerStateChanged();
      void hookKeysNative.setSeamlessPresetSwitching(target.checked);
      return;
    }
    const select = target;
    if (!(select instanceof HTMLSelectElement)) return;
    if (select.dataset.setting === 'midi-device') {
      const slot = Number.parseInt(select.dataset.midiSlot ?? '', 10);
      if (!Number.isInteger(slot) || slot < 0 || slot > 2) return;
      const selectedId = select.value || null;
      this.selectedMidiInputIds = this.selectedMidiInputIds.map((deviceId, index) => (
        index !== slot && selectedId !== null && deviceId === selectedId ? null : deviceId
      ));
      this.selectedMidiInputIds[slot] = selectedId;
      this.applySelectedMidiInputs();
      if (this.modal) this.refreshMidiDeviceOptions(this.modal);
      this.markPlayerStateChanged();
      return;
    }
    if (select.dataset.setting === 'buffer-size') {
      const value = Number.parseInt(select.value, 10);
      if (isBufferSize(value)) {
        this.bufferSize = value;
        this.refreshAudioCaptions();
        this.markPlayerStateChanged();
        void this.applyNativeAudioOutputWithFeedback(true);
      }
      return;
    }
    if (select.dataset.setting === 'sample-rate') {
      const value = Number.parseInt(select.value, 10);
      if (isSampleRate(value) && value !== this.sampleRate) {
        this.sampleRate = value;
        this.refreshAudioCaptions();
        this.markPlayerStateChanged();
        void this.applyNativeAudioOutputWithFeedback(false);
      }
      return;
    }
    if (select.dataset.setting === 'audio-device') {
      this.selectedAudioDeviceId = select.value;
      this.normalizeAudioRoutes();
      this.refreshAudioRoutingSelects(this.modal);
      this.refreshAudioCaptions();
      this.markPlayerStateChanged();
      void this.applyNativeAudioOutput();
      return;
    }
    if (select.dataset.setting === 'audio-input') {
      if (select.value === this.selectedAudioInputId) return;
      this.selectedAudioInputId = select.value;
      this.selectedAudioInputChannel = -1;
      this.applyAudioInputChoice();
      if (this.modal) this.renderAudioInputOptions(this.modal);
      return;
    }
    if (select.dataset.setting === 'audio-input-channel') {
      const channel = Number.parseInt(select.value, 10);
      this.selectedAudioInputChannel = Number.isInteger(channel) && channel >= 0 ? channel : -1;
      this.applyAudioInputChoice();
      return;
    }
    if (select.dataset.setting === 'audio-route') {
      const bus = select.dataset.audioBus;
      const channels = this.activeAudioChannelCount();
      if (isAudioRoutingBus(bus) && isAudioBusRoute(select.value, channels)) {
        this.audioRouting[bus] = select.value;
        this.markPlayerStateChanged();
        if (bus === 'metronome') void this.applyMetronomeOutput();
        if (bus === 'music') void this.applyNativeMusicOutput();
        // Os módulos que ficaram no Padrão seguem esta saída.
        if (bus === 'timbres') void this.syncNativeEngine();
      }
    }
  }

  /** Legendas "Em uso" da página de áudio (dispositivo e buffer), como no Mac. */
  private refreshAudioCaptions(): void {
    const modal = this.modal;
    if (!modal || this.currentModalKind !== 'app-settings-audio') return;
    const buffer = modal.querySelector<HTMLElement>('.app-settings-field--buffer .app-settings-field__caption');
    if (buffer) buffer.textContent = `Em uso: ${this.bufferSize} amostras · ${(this.bufferSize / this.sampleRate * 1000).toFixed(2)} ms`;
    const device = this.audioDevices.find(({ id }) => id === this.selectedAudioDeviceId);
    const caption = modal.querySelector<HTMLElement>('.app-settings-field--audio-device .app-settings-field__caption');
    if (caption) caption.textContent = `Em uso: ${device?.name ?? 'saída padrão do sistema'}`;
  }

  private handleModuleSettingsChange(event: Event, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const target = event.target;
    if (target instanceof HTMLInputElement && target.matches('[data-glide-time]')) {
      this.updateGlideControl(this.modal, target, moduleNumber);
      return;
    }
    if (target instanceof HTMLInputElement && target.matches('[data-module-envelope]')) {
      this.updateModuleEnvelopeControl(this.modal, target, moduleNumber);
      this.markPlayerStateChanged();
      return;
    }
    if (target instanceof HTMLInputElement && target.matches('[data-module-cutoff]')) {
      this.updateModuleCutoffControl(this.modal, target, moduleNumber);
      this.markPlayerStateChanged();
      return;
    }
    const select = target;
    if (!(select instanceof HTMLSelectElement)) return;
    if (select.dataset.moduleSetting === 'audio-route') {
      // Padrão não guarda saída: o módulo passa a seguir Saídas - Módulos.
      if (select.value === 'default') {
        delete moduleState.settings.outputRoute;
        this.markPlayerStateChanged();
        void this.syncNativeEngine();
        return;
      }
      if (isAudioBusRoute(select.value, this.activeAudioChannelCount())) {
        moduleState.settings.outputRoute = select.value;
        this.markPlayerStateChanged();
        void this.syncNativeEngine();
      }
      return;
    }
    if (select.dataset.moduleSetting !== 'midi-device') return;
    const deviceId = select.value || null;
    moduleState.midiInputId = deviceId && this.selectedMidiInputIds.includes(deviceId)
      ? deviceId
      : null;
    this.markPlayerStateChanged();
  }

  // O perfil leve reduz composição, animações e frequência dos medidores.
  private applyLiteMode(): void {
    this.root.classList.toggle('hook-keys-lite', this.liteMode);
    this.root.classList.toggle('hook-keys-lite-keys', this.liteMode);
    // Lite: teclado antigo (brancas escuras, pretas claras) e medidor básico, como no Swift.
    // As teclas continuam acendendo, em verde.
    for (const fader of this.faders.values()) fader.setLite(this.liteMode);
    const organ = this.root.querySelector<HTMLElement>('.player-module[data-module="7"]');
    if (organ) {
      organ.inert = this.liteMode;
      organ.classList.toggle('is-lite-suspended', this.liteMode);
      const power = organ.querySelector<HTMLButtonElement>('.player-module__power-button');
      if (power) this.renderModulePowerButton(power, 7, Boolean(this.getActivePresetState()?.modules[6]?.enabled));
    }
    if (this.liteMode) {
      if (this.soloedModuleNumber === 7) this.soloedModuleNumber = null;
      if (this.pendingNoteLearn?.moduleNumber === 7) this.cancelNoteLearn();
    }
    this.renderModuleSoloState();
  }

  private updateModuleEnvelopeControl(
    modal: HTMLElement | null,
    input: HTMLInputElement,
    moduleNumber: number,
  ): void {
    const parameter = input.dataset.moduleEnvelope;
    if (!isModuleEnvelopeParameter(parameter)) return;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const maximum = MODULE_ENVELOPE_LIMITS[parameter];
    const parsed = Number(input.value);
    if (!Number.isFinite(parsed)) return;
    const value = Math.min(maximum, Math.max(0, parsed));
    this.setSharedEnvelopeValue(moduleState, moduleNumber, parameter, value);
    const angle = -135 + ((value / maximum) * 270);
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-angle', `${angle}deg`);
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-progress', String(value / maximum));
    input.setAttribute('aria-valuetext', formatEnvelopeTime(value));
    const output = modal?.querySelector<HTMLOutputElement>(`[data-module-envelope-value="${parameter}"]`);
    if (output) output.value = formatEnvelopeTime(value);
  }

  private updateModuleCutoffControl(
    modal: HTMLElement | null,
    input: HTMLInputElement,
    moduleNumber: number,
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const parsed = Number(input.value);
    if (!Number.isFinite(parsed)) return;
    const ratio = Math.min(1, Math.max(0, parsed));
    const frequency = cutoffFrequencyFromRatio(ratio);
    moduleState.settings.cutoffHz = frequency;
    const angle = -135 + ratio * 270;
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-angle', `${angle}deg`);
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-progress', String(ratio));
    const formatted = formatCutoffFrequency(frequency);
    input.setAttribute('aria-valuetext', formatted);
    const output = modal?.querySelector<HTMLOutputElement>('[data-module-cutoff-value]');
    if (output) output.value = formatted;
  }

  private updateFilterVelocityCutoff(modal: HTMLElement, input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const parsed = Number(input.value);
    if (!moduleState || !Number.isFinite(parsed)) return;
    const ratio = Math.min(1, Math.max(0, parsed));
    const frequency = cutoffFrequencyFromRatio(ratio);
    moduleState.settings.filterVelocityCutoffHz = frequency;
    const knob = input.closest<HTMLElement>('.module-envelope-knob');
    knob?.style.setProperty('--knob-angle', `${-135 + ratio * 270}deg`);
    knob?.style.setProperty('--knob-progress', String(ratio));
    const formatted = formatCutoffFrequency(frequency);
    input.setAttribute('aria-valuetext', formatted);
    const output = modal.querySelector<HTMLOutputElement>('[data-filter-velocity-cutoff-value]');
    if (output) output.value = formatted;
  }

  // Pedal Noise e Release Noise só existem com piano acústico no módulo; o Felt também vale nos Especiales.
  /** Mesma tecla de novo: só o módulo Organ (7) usa o modo 1; todos os timbres usam o modo 2 (polifonia de 4 por tecla). */
  private moduleSameKeyMode(moduleIndex: number): number {
    return moduleIndex === 6 ? SAME_KEY_ORGAN_MODULE : SAME_KEY_MONO_ON_ITSELF;
  }

  private moduleNoiseAvailability(moduleNumber: number): { pedal: boolean; release: boolean; felt: boolean } {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const sound = savedCatalogSound(this.soundCatalog, moduleState?.timbreId);
    const category = sound ? this.soundCatalog.getCategory(sound.category) : null;
    const accepted = Boolean(sound && noiseAcceptsSound(sound.category, category?.name ?? '', sound.section));
    const feltAccepted = Boolean(sound && feltAcceptsSound(sound.category, category?.name ?? '', sound.section));
    // O Release Noise do motor vale só para os quatro primeiros módulos.
    return { pedal: accepted, release: accepted && moduleNumber <= 4, felt: feltAccepted };
  }

  private renderModuleNoiseButtons(modal: HTMLElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const buttons = modal.querySelector<HTMLElement>('[data-module-noise-buttons]');
    if (!moduleState || !buttons) return;
    buttons.outerHTML = createModuleNoiseButtonsMarkup(moduleState.settings, this.moduleNoiseAvailability(moduleNumber));
  }

  private updateModuleNoiseVolume(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const kind = input.dataset.moduleNoiseVolume;
    if (!moduleState || !isModuleNoiseKind(kind)) return;
    const db = setModuleNoiseDb(moduleState.settings, kind, Number(input.value));
    const progress = (db - NOISE_DB_MIN) / (NOISE_DB_MAX - NOISE_DB_MIN);
    input.value = String(db);
    input.setAttribute('aria-valuetext', formatNoiseDb(db));
    const control = input.closest<HTMLElement>('.module-effect-knob');
    control?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    control?.style.setProperty('--knob-progress', String(progress));
    const output = control?.querySelector<HTMLOutputElement>('output');
    if (output) output.value = formatNoiseDb(db);
    this.syncKnobFocus(input);
    this.markPlayerStateChanged();
    this.scheduleNativeEngineSync();
  }

  private updateModuleAmpDepth(modal: HTMLElement, input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const depth = setAmpDepth(moduleState.settings, Number(input.value));
    input.value = String(depth);
    const output = modal.querySelector<HTMLOutputElement>('[data-amp-depth-output]');
    if (output) output.value = `${depth}%`;
    const help = modal.querySelector<HTMLElement>('[data-amp-depth-help]');
    if (help) help.textContent = depth === 0 ? 'Volume igual em qualquer toque' : 'Volume segue o velocity';
    this.markPlayerStateChanged();
    this.scheduleNativeEngineSync();
  }

  private toggleFilterVelocity(modal: HTMLElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const enabled = !readFilterVelocityEnabled(moduleState.settings);
    moduleState.settings.filterVelocityEnabled = enabled;
    updateFilterVelocityPowerMarkup(modal, enabled);
    this.markPlayerStateChanged();
  }

  // Limite Velocity: o topo nunca desce abaixo do piso e o piso nunca passa do topo.
  private updateModuleVelocityLimit(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const value = readVelocityLimit(input.value);
    const floor = readVelocityFloor(moduleState.settings);
    const limit = readVelocityLimit(moduleState.settings.velocityLimit);
    if (input.matches('[data-module-velocity-floor]')) {
      moduleState.settings.velocityFloor = Math.min(value, limit);
    } else {
      moduleState.settings.velocityLimit = Math.max(value, floor);
    }
    const card = input.closest<HTMLElement>('[data-module-velocity-limit-card]');
    if (card) renderVelocityRangeCard(card, moduleState.settings);
    this.markPlayerStateChanged();
  }

  // Arrastar no slider do Limite Velocity move a alça mais perto do toque (topo ou piso).
  private velocityRangeDrag: { range: HTMLElement; input: HTMLInputElement; pointerId: number; startX: number; startY: number } | null = null;

  private velocityRangeValue(range: HTMLElement, clientY: number): number {
    const rect = range.getBoundingClientRect();
    const inset = 9;
    const ratio = 1 - (clientY - rect.top - inset) / Math.max(1, rect.height - inset * 2);
    return Math.round(Math.min(1, Math.max(0, ratio)) * 127);
  }

  private setVelocityRangeInput(input: HTMLInputElement, value: number): void {
    if (input.value === String(value)) return;
    input.value = String(value);
    input.dispatchEvent(new Event('input', { bubbles: true }));
  }

  private startVelocityRangeDrag(event: PointerEvent, moduleNumber: number | null): boolean {
    const range = event.target instanceof Element ? event.target.closest<HTMLElement>('[data-velocity-range]') : null;
    if (!range || !event.isPrimary || (event.pointerType === 'mouse' && event.button !== 0)) return false;
    const high = range.querySelector<HTMLInputElement>('[data-module-velocity-limit]');
    const low = range.querySelector<HTMLInputElement>('[data-module-velocity-floor]');
    if (!high || !low) return false;
    event.preventDefault();
    const value = this.velocityRangeValue(range, event.clientY);
    const top = Number(high.value), bottom = Number(low.value);
    const toTop = Math.abs(value - top), toBottom = Math.abs(value - bottom);
    const input = toTop === toBottom ? (value >= top ? high : low) : toTop < toBottom ? high : low;
    capturePointer(range, event.pointerId);
    this.velocityRangeDrag = { range, input, pointerId: event.pointerId, startX: event.clientX, startY: event.clientY };
    this.setVelocityRangeInput(input, value);
    const learnTarget = moduleNumber === null ? null : this.ccLearnTargetForKnob(high, moduleNumber);
    if (!this.desktopRuntime && learnTarget) {
      this.knobCcLearnGesture.start(event, () => {
        releasePointer(range, event.pointerId);
        this.velocityRangeDrag = null;
        this.openCcLearn(learnTarget, high);
      });
    }
    return true;
  }

  private moveVelocityRangeDrag(event: PointerEvent): boolean {
    const drag = this.velocityRangeDrag;
    if (!drag || drag.pointerId !== event.pointerId) return false;
    if (Math.hypot(event.clientX - drag.startX, event.clientY - drag.startY) >= 8) this.knobCcLearnGesture.cancel();
    this.setVelocityRangeInput(drag.input, this.velocityRangeValue(drag.range, event.clientY));
    return true;
  }

  private endVelocityRangeDrag(event: PointerEvent): void {
    const drag = this.velocityRangeDrag;
    if (!drag || drag.pointerId !== event.pointerId) return;
    releasePointer(drag.range, drag.pointerId);
    this.velocityRangeDrag = null;
  }

  private setModuleVelocityCeiling(modal: HTMLElement, moduleNumber: number, value: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const editor = modal.querySelector<HTMLElement>('.velocity-curve-editor');
    if (!moduleState || !editor) return;
    const ceiling = Math.max(1, readVelocityLimit(value));
    if (readVelocityLimit(moduleState.settings.velocityCeiling) === ceiling && moduleState.settings.velocityCeiling !== undefined) return;
    moduleState.settings.velocityCeiling = ceiling;
    updateVelocityCeilingMarkup(editor, ceiling);
    this.markPlayerStateChanged();
  }

  private selectReverbSpace(modal: HTMLElement, moduleNumber: number, name: string | undefined): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !isReverbSpace(name)) return;
    const mix = readReverbSpaceMix(moduleState.settings);
    ensureReverbMixPresets(moduleState.settings)[name].mix = mix;
    moduleState.settings.reverb = { ...readModuleReverbSettings(moduleState.settings.reverb), mix };
    moduleState.settings.reverbSpace = name;
    const page = modal.querySelector<HTMLElement>('.module-reverb-page');
    if (page) page.outerHTML = createModuleReverbMarkup(moduleState.settings);
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
  }

  // Curva que vale no motor: no Global, a curva Global (alturas e posições); nos outros modos, a do módulo.
  private resolvedVelocityCurve(value: unknown): VelocityCurveSettings {
    const velocity = readVelocityCurveSettings(value);
    if (velocity.mode !== 'global' || !this.globalVelocityCurve) return velocity;
    return { ...velocity, points: [...this.globalVelocityCurve.curve], inputs: this.globalVelocityCurve.inputs };
  }

  private selectModuleSettingsPage(
    modal: HTMLElement,
    moduleNumber: number,
    page: ModuleSettingsPage,
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const workspace = modal.querySelector<HTMLElement>('[data-module-settings-workspace]');
    const row = modal.querySelector<HTMLElement>('.module-settings-pages');
    if (!moduleState || !workspace || !row || (this.moduleConfigPage === page && !this.modulePerformanceSection)) return;
    // Sair de uma página de performance: o Config (que fica por cima) volta para ela depois.
    if (this.modulePerformanceSection) {
      this.modulePerformanceBeforeConfig = page === 'config' ? this.modulePerformanceSection : null;
      this.modulePerformanceSection = null;
      // Os cartões de baixo voltam com o que mudou na página (modo do Velocity, Settings do Glide).
      const velocityCard = modal.querySelector<HTMLElement>('.module-settings-bottom-row .module-velocity-card');
      if (velocityCard) velocityCard.outerHTML = createVelocityCardMarkup(moduleState.settings);
      if (modal.querySelector('.module-settings-bottom-row [data-module-glide-card]')) this.renderGlideCard(modal, moduleNumber);
    }
    if (page === 'config' && this.moduleConfigPage !== 'config') this.moduleConfigReturnPages.set(moduleNumber, this.moduleConfigPage);
    this.moduleConfigPage = page;
    this.moduleConfigPages.set(moduleNumber, page);
    workspace.dataset.page = page;
    // O Swift esconde os cartões de performance na página do EQ.
    workspace.closest<HTMLElement>('.module-settings-panel')?.setAttribute('data-settings-page', page);
    workspace.innerHTML = createModuleSettingsPageMarkup(
      page,
      moduleState.settings,
      this.metronome.getBpm(),
      moduleNumber === 7 ? 'organ' : moduleNumber === 8 ? 'synth' : 'chorus',
      hasNoiseControls(moduleNumber),
    );
    if (page === 'eq') this.startEqSpectrum(modal, moduleNumber);
    this.renderVocoderPage(modal, moduleNumber);
    for (const button of row.querySelectorAll<HTMLButtonElement>('[data-module-settings-page]')) {
      const selected = button.dataset.moduleSettingsPage === page;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-selected', String(selected));
      if (selected) button.scrollIntoView({ block: 'nearest', inline: 'nearest', behavior: 'smooth' });
    }
    this.renderModuleSettingsPagePower(modal, moduleNumber);
  }

  // Páginas de performance (BronzeNativePerformanceEditor): ocupam o workspace com as abas
  // à vista e nenhuma selecionada; os cartões de baixo somem e o rodapé fica Voltar + Reset.
  private showModulePerformancePage(modal: HTMLElement, moduleNumber: number, section: PerformanceSection): void {
    const workspace = modal.querySelector<HTMLElement>('[data-module-settings-workspace]');
    const row = modal.querySelector<HTMLElement>('.module-settings-pages');
    if (!this.getActivePresetState()?.modules[moduleNumber - 1] || !workspace || !row) return;
    this.modulePerformanceSection = section;
    workspace.dataset.page = 'performance';
    workspace.closest<HTMLElement>('.module-settings-panel')?.setAttribute('data-settings-page', 'performance');
    workspace.innerHTML = this.modulePerformanceMarkup(moduleNumber, section);
    mountStudioPerformance(workspace);
    for (const button of row.querySelectorAll<HTMLButtonElement>('[data-module-settings-page]')) {
      button.classList.remove('is-selected');
      button.setAttribute('aria-selected', 'false');
    }
    const power = modal.querySelector<HTMLButtonElement>('.player-modal__actions [data-module-effect-power]');
    if (power) power.hidden = true;
    const reset = modal.querySelector<HTMLButtonElement>('.player-modal__actions [data-reset-processor]');
    if (reset) reset.dataset.resetProcessor = 'performance';
  }

  private closeModulePerformancePage(modal: HTMLElement, moduleNumber: number): void {
    const pages = moduleSettingsPages(moduleNumber === 7 ? 'organ' : moduleNumber === 8 ? 'synth' : 'chorus');
    const initial = pages.includes('envelope') ? 'envelope' : pages.includes('general') ? 'general'
      : pages.find((page) => page !== 'config') ?? this.moduleConfigPage;
    this.selectModuleSettingsPage(modal, moduleNumber, initial);
  }

  private modulePerformanceMarkup(moduleNumber: number, section: PerformanceSection): string {
    const settings = this.getActivePresetState()?.modules[moduleNumber - 1]?.settings ?? {};
    if (section === 'glide') return createStudioGlideMarkup(readGlideVelocity(this.glideSettings(moduleNumber)));
    return createStudioVelocityMarkup({
      section,
      curve: section === 'amp' ? readAmpCurve(settings.ampCurve) : this.resolvedVelocityCurve(settings.velocityCurve),
      ceiling: Math.max(1, readVelocityLimit(settings.velocityCeiling)),
      depth: readAmpDepth(settings),
      globalModules: this.globalVelocityModules(),
    });
  }

  /** Quem usa a curva Global agora, na ordem dos módulos da tela. */
  private globalVelocityModules(): string[] {
    const modules = this.getActivePresetState()?.modules ?? [];
    return moduleNumbers
      .filter((number) => readVelocityCurveSettings(modules[number - 1]?.settings.velocityCurve).mode === 'global')
      .map((number) => moduleDisplayName(number));
  }

  private handleModulePerformanceClick(modal: HTMLElement, moduleNumber: number, target: Element): boolean {
    const editor = target.closest<HTMLElement>('[data-studio-performance]');
    const section = editor?.dataset.studioPerformance;
    if (!editor || !isPerformanceSection(section)) return false;
    const modeButton = target.closest<HTMLButtonElement>('[data-performance-mode]');
    const mode = modeButton?.dataset.performanceMode;
    if (modeButton && section !== 'glide' && isVelocityCurveMode(mode)) {
      this.selectModulePerformanceMode(modal, moduleNumber, section, mode);
      return true;
    }
    const power = target.closest('[data-performance-glide-power]');
    const invert = target.closest('[data-performance-glide-invert]');
    if (section === 'glide' && (power || invert)) {
      this.updateGlideSettings(moduleNumber, (settings) => {
        if (power) settings.glideVelocityEnabled = !readGlideVelocity(settings).enabled;
        else settings.glideVelocityInverted = !readGlideVelocity(settings).inverted;
      });
      updateStudioGlideMarkup(editor, readGlideVelocity(this.glideSettings(moduleNumber)));
      return true;
    }
    return false;
  }

  // select() do Swift: o Global, na primeira vez, nasce da curva User deste módulo.
  private selectModulePerformanceMode(
    modal: HTMLElement,
    moduleNumber: number,
    section: 'velocity' | 'amp',
    mode: VelocityCurveMode,
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || (section === 'amp' && mode === 'global')) return;
    const key = section === 'amp' ? 'ampCurve' : 'velocityCurve';
    const current = readCurveSetting(key, moduleState.settings[key]);
    if (section === 'velocity' && mode === 'global') {
      if (!this.globalVelocityCurve) {
        this.globalVelocityCurve = current.mode === 'user'
          ? { curve: [...current.points] as VelocityPoints, inputs: current.inputs ?? null }
          : { curve: [...current.userPoints] as VelocityPoints, inputs: current.userInputs ?? null };
      }
      moduleState.settings.velocityCurve = {
        ...current,
        mode: 'global',
        points: [...this.globalVelocityCurve.curve],
        inputs: this.globalVelocityCurve.inputs,
      } satisfies VelocityCurveSettings;
    } else {
      moduleState.settings[key] = velocityCurvePreset(mode, current);
    }
    this.markPlayerStateChanged();
    this.showModulePerformancePage(modal, moduleNumber, section);
  }

  private dragModulePerformancePoint(moduleNumber: number, editor: HTMLElement, index: number, clientX: number, clientY: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const section = editor.dataset.studioPerformance;
    if (!moduleState || (section !== 'velocity' && section !== 'amp') || index < 0 || index > 4) return;
    const key = section === 'amp' ? 'ampCurve' : 'velocityCurve';
    const current = readCurveSetting(key, moduleState.settings[key]);
    const { value, input } = studioGraphValue(editor, clientX, clientY);
    let next: VelocityCurveSettings;
    if (current.mode === 'fixed') {
      // Fixed: qualquer ponto move a linha inteira, sem sair do Fixed.
      next = { ...current, points: [value, value, value, value, value], fixedValue: value, inputs: null };
    } else if (key === 'velocityCurve' && current.mode === 'global' && this.globalVelocityCurve) {
      // Global: anda como no User, mas muda a curva de todos os módulos em Global.
      const curve = [...this.globalVelocityCurve.curve] as VelocityPoints;
      curve[index] = value;
      const inputs = readVelocityInputs(moveVelocityInput(this.globalVelocityCurve.inputs, index, input));
      this.globalVelocityCurve = { curve, inputs };
      for (const module of this.getActivePresetState()?.modules ?? []) {
        const velocity = readVelocityCurveSettings(module.settings.velocityCurve);
        if (velocity.mode === 'global') module.settings.velocityCurve = { ...velocity, points: [...curve], inputs };
      }
      next = { ...current, points: [...curve], inputs };
    } else {
      const points = [...current.points] as VelocityPoints;
      points[index] = value;
      const inputs = readVelocityInputs(moveVelocityInput(current.inputs, index, input));
      next = { ...current, mode: 'user', points, userPoints: [...points], inputs, userInputs: inputs };
    }
    moduleState.settings[key] = next;
    if (editor.dataset.mode !== next.mode) {
      editor.dataset.mode = next.mode;
      for (const button of editor.querySelectorAll<HTMLButtonElement>('[data-performance-mode]')) {
        const selected = button.dataset.performanceMode === next.mode;
        button.classList.toggle('is-selected', selected);
        button.setAttribute('aria-pressed', String(selected));
      }
    }
    updateStudioVelocityCurve(editor, next);
    this.markPlayerStateChanged();
  }

  private updateModulePerformanceInput(moduleNumber: number, input: HTMLInputElement): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const editor = input.closest<HTMLElement>('[data-studio-performance]');
    if (!moduleState || !editor) return;
    const value = Math.round(Number(input.value));
    setStudioSliderFill(input);
    if (input.matches('[data-performance-ceiling]')) {
      const ceiling = Math.max(1, readVelocityLimit(value));
      moduleState.settings.velocityCeiling = ceiling;
      editor.dataset.ceiling = String(ceiling);
      const output = editor.querySelector<HTMLOutputElement>('[data-performance-ceiling-output]');
      if (output) output.value = String(ceiling);
      updateStudioVelocityCurve(editor, readVelocityCurveSettings(moduleState.settings.velocityCurve));
    } else if (input.matches('[data-performance-depth]')) {
      const depth = setAmpDepth(moduleState.settings, value);
      const output = editor.querySelector<HTMLOutputElement>('[data-performance-depth-output]');
      if (output) output.value = `${depth}%`;
      const help = editor.querySelector<HTMLElement>('[data-performance-depth-help]');
      if (help) help.textContent = depth === 0 ? 'Volume igual em qualquer toque' : 'Volume segue o velocity';
    } else if (input.matches('[data-performance-fixed]')) {
      const key = editor.dataset.studioPerformance === 'amp' ? 'ampCurve' : 'velocityCurve';
      const current = readCurveSetting(key, moduleState.settings[key]);
      if (current.mode !== 'fixed') return;
      const fixed = Math.min(127, Math.max(0, value));
      const next = { ...current, points: [fixed, fixed, fixed, fixed, fixed] as VelocityPoints, fixedValue: fixed };
      moduleState.settings[key] = next;
      updateStudioVelocityCurve(editor, next);
    } else if (input.matches('[data-performance-glide-threshold]')) {
      this.updateGlideSettings(moduleNumber, (settings) => {
        settings.glideVelocityThreshold = Math.min(127, Math.max(0, value));
      });
      updateStudioGlideMarkup(editor, readGlideVelocity(this.glideSettings(moduleNumber)));
      return;
    } else {
      return;
    }
    this.markPlayerStateChanged();
  }

  // Reset da página de performance: só o que o Swift restaura em cada seção.
  private confirmPerformanceReset(modal: HTMLElement, moduleNumber: number): void {
    const section = this.modulePerformanceSection;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!section || !moduleState) return;
    const moduleDefaults = createDefaultModuleSettings(moduleNumber - 1);
    const catalogDefaults = this.timbreModuleDefaults(moduleState.timbreId);
    const reference = catalogDefaults ? mergeSettings(moduleDefaults, catalogDefaults) : moduleDefaults;
    const settings = moduleState.settings;
    const restore = (key: string) => {
      const value = reference[key];
      if (value === undefined) delete settings[key];
      else settings[key] = value !== null && typeof value === 'object' ? cloneSettings(value as Record<string, unknown>) : value;
    };
    if (section === 'velocity') {
      restore('velocityCurve');
      restore('velocityCeiling');
    } else if (section === 'amp') {
      restore('noVelocitySensitivity');
      restore('noSensDepth');
      restore('ampCurve');
    } else {
      const previousMode = readGlideMode(settings);
      restore('glideMs');
      restore('glideSync');
      restore('glideMode');
      restore('glideVelocityEnabled');
      const glideMode = readGlideMode(settings);
      // Porta e Mono andam juntos.
      if (glideMode !== previousMode) settings.voiceMode = glideMode === 'portamento' ? 'mono' : 'poly';
      this.renderGlideCard(modal, moduleNumber);
      this.syncVoiceModeFromGlideMode(modal, moduleNumber);
    }
    this.markPlayerStateChanged();
    this.showModulePerformancePage(modal, moduleNumber, section);
  }

  // Barrinha embaixo das abas: mostra que a barra rola e onde ela está.
  private bindModuleSettingsScrollbar(modal: HTMLElement): void {
    const tablist = modal.querySelector<HTMLElement>('.module-settings-pages > [role="tablist"]');
    const bar = modal.querySelector<HTMLElement>('[data-module-settings-scrollbar]');
    const thumb = bar?.querySelector<HTMLElement>('span');
    if (!tablist || !bar || !thumb) return;
    const update = (): void => {
      const { scrollWidth, clientWidth, scrollLeft } = tablist;
      const ratio = scrollWidth > 0 ? Math.min(1, clientWidth / scrollWidth) : 1;
      bar.hidden = ratio >= 0.999;
      const travel = scrollWidth - clientWidth;
      const progress = travel > 0 ? Math.min(1, Math.max(0, scrollLeft / travel)) : 0;
      thumb.style.width = `${ratio * 100}%`;
      thumb.style.transform = `translateX(${progress * (1 / ratio - 1) * 100}%)`;
    };
    // Um ajuste por quadro, no máximo, para a rolagem continuar leve.
    let frame = 0;
    const schedule = (): void => {
      if (frame) return;
      frame = requestAnimationFrame(() => { frame = 0; update(); });
    };
    tablist.addEventListener('scroll', schedule, { passive: true });
    if (typeof ResizeObserver !== 'undefined') new ResizeObserver(schedule).observe(tablist);
    update();
    requestAnimationFrame(update);
  }

  // O ON/OFF do rodapé e o Reset das abas seguem o processador aberto.
  private renderModuleSettingsPagePower(modal: HTMLElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const power = modal.querySelector<HTMLButtonElement>('.player-modal__actions [data-module-effect-power]');
    const reset = modal.querySelector<HTMLButtonElement>('.player-modal__actions [data-reset-processor]');
    if (reset) reset.dataset.resetProcessor = this.moduleConfigPage;
    const page = this.moduleConfigPage;
    if (!moduleState) return;
    const enabled = moduleSettingsPagePower(page, moduleState.settings);
    if (enabled === null) {
      if (power) power.hidden = true;
      return;
    }
    if (power) {
      power.hidden = false;
      power.dataset.moduleEffectPower = page;
      power.classList.toggle('is-on', enabled);
      power.classList.toggle('is-off', !enabled);
      power.textContent = enabled ? 'ON' : 'OFF';
      power.setAttribute('aria-pressed', String(enabled));
    }
  }

  private selectModuleModulationMode(
    modal: HTMLElement,
    moduleNumber: number,
    mode: ModuleModulationMode,
  ): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const card = modal.querySelector<HTMLElement>('[data-module-mod-card]');
    if (!moduleState || !card || readModuleModulationMode(moduleState.settings) === mode) return;
    moduleState.settings.modulationMode = mode;
    if (moduleNumber === 7) {
      const rotary = readModuleRotarySettings(moduleState.settings.rotary);
      rotary.modulationEnabled = mode === 'rotary';
      moduleState.settings.rotary = rotary;
    }
    card.outerHTML = createModuleModulationCardMarkup(
      moduleState.settings, moduleNumber === 8 ? 'synth' : moduleNumber === 7 ? 'organ' : 'sf2');
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
  }

  private updateModuleModulationIntensity(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const mode = input.dataset.moduleModulationIntensity;
    if (!moduleState || !isModuleModulationIntensityMode(mode)) return;
    const value = Math.round(boundedNumber(input.value, 0, 100, 100));
    moduleState.settings[moduleModulationIntensityKey(mode)] = value;
    input.value = String(value);
    input.setAttribute('aria-valuetext', `${value}%`);
    const control = input.closest<HTMLElement>('.module-effect-knob');
    control?.style.setProperty('--knob-angle', `${-135 + value * 2.7}deg`);
    control?.style.setProperty('--knob-progress', String(value / 100));
    const output = control?.querySelector<HTMLOutputElement>('output');
    if (output) output.value = `${value}%`;
    this.syncKnobFocus(input);
    this.markPlayerStateChanged();
    this.scheduleNativeEngineSync();
  }

  // Drawbars do Bronze B3: são faders. O dedo cai na calha e a barra vai para
  // onde ele está; quanto mais para baixo, mais aquela voz entra.
  private organDrawbarPositionAt(track: HTMLElement, clientY: number): number {
    // Mesma conta do BronzeOrganDrawbar: alça = min(20% da calha, 46 pt) e o
    // estágio é (y − alça/2) / curso, arredondado em oitavos.
    const rect = track.getBoundingClientRect();
    const pointScale = this.desktopRuntime ? 0.77 : 1;
    const handle = Math.min(rect.height * 0.2, 46 * pointScale);
    const travel = Math.max(1, rect.height - handle);
    const offset = clientY - rect.top - handle / 2;
    return Math.min(ORGAN_DRAWBAR_MAX, Math.max(0, Math.round(offset / travel * ORGAN_DRAWBAR_MAX)));
  }

  // A régua também é mapeável: cada drawbar vira um module-control próprio,
  // do mesmo jeito que os knobs comuns.
  private ccLearnTargetForOrganDrawbar(track: HTMLElement, moduleNumber: number): CcLearnTarget | null {
    const index = Number(track.dataset.organDrawbarTrack);
    if (!Number.isInteger(index)) return null;
    const drawbar = ORGAN_DRAWBARS[index];
    if (!drawbar) return null;
    return {
      kind: 'module-control', moduleNumber, control: `organ:drawbar:${index}`,
      label: `Drawbar ${drawbar.feet}`,
    };
  }

  private startOrganDrawbarDrag(event: PointerEvent, moduleNumber: number | null): boolean {
    // Sem isPrimary: cada dedo é um pointerId próprio, e todos precisam poder
    // começar um arrasto — só o botão do mouse continua exigido fora do touch.
    if (event.pointerType === 'mouse' && event.button !== 0) return false;
    if (!(event.target instanceof Element) || moduleNumber === null) return false;
    const track = event.target.closest<HTMLElement>('[data-organ-drawbar-track]');
    if (!track) return false;
    event.preventDefault();
    capturePointer(track, event.pointerId);
    this.organDrawbarDrags.set(event.pointerId, { track, moduleNumber });
    this.applyOrganDrawbar(track, moduleNumber, this.organDrawbarPositionAt(track, event.clientY));
    const learnTarget = this.ccLearnTargetForOrganDrawbar(track, moduleNumber);
    if (!this.desktopRuntime && learnTarget) {
      this.knobCcLearnGesture.start(event, () => {
        releasePointer(track, event.pointerId);
        this.organDrawbarDrags.delete(event.pointerId);
        this.openCcLearn(learnTarget, track);
      });
    }
    return true;
  }

  private moveOrganDrawbarDrag(event: PointerEvent): boolean {
    const drag = this.organDrawbarDrags.get(event.pointerId);
    if (!drag) return false;
    event.preventDefault();
    this.applyOrganDrawbar(
      drag.track, drag.moduleNumber, this.organDrawbarPositionAt(drag.track, event.clientY));
    return true;
  }

  private endOrganDrawbarDrag(event: PointerEvent): void {
    const drag = this.organDrawbarDrags.get(event.pointerId);
    if (!drag) return;
    releasePointer(drag.track, event.pointerId);
    this.organDrawbarDrags.delete(event.pointerId);
    void this.syncNativeEngine();
  }

  private applyOrganDrawbar(track: HTMLElement, moduleNumber: number, position: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const index = Number(track.dataset.organDrawbarTrack);
    if (!moduleState || !Number.isInteger(index)) return;
    const settings = readOrganSettings(moduleState.settings.organ);
    // Aba LOWER aberta: o arrasto mexe nos drawbars do segundo manual.
    const bars = track.closest<HTMLElement>('[data-organ-drawbars]')?.dataset.organManual === 'lower'
      ? settings.lowerDrawbars
      : settings.drawbars;
    if (bars[index] === position) return;
    bars[index] = position;
    moduleState.settings.organ = settings;
    const bar = track.closest<HTMLElement>('.b3-drawbar');
    bar?.style.setProperty('--drawbar-position', String(position));
    bar?.classList.toggle('is-closed', position === 0);
    track.setAttribute('aria-valuenow', String(position));
    track.setAttribute('aria-valuetext', `${position} de ${ORGAN_DRAWBAR_MAX}`);
    const input = bar?.querySelector<HTMLInputElement>('[data-organ-drawbar]');
    if (input) input.value = String(position);
    const output = bar?.querySelector<HTMLOutputElement>('[data-organ-drawbar-value]');
    if (output) output.value = String(position);
    // Marcas acesas até o estágio, como o Canvas do Swift.
    bar?.querySelectorAll('.b3-drawbar__tick').forEach((tick, stage) => {
      tick.classList.toggle('is-lit', stage > 0 && stage <= position);
    });
    const registration = track.closest('[data-organ-panel]')?.querySelector<HTMLOutputElement>('[data-organ-registration]');
    if (registration) registration.value = organRegistration(bars);
    this.markPlayerStateChanged();
  }

  // Sustain: o nível em que a nota segura enquanto a tecla está presa.
  private updateModuleSustain(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const value = Math.min(0, Math.max(MODULE_SUSTAIN_MIN_DB, Number(input.value) || 0));
    this.setSharedEnvelopeValue(moduleState, moduleNumber, 'sustainDb', value);
    const progress = (value - MODULE_SUSTAIN_MIN_DB) / -MODULE_SUSTAIN_MIN_DB;
    const knob = input.closest<HTMLElement>('.module-envelope-knob');
    knob?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    knob?.style.setProperty('--knob-progress', String(progress));
    const label = formatModuleSustainDb(value);
    input.setAttribute('aria-valuetext', label);
    const output = input.closest<HTMLElement>('.module-envelope-control')
      ?.querySelector<HTMLOutputElement>('[data-module-sustain-value]');
    if (output) output.value = label;
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
  }

  // Tuner e Low Cut dos módulos 1-4.
  private updateModulePitchControl(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const tuning = input.matches('[data-module-tuning]');
    let progress: number;
    let label: string;
    if (tuning) {
      moduleState.settings.tuning = readModuleTuning({ tuning: Number(input.value) || 0 });
      const value = readModuleTuning(moduleState.settings);
      progress = (value + MODULE_TUNING_RANGE) / (2 * MODULE_TUNING_RANGE);
      label = formatModuleTuning(value);
    } else {
      const hz = moduleLowCutFromPosition((Number(input.value) || 0) / 1000);
      moduleState.settings.lowCutHz = hz;
      progress = moduleLowCutPosition(hz);
      label = formatModuleLowCut(hz);
    }
    const knob = input.closest<HTMLElement>('.module-envelope-knob');
    knob?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    knob?.style.setProperty('--knob-progress', String(progress));
    input.setAttribute('aria-valuetext', label);
    const output = input.closest<HTMLElement>('.module-envelope-control')
      ?.querySelector<HTMLOutputElement>(tuning ? '[data-module-tuning-value]' : '[data-module-low-cut-value]');
    if (output) output.value = label;
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
  }

  // Gain do módulo: ganho de entrada, antes dos processadores.
  private updateModuleGain(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const value = Math.min(MODULE_GAIN_MAX_DB, Math.max(MODULE_GAIN_MIN_DB, Number(input.value) || 0));
    moduleState.settings.gainDb = value;
    const progress = (value - MODULE_GAIN_MIN_DB) / (MODULE_GAIN_MAX_DB - MODULE_GAIN_MIN_DB);
    const knob = input.closest<HTMLElement>('.module-envelope-knob');
    knob?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    knob?.style.setProperty('--knob-progress', String(progress));
    const label = formatModuleGainDb(value);
    input.setAttribute('aria-valuetext', label);
    const output = input.closest<HTMLElement>('[data-module-gain-card]')
      ?.querySelector<HTMLOutputElement>('[data-module-gain-value]');
    if (output) output.value = label;
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
  }

  private updateModuleModulationRate(input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const value = Math.min(20, Math.max(0.1, Number(input.value) || DEFAULT_MODULE_MODULATION_RATE_HZ));
    moduleState.settings.modulationRateHz = value;
    const progress = (value - 0.1) / 19.9;
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-progress', String(progress));
    input.setAttribute('aria-valuetext', `${value.toFixed(2)} Hz`);
    const output = input.closest<HTMLElement>('[data-module-mod-card]')
      ?.querySelector<HTMLOutputElement>('[data-module-modulation-rate-value]');
    if (output) output.value = `${value.toFixed(2)} Hz`;
    this.markPlayerStateChanged();
  }

  private toggleGlideSync(modal: HTMLElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    if (moduleNumber === 8) {
      const settings = readSynthSettings(moduleState.settings.synth);
      settings.glideSync = !settings.glideSync;
      moduleState.settings.synth = settings;
    } else {
      moduleState.settings.glideSync = moduleState.settings.glideSync !== true;
    }
    this.renderGlideCard(modal, moduleNumber);
    this.markPlayerStateChanged();
  }

  // Glide lives in the module settings, or inside the Synth preset for module 8.
  private glideSettings(moduleNumber: number): Record<string, unknown> {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return {};
    return moduleNumber === 8
      ? readSynthSettings(moduleState.settings.synth) as unknown as Record<string, unknown>
      : moduleState.settings;
  }

  private updateGlideSettings(moduleNumber: number, change: (settings: Record<string, unknown>) => void): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    if (moduleNumber === 8) {
      const settings = readSynthSettings(moduleState.settings.synth) as unknown as Record<string, unknown>;
      change(settings);
      moduleState.settings.synth = readSynthSettings(settings);
    } else {
      change(moduleState.settings);
    }
    this.markPlayerStateChanged();
  }

  private updateGlideVelocity(
    modal: HTMLElement,
    moduleNumber: number,
    change: (settings: Record<string, unknown>) => void,
  ): void {
    this.updateGlideSettings(moduleNumber, change);
    const editor = modal.querySelector<HTMLElement>('[data-glide-velocity-editor]');
    if (editor) updateGlideVelocityMarkup(editor, readGlideVelocity(this.glideSettings(moduleNumber)));
  }

  private renderGlideCard(modal: HTMLElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const card = modal.querySelector<HTMLElement>('[data-module-glide-card]');
    if (!moduleState || !card) return;
    const owner = moduleNumber === 8 ? 'synth' : 'module';
    const settings = moduleNumber === 8
      ? readSynthSettings(moduleState.settings.synth) as unknown as Readonly<Record<string, unknown>>
      : moduleState.settings;
    // O toque longo no Mono/Poly abre o mesmo card, só que com o Legato no
    // lugar dos botões de sempre — precisa saber qual modal está aberto.
    card.outerHTML = this.currentModalKind === 'module-voice-mode'
      ? createVoiceModeMarkup(settings, this.metronome.getBpm(), owner)
      : createGlideCardMarkup(settings, this.metronome.getBpm(), owner);
  }

  private updateGlideControl(modal: HTMLElement | null, input: HTMLInputElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const synchronized = input.dataset.glideSynced === 'true';
    const parsed = Number(input.value);
    if (!Number.isFinite(parsed)) return;
    let settings: Record<string, unknown>;
    if (moduleNumber === 8) {
      const synth = readSynthSettings(moduleState.settings.synth);
      settings = synth as unknown as Record<string, unknown>;
      if (!synchronized) writeSynthParameter(synth, 'cat30', parsed / 1000);
      moduleState.settings.synth = synth;
    } else {
      settings = moduleState.settings;
      if (!synchronized) settings.glideMs = Math.min(5000, Math.max(0, parsed));
    }
    if (synchronized) {
      const currentModal = modal ?? this.modal;
      if (currentModal) this.renderGlideCard(currentModal, moduleNumber);
      return;
    }
    const label = formatGlideMs(effectiveGlideMs(settings, this.metronome.getBpm()));
    const minimum = Number(input.min) || 0;
    const maximum = Number(input.max) || 1;
    const progress = Math.min(1, Math.max(0, (Number(input.value) - minimum) / (maximum - minimum)));
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    input.closest<HTMLElement>('.module-envelope-knob')?.style.setProperty('--knob-progress', String(progress));
    input.setAttribute('aria-valuetext', label);
    const output = input.closest<HTMLElement>('[data-module-glide-card]')
      ?.querySelector<HTMLOutputElement>('[data-glide-value]')
      ?? modal?.querySelector<HTMLOutputElement>('[data-glide-value]');
    if (output) output.value = label;
    this.markPlayerStateChanged();
  }

  private knobInputForTarget(target: EventTarget | null): HTMLInputElement | null {
    if (!(target instanceof Element) || target.closest('button, select, a')) return null;
    return target.closest<HTMLElement>('.module-envelope-knob, .module-effect-knob, .player-output-knob')
      ?.querySelector<HTMLInputElement>('input[type="range"]') ?? null;
  }

  private startKnobDrag(event: PointerEvent, moduleNumber: number | null): void {
    if (!event.isPrimary || (event.pointerType === 'mouse' && event.button !== 0)) return;
    // O knob apenas abre o fader. Nenhum gesto nele muda o parâmetro.
    if (this.knobDrag) {
      releasePointer(this.knobDrag.captureElement, this.knobDrag.pointerId);
      this.knobDrag = null;
    }
    const input = this.knobInputForTarget(event.target);
    if (!input || input.disabled) return;

    event.preventDefault();
    input.focus({ preventScroll: true });
    const captureElement = input.closest<HTMLElement>('.module-envelope-knob, .module-effect-knob, .player-output-knob') ?? input;
    capturePointer(captureElement, event.pointerId);
    this.knobDrag = {
      input,
      captureElement,
      pointerId: event.pointerId,
      startY: event.clientY,
      startX: event.clientX,
      moved: false,
    };
    this.showKnobFocus(input);
    const learnTarget = moduleNumber === null ? this.ccLearnTargetForOutputKnob(input) : this.ccLearnTargetForKnob(input, moduleNumber);
    if (!this.desktopRuntime && learnTarget) {
      this.knobCcLearnGesture.start(event, () => {
        releasePointer(captureElement, event.pointerId);
        this.knobDrag = null;
        this.hideKnobFocus();
        this.openCcLearn(learnTarget, input);
      });
    }
  }

  private moveKnobDrag(event: PointerEvent): void {
    const drag = this.knobDrag;
    if (!drag || drag.pointerId !== event.pointerId) return;
    if (Math.hypot(event.clientX - drag.startX, event.clientY - drag.startY) < 8) return;
    drag.moved = true;
    this.knobCcLearnGesture.cancel();
  }

  private endKnobDrag(event: PointerEvent): void {
    const drag = this.knobDrag;
    if (!drag || drag.pointerId !== event.pointerId) return;
    this.knobDrag = null;
    event.preventDefault();
    releasePointer(drag.captureElement, event.pointerId);
    // Enquanto o visor estiver na tela, encostar de novo continua o ajuste do
    // ponto onde parou, sem recomeçar o valor.
    this.hideKnobFocus(KNOB_FOCUS_IDLE_MS);
  }

  private ccLearnTargetForOutputKnob(input: HTMLInputElement): CcLearnTarget | null {
    const bus = input.dataset.outputLevel;
    if (isOutputBus(bus)) return { kind: 'output-volume', bus };
    if (input.matches('[data-metronome-output-volume]')) return { kind: 'metronome-volume' };
    if (input.matches('[data-pad-low-cut]')) return { kind: 'pad-filter', filter: 'low' };
    if (input.matches('[data-pad-high-cut]')) return { kind: 'pad-filter', filter: 'high' };
    return null;
  }

  private showKnobFocus(input: HTMLInputElement): void {
    if (this.knobFocusHideTimer !== null) {
      window.clearTimeout(this.knobFocusHideTimer);
      this.knobFocusHideTimer = null;
    }
    const overlay = this.root.querySelector<HTMLElement>('[data-knob-focus]');
    const knob = input.closest<HTMLElement>('.module-envelope-knob, .module-effect-knob, .player-output-knob');
    if (!overlay || !knob) return;
    this.knobFocusInput = input;
    const label = knob.querySelector<HTMLElement>(':scope > span:not([class$="__face"])');
    const accent = getComputedStyle(knob).getPropertyValue('--knob-accent').trim();
    if (accent) overlay.style.setProperty('--knob-accent', accent);
    overlay.querySelector<HTMLElement>('[data-knob-focus-label]')!.textContent = label?.textContent?.trim() || input.ariaLabel || '';
    const fader = overlay.querySelector<HTMLInputElement>('[data-knob-focus-fader]');
    if (fader) {
      const logarithmic = input.dataset.scale === 'log';
      fader.min = logarithmic ? '0' : input.min;
      fader.max = logarithmic ? '1' : input.max;
      fader.step = logarithmic ? '0.001' : input.step;
      fader.disabled = input.disabled;
      fader.setAttribute('aria-label', input.ariaLabel || label?.textContent?.trim() || 'Parâmetro');
      const faderTrack = fader.parentElement;
      if (!faderTrack) return;
      let activePointerId: number | null = null;
      let pointerStartY = 0;
      let pointerStartValue = 0;
      const updateFromPointer = (event: PointerEvent): void => {
        const bounds = faderTrack.getBoundingClientRect();
        const minimum = Number(fader.min) || 0;
        const maximum = Number(fader.max) || 100;
        const rawStep = Number(fader.step);
        const step = Number.isFinite(rawStep) && rawStep > 0 ? rawStep : 1;
        const rawValue = pointerStartValue +
          (pointerStartY - event.clientY) / Math.max(1, bounds.height - 20) * (maximum - minimum);
        const stepped = minimum + Math.round((rawValue - minimum) / step) * step;
        const nextValue = String(Math.min(maximum, Math.max(minimum, stepped)));
        if (fader.value === nextValue) return;
        fader.value = nextValue;
        fader.dispatchEvent(new Event('input', { bubbles: true }));
      };
      const finishPointer = (event: PointerEvent): void => {
        if (activePointerId !== event.pointerId) return;
        event.preventDefault();
        event.stopPropagation();
        if (faderTrack.hasPointerCapture(event.pointerId)) faderTrack.releasePointerCapture(event.pointerId);
        activePointerId = null;
        const source = this.knobFocusInput;
        if (source?.isConnected) source.dispatchEvent(new Event('change', { bubbles: true }));
        this.hideKnobFocus(KNOB_FOCUS_IDLE_MS);
      };
      faderTrack.onpointerdown = (event) => {
        if (event.pointerType === 'mouse' && event.button !== 0) return;
        event.preventDefault();
        event.stopPropagation();
        if (this.knobFocusHideTimer !== null) window.clearTimeout(this.knobFocusHideTimer);
        this.knobFocusHideTimer = null;
        activePointerId = event.pointerId;
        pointerStartY = event.clientY;
        pointerStartValue = Number(fader.value);
        faderTrack.setPointerCapture(event.pointerId);
        fader.focus({ preventScroll: true });
      };
      faderTrack.onpointermove = (event) => {
        if (activePointerId !== event.pointerId) return;
        event.preventDefault();
        event.stopPropagation();
        updateFromPointer(event);
      };
      faderTrack.onpointerup = finishPointer;
      faderTrack.onpointercancel = finishPointer;
      fader.onchange = () => {
        if (activePointerId !== null) return;
        const source = this.knobFocusInput;
        if (source?.isConnected) source.dispatchEvent(new Event('change', { bubbles: true }));
        this.hideKnobFocus(KNOB_FOCUS_IDLE_MS);
      };
    }
    this.bindKnobFocusStepButtons(overlay);
    overlay.classList.add('is-visible');
    overlay.setAttribute('aria-hidden', 'false');
    this.syncKnobFocus(input);
    this.hideKnobFocus(KNOB_FOCUS_IDLE_MS);
  }

  private bindKnobFocusStepButtons(overlay: HTMLElement): void {
    for (const button of overlay.querySelectorAll<HTMLButtonElement>('[data-knob-focus-step]')) {
      let holdTimer: number | null = null;
      let repeatDelayMs = 280;
      let activePointerId: number | null = null;
      const direction = button.dataset.knobFocusStep === '-1' ? -1 : 1;

      const stopRepeating = (commit: boolean): void => {
        if (holdTimer !== null) window.clearTimeout(holdTimer);
        holdTimer = null;
        activePointerId = null;
        const source = this.knobFocusInput;
        if (commit && source?.isConnected) source.dispatchEvent(new Event('change', { bubbles: true }));
        this.hideKnobFocus(KNOB_FOCUS_IDLE_MS);
      };

      const stepOnce = (): void => {
        const source = this.knobFocusInput;
        if (!source?.isConnected || source.disabled) return;
        const minimum = Number(source.min);
        const maximum = Number(source.max);
        const rawStep = Number(source.step);
        const step = Number.isFinite(rawStep) && rawStep > 0 ? rawStep : 1;
        const current = Number(source.value);
        if (!Number.isFinite(current)) return;
        const lower = Number.isFinite(minimum) ? minimum : -Number.MAX_VALUE;
        const upper = Number.isFinite(maximum) ? maximum : Number.MAX_VALUE;
        const decimals = Math.min(8, Math.max(0, (String(source.step).split('.')[1] || '').length));
        const milliseconds = source.matches(
          '[data-module-envelope], [data-cat-time], [data-glide-time], [data-module-effect-control="milliseconds"], [data-module-effect-control$="Ms"]',
        );
        let requested = current + direction * step;
        if (milliseconds) {
          if (current >= 1_000) {
            // Acima de 1 segundo, o ajuste fino acompanha os décimos exibidos:
            // 1.0, 1.1, 1.2 s. Abaixo disso, o ajuste anda de 10 em 10 ms.
            requested = direction > 0
              ? (Math.floor(current / 100) + 1) * 100
              : (Math.ceil(current / 100) - 1) * 100;
          } else {
            requested = direction > 0
              ? Math.min(1_000, (Math.floor(current / 10) + 1) * 10)
              : (Math.ceil(current / 10) - 1) * 10;
          }
        }
        const next = Math.min(upper, Math.max(lower, requested));
        const nextValue = decimals > 0 ? next.toFixed(decimals) : String(Math.round(next));
        if (source.value === nextValue || Number(source.value) === Number(nextValue)) return;
        source.value = nextValue;
        source.dispatchEvent(new Event('input', { bubbles: true }));
        this.syncKnobFocus(source);
        this.hideKnobFocus(KNOB_FOCUS_IDLE_MS);
      };

      const scheduleRepeat = (): void => {
        holdTimer = window.setTimeout(() => {
          stepOnce();
          // A repetição acelera gradualmente, mas para em 110 ms para continuar
          // precisa e controlável mesmo em parâmetros de faixa grande.
          repeatDelayMs = Math.max(110, repeatDelayMs - 18);
          scheduleRepeat();
        }, repeatDelayMs);
      };

      button.onpointerdown = (event) => {
        if (event.pointerType === 'mouse' && event.button !== 0) return;
        event.preventDefault();
        event.stopPropagation();
        if (this.knobFocusHideTimer !== null) window.clearTimeout(this.knobFocusHideTimer);
        this.knobFocusHideTimer = null;
        activePointerId = event.pointerId;
        repeatDelayMs = 280;
        button.setPointerCapture(event.pointerId);
        stepOnce();
        holdTimer = window.setTimeout(() => {
          stepOnce();
          scheduleRepeat();
        }, 420);
      };
      button.onpointerup = (event) => {
        if (activePointerId !== event.pointerId) return;
        event.preventDefault();
        event.stopPropagation();
        if (button.hasPointerCapture(event.pointerId)) button.releasePointerCapture(event.pointerId);
        stopRepeating(true);
      };
      button.onpointercancel = () => stopRepeating(true);
      button.onclick = (event) => {
        event.preventDefault();
        // Click de teclado não passa por pointerdown.
        if (event.detail === 0) {
          stepOnce();
          const source = this.knobFocusInput;
          if (source?.isConnected) source.dispatchEvent(new Event('change', { bubbles: true }));
        }
      };
    }
  }

  private syncKnobFocus(input: HTMLInputElement): void {
    const overlay = this.root.querySelector<HTMLElement>('[data-knob-focus]');
    const knob = input.closest<HTMLElement>('.module-envelope-knob, .module-effect-knob, .player-output-knob');
    if (!overlay || !knob) return;
    overlay.style.setProperty('--knob-angle', getComputedStyle(knob).getPropertyValue('--knob-angle'));
    overlay.style.setProperty('--knob-progress', getComputedStyle(knob).getPropertyValue('--knob-progress'));
    const fader = overlay.querySelector<HTMLInputElement>('[data-knob-focus-fader]');
    if (fader) {
      const logarithmic = input.dataset.scale === 'log';
      fader.value = logarithmic ? String(rangeInputProgress(input)) : input.value;
      fader.setAttribute('aria-valuetext', input.getAttribute('aria-valuetext') || input.value);
      const minimum = Number(fader.min);
      const maximum = Number(fader.max);
      const current = Number(fader.value);
      const progress = logarithmic ? rangeInputProgress(input) : Number.isFinite(minimum) && Number.isFinite(maximum) && maximum > minimum
        ? Math.min(1, Math.max(0, (current - minimum) / (maximum - minimum)))
        : 0;
      fader.parentElement?.style.setProperty('--focus-fader-progress', String(progress));
    }
    const sourceOutput = knob.querySelector<HTMLOutputElement>('output');
    overlay.querySelector<HTMLOutputElement>('[data-knob-focus-value]')!.value = sourceOutput?.value || input.getAttribute('aria-valuetext') || input.value;
    // Knob grande do cartão: BronzeDialFace do Swift (arco de 270° na cor do parâmetro).
    const dial = overlay.querySelector<HTMLCanvasElement>('[data-knob-focus-dial]');
    if (dial) {
      const style = getComputedStyle(knob);
      const progress = Number(style.getPropertyValue('--knob-progress')) || 0;
      const accent = getComputedStyle(overlay).getPropertyValue('--knob-accent').trim() || '#f0ad66';
      paintStudioDial(dial, progress, accent);
    }
  }

  private hideKnobFocus(delayMs = 0): void {
    if (this.knobFocusHideTimer !== null) {
      window.clearTimeout(this.knobFocusHideTimer);
      this.knobFocusHideTimer = null;
    }
    if (delayMs > 0) {
      this.knobFocusHideTimer = window.setTimeout(() => {
        this.knobFocusHideTimer = null;
        const overlay = this.root.querySelector<HTMLElement>('[data-knob-focus]');
        overlay?.classList.remove('is-visible');
        overlay?.setAttribute('aria-hidden', 'true');
        this.knobFocusInput = null;
      }, delayMs);
      return;
    }
    const overlay = this.root.querySelector<HTMLElement>('[data-knob-focus]');
    overlay?.classList.remove('is-visible');
    overlay?.setAttribute('aria-hidden', 'true');
    this.knobFocusInput = null;
  }

  private ccLearnTargetForKnob(input: HTMLInputElement, moduleNumber: number): CcLearnTarget | null {
    const tranceGateParameter = input.dataset.tranceGateParameter;
    if (tranceGateParameter) {
      return { kind: 'module-control', moduleNumber, control: `tranceGate:${tranceGateParameter}`,
        label: input.ariaLabel || tranceGateParameter };
    }
    const envelope = input.dataset.moduleEnvelope;
    if (isModuleEnvelopeParameter(envelope)) {
      return { kind: 'module-control', moduleNumber, control: envelope, label: input.ariaLabel || envelope };
    }
    if (input.matches('[data-module-cutoff]')) {
      return { kind: 'module-control', moduleNumber, control: 'cutoff', label: 'Cutoff' };
    }
    const synthParameter = input.dataset.synthParameter;
    if (moduleNumber === 8 && synthParameter) {
      return {
        kind: 'module-control',
        moduleNumber,
        control: `synth:${synthParameter}`,
        label: input.ariaLabel || synthParameter,
      };
    }
    const patternKind = input.dataset.patternKind;
    const patternParameter = input.dataset.patternParameter;
    if (patternKind === 'arpeggiator' && patternParameter) {
      return {
        kind: 'module-control',
        moduleNumber,
        control: `arpeggiator:${patternParameter}`,
        label: input.ariaLabel || patternParameter,
      };
    }
    const effectKind = input.dataset.moduleEffectKind;
    const effectControl = input.dataset.moduleEffectControl;
    if (isModuleEffectKind(effectKind) && effectControl) {
      return {
        kind: 'module-control',
        moduleNumber,
        control: `${effectKind}:${effectControl}`,
        label: input.ariaLabel || effectControl,
      };
    }
    return null;
  }

  private applyMappedModuleControl(moduleNumber: number, control: string, ratio: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const progress = Math.min(1, Math.max(0, ratio));
    if (isModuleEnvelopeParameter(control)) {
      this.setSharedEnvelopeValue(moduleState, moduleNumber, control, MODULE_ENVELOPE_LIMITS[control] * progress);
      this.markPlayerStateChanged();
      return;
    }
    if (control === 'cutoff') {
      moduleState.settings.cutoffHz = cutoffFrequencyFromRatio(progress);
      this.markPlayerStateChanged();
      return;
    }

    if (moduleNumber === 7 && control.startsWith('organ:drawbar:')) {
      const index = Number(control.slice('organ:drawbar:'.length));
      if (!Number.isInteger(index)) return;
      const position = Math.round(progress * ORGAN_DRAWBAR_MAX);
      // Tela do B3 aberta: só a barra muda (redesenhar tudo soltaria as notas dos manuais).
      const track = this.currentModalKind === 'module-organ' && !this.organEditingLower
        ? this.modal?.querySelector<HTMLElement>(`[data-organ-drawbar-track="${index}"]`)
        : null;
      if (track) {
        this.applyOrganDrawbar(track, moduleNumber, position);
        return;
      }
      const settings = readOrganSettings(moduleState.settings.organ);
      if (settings.drawbars[index] === position) return;
      settings.drawbars[index] = position;
      moduleState.settings.organ = settings;
      this.markPlayerStateChanged();
      return;
    }

    if (moduleNumber === 8 && control.startsWith('synth:')) {
      const key = control.slice(6);
      const value = patchValueAtProgress(key, progress);
      if (value === undefined) return;
      const synth = readSynthSettings(moduleState.settings.synth);
      writeSynthParameter(synth, key, value);
      Object.assign(moduleState.settings, synthEnvelope(synth), { synth });
      this.markPlayerStateChanged();
      return;
    }

    if (control.startsWith('arpeggiator:')) {
      const parameter = control.slice('arpeggiator:'.length);
      const ranges: Record<string, readonly [number, number]> = {
        octaves: [1, 4],
        gate: [10, 100],
        swing: [0, 75],
        rateMs: [20, 2_000],
        autoFaderDepthDb: [0, 40],
      };
      const range = ranges[parameter];
      if (!range) return;
      const settings = readArpeggiatorSettings(moduleState.settings.arpeggiator);
      const value = range[0] + (range[1] - range[0]) * progress;
      if (parameter === 'octaves') settings.octaves = Math.round(value);
      else if (parameter === 'autoFaderDepthDb') settings.autoFaderDepthDb = Math.round(value * 2) / 2;
      else if (parameter === 'gate' || parameter === 'swing' || parameter === 'rateMs') settings[parameter] = value;
      moduleState.settings.arpeggiator = settings;
      this.renderOpenArpeggiatorEditor(moduleNumber, settings);
      this.commitPatternChange();
      if (parameter === 'autoFaderDepthDb') void this.syncNativeEngine();
      return;
    }

    if (control.startsWith('tranceGate:')) {
      const parameter = control.slice('tranceGate:'.length);
      const ranges: Record<string, readonly [number, number]> = {
        gate: [5, 100], depth: [0, 100], attackMs: [0.1, 100], releaseMs: [0.1, 100], swing: [0, 75], rateMs: [20, 2_000],
      };
      const range = ranges[parameter];
      if (!range) return;
      // Attack e Release em log, como o Swift.
      const mapped = parameter === 'attackMs' || parameter === 'releaseMs'
        ? range[0] * (range[1] / range[0]) ** progress
        : range[0] + (range[1] - range[0]) * progress;
      const settings = readTranceGateSettings({ ...readTranceGateSettings(moduleState.settings.tranceGate),
        [parameter]: mapped });
      moduleState.settings.tranceGate = settings;
      // O Pulse abre como página do Settings ou como modal próprio.
      if (this.currentModalModuleNumber === moduleNumber) {
        const editor = this.modal?.querySelector<HTMLElement>('[data-trance-gate-editor]');
        if (editor) editor.outerHTML = createTranceGateMarkup(settings, this.metronome.getBpm());
      }
      this.commitPatternChange();
      return;
    }

    const separator = control.indexOf(':');
    const effectKind = control.slice(0, separator);
    const effectControl = control.slice(separator + 1);
    if (!isModuleEffectKind(effectKind) || !effectControl) return;
    const ranges: Record<string, readonly [number, number]> = {
      'compressor:thresholdDb': [-60, 0],
      'compressor:ratio': [1, 20],
      'compressor:gainDb': [-24, 24],
      'compressor:attackMs': [1, 250],
      'compressor:releaseMs': [5, 3_000],
      'compressor:mix': [0, 100],
      'reverb:decay': [10, 100],
      'reverb:dampen': [0, 100],
      'reverb:size': [0, 100],
      'reverb:mix': [0, 100],
      'reverb:mod': [0, 100],
      'reverb:lowCutHz': [20, 1_000],
      'delay:feedback': [0, 95],
      'delay:mix': [0, 100],
      'delay:milliseconds': [1, 2_000],
      'rotary:slowHz': [0.2, 2],
      'rotary:fastHz': [2, 10],
      'rotary:rampSeconds': [0.1, 10],
      'rotary:depth': [0, 100],
      'rotary:mix': [0, 100],
      'chorus:rateHz': [0.05, 8],
      'chorus:depth': [0, 100],
      'chorus:mix': [0, 100],
      'wah:rateHz': [0.05, 8],
      'wah:depth': [0, 100],
      'wah:resonance': [0, 100],
      'wah:envelope': [0, 100],
      'wah:mix': [0, 100],
      'phaser:rateHz': [0.05, 8],
      'phaser:depth': [0, 100],
      'phaser:feedback': [0, 90],
      'phaser:mix': [0, 100],
      'amp:drive': [0, 100],
      'amp:tone': [0, 100],
      'amp:levelDb': [-24, 12],
      'amp:mix': [0, 100],
      'lofi:rateHz': [0.05, 8],
      'lofi:amountSemitones': [0, 1],
      'lofi:noiseDb': [-36, 0],
      'cutoffEnvelope:attackMs': [0, 5_000],
      'cutoffEnvelope:decayMs': [0, 5_000],
      'cutoffEnvelope:sustain': [0, 100],
      'cutoffEnvelope:releaseMs': [0, 5_000],
      'cutoffEnvelope:depthOctaves': [0, 8],
      ...VOCODER_EFFECT_RANGES,
    };
    const range = ranges[control];
    if (!range) return;
    // Sem o Vocoder no módulo o mapa fica parado: criar os ajustes ligaria o Vocoder.
    if (effectKind === 'vocoder' && !hasVocoder(moduleState.settings)) return;
    const value = effectRangeValue(control, range, progress);
    const settings = readModuleEffectSettings(effectKind, moduleState.settings[effectKind]);
    const reverbMixes = effectKind === 'reverb' && (effectControl === 'mix' || effectControl === 'decay')
      ? ensureReverbMixPresets(moduleState.settings) : null;
    (settings as unknown as Record<string, number | string | boolean>)[effectControl] = value;
    moduleState.settings[effectKind] = settings;
    if (reverbMixes && (effectControl === 'mix' || effectControl === 'decay')) reverbMixes[readReverbSpace(moduleState.settings.reverbSpace)][effectControl] = value;
    this.markPlayerStateChanged();
  }

  private tapMappedModuleDelay(moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readModuleDelaySettings(moduleState.settings.delay);
    if (settings.sync) return;
    const timestamp = performance.now();
    const previousTap = this.lastDelayTapAt;
    this.lastDelayTapAt = timestamp;
    if (previousTap === null) return;
    const interval = Math.round(timestamp - previousTap);
    if (interval < 120 || interval > 2_000) return;
    settings.milliseconds = interval;
    moduleState.settings.delay = settings;
    this.markPlayerStateChanged();
  }

  private handleModuleEqTypeButton(button: HTMLButtonElement, moduleNumber: number): void {
    const bandIndex = Number.parseInt(button.dataset.moduleEqType ?? '', 10);
    const requestedType = button.dataset.moduleEqTypeValue ?? '';
    if (!Number.isInteger(bandIndex) || !isAllowedEqBandType(bandIndex, requestedType)) return;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const bands = readModuleEqBands(moduleState.settings.eqBands);
    const band = bands[bandIndex];
    if (!band) return;
    band.type = requestedType;
    if (requestedType === 'low-cut' || requestedType === 'high-cut') band.gain = 0;
    moduleState.settings.eqBands = bands;
    if (this.modal) this.updateModuleEqCurve(this.modal, bands, bandIndex);
    const point = this.modal?.querySelector<HTMLElement>(`[data-module-eq-band="${bandIndex}"]`);
    if (point) point.style.cssText = `--eq-band-color:${point.style.getPropertyValue('--eq-band-color')};${eqHandlePosition(band)}`;
    if (this.modal) this.selectModuleEqBand(this.modal, bandIndex);
    const readout = this.modal?.querySelector<HTMLElement>(`[data-module-eq-readout="${bandIndex}"]`);
    const gain = readout?.querySelector<HTMLElement>('[data-eq-gain]');
    if (gain) gain.textContent = isEqCutType(band.type) ? '—' : formatEqGain(band.gain);
    const shape = readout?.querySelector('.module-eq-shape');
    if (shape) shape.outerHTML = createEqShapeControl(band, bandIndex);
    for (const option of button.parentElement?.querySelectorAll<HTMLButtonElement>('button[data-module-eq-type]') ?? []) {
      const selected = option === button;
      option.classList.toggle('is-selected', selected);
      option.setAttribute('aria-pressed', String(selected));
    }
    this.markPlayerStateChanged();
  }

  private startEqBandDrag(event: PointerEvent, moduleNumber: number): void {
    if (event.pointerType === 'mouse' && event.button !== 0) return;
    const target = event.target;
    const drag = this.eqBandDrag;
    if (drag) {
      if (event.pointerType === 'touch' && event.pointerId !== drag.pointerId && drag.qualityPointer === null
          && target instanceof Element && drag.plot.contains(target)) {
        event.preventDefault();
        drag.qualityPointer = event.pointerId;
        drag.lastQualityY = event.clientY;
        drag.adjustingQuality = true;
        drag.plot.setPointerCapture(event.pointerId);
      }
      return;
    }
    const handle = target instanceof Element ? target.closest<HTMLElement>('[data-module-eq-band]') : null;
    const plot = handle?.closest<HTMLElement>('[data-module-eq-plot]');
    const bandIndex = Number(handle?.dataset.moduleEqBand);
    const state = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!handle || !plot || !state || !Number.isInteger(bandIndex)) return;
    const band = readModuleEqBands(state.settings.eqBands)[bandIndex];
    const bounds = plot.getBoundingClientRect();
    if (!band || bounds.width <= 0 || bounds.height <= 0) return;
    event.preventDefault();
    plot.setPointerCapture(event.pointerId);
    this.eqBandDrag = { bandIndex, moduleNumber, plot, pointerId: event.pointerId,
      offsetX: bounds.left + bounds.width * eqXFromFrequency(band.frequency) / MODULE_EQ_WIDTH - event.clientX,
      offsetY: bounds.top + bounds.height * eqYFromGain(band.gain) / MODULE_EQ_HEIGHT - event.clientY,
      qualityPointer: null, lastQualityY: 0, adjustingQuality: false };
    handle.classList.add('is-dragging');
    this.selectModuleEqBand(plot.closest<HTMLElement>('.module-eq-editor') ?? plot, bandIndex);
  }

  // Banda selecionada, como o selectedBand do Swift: borda branca no cartão e na alça.
  private selectModuleEqBand(container: ParentNode, bandIndex: number): void {
    for (const element of container.querySelectorAll<HTMLElement>('[data-module-eq-band], [data-module-eq-readout]')) {
      const index = Number(element.dataset.moduleEqBand ?? element.dataset.moduleEqReadout);
      element.classList.toggle('is-selected', index === bandIndex);
    }
  }

  private moveEqBandDrag(event: PointerEvent): void {
    const drag = this.eqBandDrag;
    if (!drag) return;
    if (event.pointerId === drag.qualityPointer) {
      event.preventDefault();
      this.adjustHeldBandQuality(drag, drag.lastQualityY - event.clientY);
      drag.lastQualityY = event.clientY;
    } else if (event.pointerId === drag.pointerId && !drag.adjustingQuality) {
      event.preventDefault();
      this.updateEqBandFromPointer(drag, event.clientX + drag.offsetX, event.clientY + drag.offsetY);
    }
  }

  private adjustHeldBandQuality(drag: EqBandDrag, delta: number): void {
    const state = this.getActivePresetState()?.modules[drag.moduleNumber - 1];
    if (!state || !delta) return;
    const bands = readModuleEqBands(state.settings.eqBands);
    const band = bands[drag.bandIndex];
    if (!band) return;
    band.q = Math.min(12, Math.max(0.1, band.q * Math.pow(120, delta / 240)));
    state.settings.eqBands = bands;
    const readout = this.modal?.querySelector<HTMLElement>('[data-module-eq-readout="' + drag.bandIndex + '"]');
    const input = readout?.querySelector<HTMLInputElement>('[data-module-eq-q]');
    const output = readout?.querySelector<HTMLOutputElement>('[data-eq-q-value]');
    if (input) {
      input.value = String(eqQualityToRatio(band.q));
      input.setAttribute('aria-valuetext', band.q.toFixed(2));
      input.closest<HTMLElement>('.module-eq-q-control')?.style.setProperty('--eq-q', input.value);
    }
    if (output) output.value = band.q.toFixed(2);
    this.updateModuleEqCurve(drag.plot, bands, drag.bandIndex);
    this.scheduleNativeEngineSync();
  }

  private endEqBandDrag(event: PointerEvent): void {
    const drag = this.eqBandDrag;
    if (!drag) return;
    if (drag.qualityPointer === event.pointerId) {
      drag.qualityPointer = null;
      return;
    }
    if (drag.pointerId !== event.pointerId) return;
    this.eqBandDrag = null;
    drag.plot.querySelector('[data-module-eq-band="' + drag.bandIndex + '"]')?.classList.remove('is-dragging');
    for (const pointer of [drag.pointerId, drag.qualityPointer]) {
      if (pointer !== null && drag.plot.hasPointerCapture(pointer)) drag.plot.releasePointerCapture(pointer);
    }
    this.markPlayerStateChanged();
  }

  private updateEqBandFromPointer(drag: EqBandDrag, clientX: number, clientY: number): void {
    const bounds = drag.plot.getBoundingClientRect();
    if (bounds.width <= 0 || bounds.height <= 0) return;
    const xRatio = Math.min(1, Math.max(0, (clientX - bounds.left) / bounds.width));
    const yRatio = Math.min(1, Math.max(0, (clientY - bounds.top) / bounds.height));
    const moduleState = this.getActivePresetState()?.modules[drag.moduleNumber - 1];
    if (!moduleState) return;
    const bands = readModuleEqBands(moduleState.settings.eqBands);
    const band = bands[drag.bandIndex];
    if (!band) return;
    band.frequency = eqFrequencyFromRatio(xRatio);
    band.gain = band.type === 'low-cut' || band.type === 'high-cut' ? 0 : eqGainFromRatio(yRatio);
    moduleState.settings.eqBands = bands;

    const point = drag.plot.querySelector<HTMLElement>(`[data-module-eq-band="${drag.bandIndex}"]`);
    if (point) point.style.cssText = `--eq-band-color:${point.style.getPropertyValue('--eq-band-color')};${eqHandlePosition(band)}`;
    this.updateModuleEqCurve(drag.plot, bands, drag.bandIndex);
    const readout = this.modal?.querySelector<HTMLElement>(`[data-module-eq-readout="${drag.bandIndex}"]`);
    const frequency = readout?.querySelector<HTMLElement>('[data-eq-frequency]');
    const gain = readout?.querySelector<HTMLElement>('[data-eq-gain]');
    if (frequency) frequency.textContent = formatEqFrequency(band.frequency);
    if (gain) gain.textContent = isEqCutType(band.type) ? '—' : formatEqGain(band.gain);
    // O estado só é persistido no fim do gesto, mas o motor precisa receber
    // frequência e ganho enquanto a banda se move para o EQ responder ao vivo.
    this.scheduleNativeEngineSync();
  }

  private updateModuleEqQ(modal: HTMLElement, input: HTMLInputElement, moduleNumber: number): void {
    const bandIndex = Number.parseInt(input.dataset.moduleEqQ ?? '', 10);
    const requestedValue = Number(input.value);
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !Number.isInteger(bandIndex) || !Number.isFinite(requestedValue)) return;
    const bands = readModuleEqBands(moduleState.settings.eqBands);
    const band = bands[bandIndex];
    if (!band) return;
    band.q = eqQualityFromRatio(requestedValue);
    moduleState.settings.eqBands = bands;
    const control = input.closest<HTMLElement>('.module-eq-q-control');
    control?.style.setProperty('--eq-q', String(eqQualityToRatio(band.q)));
    input.setAttribute('aria-valuetext', band.q.toFixed(2));
    const output = control?.querySelector<HTMLOutputElement>('[data-eq-q-value]');
    if (output) output.value = band.q.toFixed(2);
    this.updateModuleEqCurve(modal, bands, bandIndex);
    this.markPlayerStateChanged();
  }

  private updateModuleEqCurve(container: ParentNode, bands: readonly ModuleEqBand[], bandIndex: number): void {
    container.querySelector('[data-module-eq-curve]')?.setAttribute('d', createEqCurve(bands));
    const band = bands[bandIndex];
    if (!band) return;
    const line = createEqCurve([band]);
    container.querySelector('[data-eq-band-line="' + bandIndex + '"]')?.setAttribute('d', line);
    container.querySelector('[data-eq-band-fill="' + bandIndex + '"]')?.setAttribute('d',
      line + ' L' + MODULE_EQ_WIDTH + ' ' + MODULE_EQ_HEIGHT / 2 + ' L0 ' + MODULE_EQ_HEIGHT / 2 + ' Z');
  }

  private selectCutoffFilterType(modal: HTMLElement, moduleNumber: number, type: string | undefined): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !CUTOFF_FILTER_TYPES.includes(type as CutoffFilterType)) return;
    moduleState.settings.cutoffFilterType = type;
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-cutoff-filter-type]')) {
      const selected = button.dataset.cutoffFilterType === type;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    }
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
  }

  private updateModuleEffectControl(modal: HTMLElement, input: HTMLInputElement, moduleNumber: number): void {
    const kind = input.dataset.moduleEffectKind;
    const key = input.dataset.moduleEffectControl;
    const value = Number(input.value);
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !isModuleEffectKind(kind) || !key || !Number.isFinite(value)) return;
    if (kind === 'vocoder' && !hasVocoder(moduleState.settings)) return;

    const settings = readModuleEffectSettings(kind, moduleState.settings[kind]);
    if (!(key in settings)) return;
    const reverbMixes = kind === 'reverb' && (key === 'mix' || key === 'decay') ? ensureReverbMixPresets(moduleState.settings) : null;
    (settings as unknown as Record<string, number | string>)[key] = value;
    moduleState.settings[kind] = settings;
    if (reverbMixes && (key === 'mix' || key === 'decay')) reverbMixes[readReverbSpace(moduleState.settings.reverbSpace)][key] = value;

    const progress = rangeInputProgress(input, value);
    input.closest<HTMLElement>('.module-effect-knob')
      ?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
    input.closest<HTMLElement>('.module-effect-knob')
      ?.style.setProperty('--knob-progress', String(progress));
    const formatted = formatModuleEffectValue(kind, key, value, readReverbSpace(moduleState.settings.reverbSpace));
    input.setAttribute('aria-valuetext', formatted);
    const output = input.closest<HTMLElement>('.module-effect-knob')
      ?.querySelector<HTMLOutputElement>(`[data-module-effect-output="${key}"]`);
    if (output) output.value = formatted;
    if (kind === 'compressor' && key === 'ratio') {
      const ratio = modal.querySelector<HTMLElement>('[data-compressor-ratio]');
      if (ratio) ratio.textContent = `${value.toFixed(1)}:1`;
    }
    if (kind === 'delay' && key === 'milliseconds') {
      const display = modal.querySelector<HTMLOutputElement>('[data-module-delay-display]');
      if (display) display.value = `${Math.round(value)} ms`;
    }
    this.markPlayerStateChanged();
  }

  private toggleModuleEffectPower(button: HTMLButtonElement, moduleNumber: number): void {
    const kind = button.dataset.moduleEffectPower;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !kind) return;
    if (kind === 'arpeggiator' || kind === 'trance-gate') {
      const settings = kind === 'arpeggiator'
        ? readArpeggiatorSettings(moduleState.settings.arpeggiator)
        : readTranceGateSettings(moduleState.settings.tranceGate);
      settings.enabled = !settings.enabled;
      moduleState.settings[kind === 'trance-gate' ? 'tranceGate' : kind] = settings;
      button.classList.toggle('is-on', settings.enabled);
      button.classList.toggle('is-off', !settings.enabled);
      button.textContent = settings.enabled ? 'ON' : 'OFF';
      button.setAttribute('aria-pressed', String(settings.enabled));
      this.commitPatternChange();
      return;
    }
    if (kind === 'eq') {
      const enabled = moduleState.settings.eqEnabled === false;
      moduleState.settings.eqEnabled = enabled;
      button.classList.toggle('is-on', enabled);
      button.classList.toggle('is-off', !enabled);
      button.textContent = enabled ? 'ON' : 'OFF';
      button.setAttribute('aria-pressed', String(enabled));
      this.markPlayerStateChanged();
      return;
    }
    // O Vocoder não tem ON próprio: quem corta o som é o ON/OFF do módulo.
    if (!isModuleEffectKind(kind) || kind === 'vocoder') return;
    const settings = readModuleEffectSettings(kind, moduleState.settings[kind]) as { enabled: boolean };
    settings.enabled = !settings.enabled;
    moduleState.settings[kind] = settings;
    if (kind === 'compressor' && !settings.enabled) this.renderModuleAnalysis([]);
    button.classList.toggle('is-on', settings.enabled);
    button.classList.toggle('is-off', !settings.enabled);
    button.textContent = settings.enabled ? 'ON' : 'OFF';
    button.setAttribute('aria-pressed', String(settings.enabled));
    button.closest<HTMLElement>('[data-module-effect-editor]')?.classList.toggle('is-disabled', !settings.enabled);
    this.markPlayerStateChanged();
  }

  private toggleModuleRotaryCabinet(button: HTMLButtonElement): void {
    const moduleState = this.getActivePresetState()?.modules[6];
    if (!moduleState) return;
    const rotary = readModuleRotarySettings(moduleState.settings.rotary);
    rotary.cabinetEnabled = !rotary.cabinetEnabled;
    moduleState.settings.rotary = rotary;
    button.classList.toggle('is-selected', rotary.cabinetEnabled);
    button.setAttribute('aria-pressed', String(rotary.cabinetEnabled));
    this.markPlayerStateChanged();
  }

  private toggleModuleVibesVinyl(button: HTMLButtonElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const vibes = readModuleLoFiSettings(moduleState.settings.lofi);
    vibes.vinylEnabled = !vibes.vinylEnabled;
    moduleState.settings.lofi = vibes;
    button.classList.toggle('is-selected', vibes.vinylEnabled);
    button.setAttribute('aria-pressed', String(vibes.vinylEnabled));
    button.textContent = vibes.vinylEnabled ? 'ON' : 'OFF';
    this.markPlayerStateChanged();
  }

  private showModuleResetConfirmation(modal: HTMLElement, moduleNumber: number): void {
    if (modal.querySelector('[data-module-reset-confirmation]')) return;
    const confirmation = document.createElement('div');
    confirmation.className = 'module-processor-reset-confirmation';
    confirmation.dataset.moduleResetConfirmation = '';
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.setAttribute('aria-label', `Confirmar reset do módulo ${moduleDisplayName(moduleNumber)}`);
    confirmation.innerHTML = `
      <div>
        <span>Módulo ${moduleDisplayName(moduleNumber)}</span>
        <strong>Resetar o módulo?</strong>
        <p>Todos os parâmetros deste módulo voltarão aos valores iniciais. O timbre e o volume continuam.</p>
        <footer>
          <button type="button" data-module-reset-choice="cancel">Cancelar</button>
          <button class="is-danger" type="button" data-module-reset-choice="confirm">Resetar</button>
        </footer>
      </div>
    `;
    (mobilePlayer || desktopPlayer ? modal : modal.querySelector('.player-modal__surface'))?.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-module-reset-choice="cancel"]')?.focus();
  }

  private catalogModuleDefaults(sound: FixedSoundDefinition | null): Record<string, unknown> | null {
    if (!sound) return null;
    const category = this.soundCatalog.getCategory(sound.category);
    if (!category?.applyModuleDefaults) return null;
    const categoryDefaults = mergeSettings(this.soundCatalog.defaultSettings.modules1To6, category.defaultSettings.modules1To6);
    const defaults = sound.moduleSettings ? mergeSettings(categoryDefaults, sound.moduleSettings.modules1To6) : categoryDefaults;
    // Release por nota pertence ao kit e é consultado pelo motor no timbre atual.
    delete defaults.drumZeroReleaseNotes;
    return defaults;
  }

  // Timbres User (SF2 do usuário) herdam a configuração da categoria Grand Piano.
  private userSoundDefaults(): Record<string, unknown> | null {
    const category = this.soundCatalog.categories.find((item) => item.name.trim().toLowerCase() === 'grand piano')
      ?? this.soundCatalog.getCategory('category-01');
    if (!category?.applyModuleDefaults) return null;
    const defaults = mergeSettings(this.soundCatalog.defaultSettings.modules1To6, category.defaultSettings.modules1To6);
    delete defaults.drumZeroReleaseNotes;
    return defaults;
  }

  private timbreModuleDefaults(timbreId: string | null | undefined): Record<string, unknown> | null {
    const sound = savedCatalogSound(this.soundCatalog, timbreId);
    if (sound) return this.catalogModuleDefaults(sound);
    return timbreId?.startsWith('user:') ? this.userSoundDefaults() : null;
  }

  private librarySoundSettings(module: ModulePresetState, moduleNumber: number, sound: FixedSoundDefinition | null): Record<string, unknown> {
    // A categoria navegada na biblioteca pode ser diferente da que está soando.
    const currentSound = savedCatalogSound(this.soundCatalog, module.timbreId);
    const currentCategory = currentSound?.category
      ?? (module.timbreId?.startsWith('user:') ? 'user' : null);
    // Na mesma categoria o módulo mantém os ajustes, a não ser que um dos timbres tenha
    // ajustes próprios (ex.: Felt Grand Bz sem o cutoff do velocity): aí volta ao padrão do novo.
    // drumZeroReleaseNotes belongs to the kit (the engine reads it directly), not to the module settings.
    const ownDefaults = (item: FixedSoundDefinition | null) => Object.keys(item?.moduleSettings?.modules1To6 ?? {})
      .some((key) => key !== 'drumZeroReleaseNotes');
    const switchesOwnDefaults = currentSound?.id !== sound?.id && (ownDefaults(sound) || ownDefaults(currentSound));
    if (currentCategory === (sound?.category ?? 'user') && !switchesOwnDefaults) return module.settings;
    const factory = createDefaultModuleSettings(moduleNumber - 1);
    const catalogDefaults = sound ? this.catalogModuleDefaults(sound) : this.userSoundDefaults();
    return {
      ...(catalogDefaults ? mergeSettings(factory, catalogDefaults) : factory),
      ...moduleNoiseSettings(module.settings),
      outputRoute: module.settings.outputRoute,
    };
  }

  // Volta os parâmetros ao padrão de fábrica do timbre selecionado.
  private confirmModuleReset(moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const moduleDefaults = createDefaultModuleSettings(moduleNumber - 1);
    const catalogDefaults = this.timbreModuleDefaults(moduleState.timbreId);
    const defaults = catalogDefaults ? mergeSettings(moduleDefaults, catalogDefaults) : moduleDefaults;
    const drum = findDrumCatalogSound(this.soundCatalog, moduleState.timbreId);
    const previousVocoder = hasVocoder(moduleState.settings) ? readModuleVocoderSettings(moduleState.settings.vocoder) : null;
    moduleState.settings = {
      ...(drum && !catalogDefaults ? settingsForSoundSelection(defaults, true) : defaults),
      synthPresets: moduleState.settings.synthPresets ?? defaults.synthPresets,
      ...(moduleNumber === 8 ? {
        synthPresetNames: this.synthPresetNames(moduleState),
        synthPresetColors: readSynthPresetColors(moduleState.settings.synthPresetColors),
      } : {}),
    };
    // O som do módulo continua: o Vocoder volta aos valores iniciais, no lugar dele.
    if (previousVocoder) moduleState.settings.vocoder = resetVocoder(previousVocoder);
    moduleState.midiInputId = null;
    const trigger = this.modalTrigger ?? this.root;
    this.markPlayerStateChanged();
    this.openModal('module-settings', moduleNumber, trigger, true);
    this.setStatus(`Módulo ${moduleDisplayName(moduleNumber)} resetado.`);
  }

  private showProcessorResetConfirmation(
    modal: HTMLElement,
    moduleNumber: number,
    processor: ModuleSettingsPage | ModuleEffectKind | 'performance',
  ): void {
    if (modal.querySelector('[data-processor-reset-confirmation]')) return;
    const label = processor === 'performance' ? 'Performance' : processor === 'general' ? 'Geral' : processor === 'eq' ? 'EQ'
      : processor === 'envelope' ? 'Envelope' : processor === 'vocoder' || processor === 'vocoder-library' ? VOCODER_NAME
        : processor === 'compressor' ? 'Compressor'
          : processor === 'reverb' ? 'Reverb'
            : processor === 'rotary' ? 'Rotary'
              : processor === 'chorus' ? 'Chorus'
                : processor === 'wah' ? 'Wah'
                : processor === 'phaser' ? 'Phaser'
                : processor === 'amp' ? 'Amp'
                : processor === 'lofi' ? 'Vibes'
                  : processor === 'cutoffEnvelope' ? 'Env-Filter' : 'Delay';
    const confirmation = document.createElement('div');
    confirmation.className = 'module-processor-reset-confirmation';
    // Guarda o processador desta confirmação: dentro do Config em páginas o
    // Cancelar/Resetar do rodapé precisa saber de qual aba ela veio, já que
    // o fechamento não é reaberto por aba (processorKind fica fixo em
    // 'module-settings').
    confirmation.dataset.processorResetConfirmation = processor;
    // O Swift declara a mensagem (vazia fora do Synth): o macOS alinha o título à esquerda.
    if (mobilePlayer || desktopPlayer) confirmation.dataset.alertLeft = '';
    confirmation.setAttribute('role', 'alertdialog');
    confirmation.setAttribute('aria-modal', 'true');
    confirmation.setAttribute('aria-label', `Confirmar reset de ${label} do módulo ${moduleDisplayName(moduleNumber)}`);
    // Mac/iPad: o alerta do editor do módulo é sempre o mesmo, com a mensagem vazia.
    confirmation.innerHTML = mobilePlayer || desktopPlayer ? `
      <div>
        <strong>Restaurar os parâmetros desta\u00a0página?</strong>
        <footer>
          <button type="button" data-processor-reset-choice="cancel">Cancelar</button>
          <button class="is-danger" type="button" data-processor-reset-choice="confirm">Restaurar</button>
        </footer>
      </div>
    ` : `
      <div>
        <span>${label}</span>
        <strong>Resetar ${label}?</strong>
        <p>Os parâmetros desta página voltarão aos valores de fábrica.</p>
        <footer>
          <button type="button" data-processor-reset-choice="cancel">Cancelar</button>
          <button class="is-danger" type="button" data-processor-reset-choice="confirm">Resetar</button>
        </footer>
      </div>
    `;
    (mobilePlayer || desktopPlayer ? modal : modal.querySelector('.player-modal__surface'))?.append(confirmation);
    confirmation.querySelector<HTMLButtonElement>('[data-processor-reset-choice="cancel"]')?.focus();
  }

  private confirmProcessorReset(moduleNumber: number, processor: ModuleSettingsPage | 'eq' | ModuleEffectKind): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    if (processor === 'vocoder' || processor === 'vocoder-library') {
      if (!hasVocoder(moduleState.settings)) return;
      moduleState.settings.vocoder = resetVocoder(readModuleVocoderSettings(moduleState.settings.vocoder));
      this.markPlayerStateChanged();
      void this.syncNativeEngine();
      this.openModal('module-settings', moduleNumber, this.modalTrigger ?? this.root, true);
      this.setStatus(`Vocoder resetado no módulo ${moduleDisplayName(moduleNumber)}.`);
      return;
    }
    // O Reset usa o padrão do timbre e afeta apenas a página ativa.
    const moduleDefaults = createDefaultModuleSettings(moduleNumber - 1);
    const catalogDefaults = this.timbreModuleDefaults(moduleState.timbreId);
    const reference = catalogDefaults ? mergeSettings(moduleDefaults, catalogDefaults) : moduleDefaults;
    if (catalogDefaults && (processor === 'general' || processor === 'envelope')) {
      Object.assign(moduleState.settings, {
        gainDb: reference.gainDb,
        gainLimiterEnabled: reference.gainLimiterEnabled === true,
        noVelocitySensitivity: reference.noVelocitySensitivity,
        modulationMode: reference.modulationMode,
        modulationRateHz: reference.modulationRateHz,
        lfoIntensity: reference.lfoIntensity,
        tremoloIntensity: reference.tremoloIntensity,
        panIntensity: reference.panIntensity,
        voiceMode: reference.voiceMode,
        legato: reference.legato,
        polyphony: reference.polyphony,
        glideMode: reference.glideMode,
        glideMs: reference.glideMs,
        glideSync: reference.glideSync,
        glideVelocityEnabled: reference.glideVelocityEnabled,
        glideVelocityInverted: reference.glideVelocityInverted,
        glideVelocityThreshold: reference.glideVelocityThreshold,
        velocityCurve: reference.velocityCurve,
        velocityCeiling: reference.velocityCeiling,
        cutoffFilterType: reference.cutoffFilterType,
        cutoffEnvelope: reference.cutoffEnvelope,
        filterVelocityEnabled: reference.filterVelocityEnabled,
        filterVelocityCutoffHz: reference.filterVelocityCutoffHz,
        filterVelocityCurve: reference.filterVelocityCurve,
      });
    }
    const restore = <T>(key: string, read: (value: unknown) => T, enabled?: boolean) => {
      const value = read(reference[key]) as T & { enabled?: boolean };
      if (!catalogDefaults && enabled !== undefined) value.enabled = enabled;
      moduleState.settings[key] = value;
    };
    if (processor === 'eq') {
      moduleState.settings.eqBands = readModuleEqBands(reference.eqBands);
      if (catalogDefaults) moduleState.settings.eqEnabled = reference.eqEnabled;
    } else if (processor === 'general') {
      moduleState.settings.cutoffHz = reference.cutoffHz;
      moduleState.settings.gainDb = reference.gainDb;
      moduleState.settings.gainLimiterEnabled = reference.gainLimiterEnabled === true;
      moduleState.settings.velocityLimit = reference.velocityLimit;
      moduleState.settings.velocityFloor = reference.velocityFloor ?? 0;
    } else if (processor === 'envelope') {
      if (findDrumCatalogSound(this.soundCatalog, moduleState.timbreId)) {
        reference.releaseMs = MODULE_ENVELOPE_LIMITS.releaseMs;
      }
      for (const key of ['attackMs', 'releaseMs', 'holdMs', 'decayMs', 'sustainDb'] as const) {
        this.setSharedEnvelopeValue(moduleState, moduleNumber, key, Number(reference[key]));
      }
      moduleState.settings.cutoffHz = reference.cutoffHz;
      moduleState.settings.velocityLimit = reference.velocityLimit;
      moduleState.settings.velocityFloor = reference.velocityFloor ?? 0;
    } else if (processor === 'arpeggiator') {
      restore('arpeggiator', readArpeggiatorSettings,
        readArpeggiatorSettings(moduleState.settings.arpeggiator).enabled);
    } else if (processor === 'trance-gate') {
      restore('tranceGate', readTranceGateSettings,
        readTranceGateSettings(moduleState.settings.tranceGate).enabled);
    } else if (processor === 'compressor') {
      restore('compressor', readModuleCompressorSettings,
        readModuleCompressorSettings(moduleState.settings.compressor).enabled);
    } else if (processor === 'reverb') {
      restore('reverb', readModuleReverbSettings,
        readModuleReverbSettings(moduleState.settings.reverb).enabled);
      moduleState.settings.reverbSpace = reference.reverbSpace;
      moduleState.settings.reverbSpaces = reference.reverbSpaces
        ? cloneSettings(reference.reverbSpaces as Record<string, unknown>) : undefined;
    } else if (processor === 'rotary') {
      restore('rotary', readModuleRotarySettings,
        readModuleRotarySettings(moduleState.settings.rotary).enabled);
    } else if (processor === 'chorus') {
      restore('chorus', readModuleChorusSettings,
        readModuleChorusSettings(moduleState.settings.chorus).enabled);
    } else if (processor === 'wah') {
      restore('wah', readModuleWahSettings, readModuleWahSettings(moduleState.settings.wah).enabled);
    } else if (processor === 'phaser') {
      restore('phaser', readModulePhaserSettings, readModulePhaserSettings(moduleState.settings.phaser).enabled);
    } else if (processor === 'amp') {
      restore('amp', readModuleAmpSettings, readModuleAmpSettings(moduleState.settings.amp).enabled);
    } else if (processor === 'lofi') {
      restore('lofi', readModuleLoFiSettings,
        readModuleLoFiSettings(moduleState.settings.lofi).enabled);
    } else if (processor === 'cutoffEnvelope') {
      restore('cutoffEnvelope', readModuleCutoffEnvelopeSettings,
        readModuleCutoffEnvelopeSettings(moduleState.settings.cutoffEnvelope).enabled);
      moduleState.settings.cutoffFilterType = reference.cutoffFilterType;
    } else {
      restore('delay', readModuleDelaySettings,
        readModuleDelaySettings(moduleState.settings.delay).enabled);
    }
    const trigger = this.modalTrigger ?? this.root;
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
    this.openModal(this.currentModalKind === 'module-settings' ? 'module-settings'
      : processor === 'eq' ? 'module-eq'
        : processor === 'compressor' ? 'module-compressor'
          : processor === 'reverb' ? 'module-reverb'
            : processor === 'rotary' ? 'module-rotary'
              : processor === 'chorus' ? 'module-chorus'
                : processor === 'wah' ? 'module-wah'
                : processor === 'phaser' ? 'module-phaser'
                : processor === 'amp' ? 'module-amp'
                : processor === 'lofi' ? 'module-lofi'
                : processor === 'cutoffEnvelope' ? 'module-env-filter' : 'module-delay',
      moduleNumber, trigger, true);
    this.setStatus(`${processor === 'eq' ? 'EQ resetado para flat' : `${processor} resetado`} no módulo ${moduleDisplayName(moduleNumber)}.`);
  }

  private selectModuleRotarySpeed(modal: HTMLElement, button: HTMLButtonElement): void {
    const speed = button.dataset.moduleRotarySpeed;
    if (speed !== 'brake' && speed !== 'slow' && speed !== 'fast') return;
    this.setModuleRotarySpeed(speed, modal);
  }

  private ccLearnTargetForRotarySpeed(button: HTMLButtonElement): CcLearnTarget | null {
    const speed = button.dataset.moduleRotarySpeed;
    if ((this.currentModalKind !== 'module-rotary' && this.currentModalKind !== 'module-organ')
        || this.currentModalModuleNumber !== 7
        || (speed !== 'brake' && speed !== 'slow' && speed !== 'fast')) return null;
    return { kind: 'module-control', moduleNumber: 7, control: `rotary:speed:${speed}`, label: `Rotary ${speed === 'brake' ? 'Brake' : speed === 'fast' ? 'Fast' : 'Slow'}` };
  }

  private ccLearnTargetForRotaryToggle(): CcLearnTarget {
    return { kind: 'module-control', moduleNumber: 7, control: 'rotary:toggle', label: 'R-TG Slow/Fast' };
  }

  private startRotarySpeedLearn(event: PointerEvent, button: HTMLButtonElement, target: CcLearnTarget): void {
    if (!event.isPrimary || this.desktopRuntime || (event.pointerType === 'mouse' && event.button !== 0)) return;
    this.knobCcLearnGesture.start(event, () => {
      this.suppressNextCcControlClick = button;
      window.setTimeout(() => {
        if (this.suppressNextCcControlClick === button) this.suppressNextCcControlClick = null;
      }, 900);
      this.openCcLearn(target, button);
    });
  }

  private setModuleRotarySpeed(speed: 'brake' | 'slow' | 'fast', modal: HTMLElement | null = this.modal): void {
    // Índice 6 = módulo 7, o Organ — o único que o motor liga (ver
    // rotaryEnabled em performNativeEngineSync). Lia o índice 4 (módulo 5) e
    // os botões de velocidade não alcançavam o Leslie de verdade.
    const moduleState = this.getActivePresetState()?.modules[6];
    if (!moduleState) return;
    const settings = readModuleRotarySettings(moduleState.settings.rotary);
    const changed = settings.speed !== speed;
    settings.speed = speed;
    moduleState.settings.rotary = settings;
    for (const option of modal?.querySelectorAll<HTMLButtonElement>('[data-module-rotary-speed]') ?? []) {
      const selected = option.dataset.moduleRotarySpeed === speed;
      option.classList.toggle('is-selected', selected);
      option.setAttribute('aria-pressed', String(selected));
    }
    // Cor do Leslie do Bronze B3 (ponto do título e rotor) segue a velocidade.
    modal?.querySelector<HTMLElement>('[data-organ-leslie]')?.setAttribute('data-speed', speed);
    const toggle = modal?.querySelector<HTMLButtonElement>('[data-module-rotary-toggle]');
    if (toggle) {
      const fast = speed === 'fast';
      toggle.classList.toggle('is-selected', fast);
      toggle.setAttribute('aria-pressed', String(fast));
    }
    if (changed) {
      this.markPlayerStateChanged();
      this.scheduleNativeEngineSync();
    }
  }

  private toggleModuleRotarySpeed(modal: HTMLElement | null = this.modal): void {
    const moduleState = this.getActivePresetState()?.modules[6];
    if (!moduleState) return;
    const speed = readModuleRotarySettings(moduleState.settings.rotary).speed;
    this.setModuleRotarySpeed(speed === 'fast' ? 'slow' : 'fast', modal);
  }

  private receiveRotaryModulation(value: number, inputId: string | null): boolean {
    if (this.liteMode) return false;
    const moduleState = this.getActivePresetState()?.modules[6];
    if (!moduleState?.enabled || !moduleState.modulationInputEnabled
        || (this.soloedModuleNumber != null && this.soloedModuleNumber !== 7)
        || (inputId !== null && moduleState.midiInputId && moduleState.midiInputId !== inputId)
        || readModuleModulationMode(moduleState.settings) !== 'rotary') return false;
    const speed = value >= 64 ? 'fast' : 'slow';
    if (readModuleRotarySettings(moduleState.settings.rotary).speed !== speed) this.setModuleRotarySpeed(speed);
    return true;
  }

  private selectModuleDelayDivision(modal: HTMLElement, button: HTMLButtonElement, moduleNumber: number): void {
    const division = button.dataset.moduleDelayDivision;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !division || !(DELAY_DIVISIONS as readonly string[]).includes(division)) return;
    const settings = readModuleDelaySettings(moduleState.settings.delay);
    settings.division = division;
    moduleState.settings.delay = settings;
    for (const option of modal.querySelectorAll<HTMLButtonElement>('[data-module-delay-division]')) {
      const selected = option === button;
      option.classList.toggle('is-selected', selected);
      option.setAttribute('aria-pressed', String(selected));
    }
    // A divisão vale sobre uma batida: o BPM com Sync, ou os ms do knob sem ele.
    this.markPlayerStateChanged();
  }

  private toggleModuleDelaySync(modal: HTMLElement, button: HTMLButtonElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readModuleDelaySettings(moduleState.settings.delay);
    settings.sync = !settings.sync;
    // Ligar ou desligar o Sync não muda o eco: o knob guarda a batida do BPM.
    if (settings.sync) settings.milliseconds = delayMillisecondsForBpm(this.metronome.getBpm(), '1/4');
    moduleState.settings.delay = settings;
    button.classList.toggle('is-selected', settings.sync);
    button.setAttribute('aria-pressed', String(settings.sync));
    this.renderModuleDelaySyncState(modal, moduleNumber);
    this.markPlayerStateChanged();
  }

  private renderModuleDelaySyncState(modal: HTMLElement, moduleNumber: number): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    const settings = readModuleDelaySettings(moduleState.settings.delay);
    const bpm = this.metronome.getBpm();
    const milliseconds = settings.sync
      ? delayMillisecondsForBpm(bpm, '1/4')
      : settings.milliseconds;
    if (settings.sync && settings.milliseconds !== milliseconds) {
      settings.milliseconds = milliseconds;
      moduleState.settings.delay = settings;
    }
    const tap = modal.querySelector<HTMLButtonElement>('[data-module-delay-tap]');
    const sync = modal.querySelector<HTMLButtonElement>('[data-module-delay-sync]');
    const input = modal.querySelector<HTMLInputElement>('[data-module-effect-control="milliseconds"]');
    const display = modal.querySelector<HTMLOutputElement>('[data-module-delay-display]');
    if (tap) tap.disabled = settings.sync;
    if (sync) {
      sync.classList.toggle('is-selected', settings.sync);
      sync.setAttribute('aria-pressed', String(settings.sync));
    }
    if (input) {
      input.disabled = settings.sync;
      input.value = String(milliseconds);
      const progress = rangeInputProgress(input, milliseconds);
      input.closest<HTMLElement>('.module-effect-knob')
        ?.style.setProperty('--knob-angle', `${-135 + progress * 270}deg`);
      input.closest<HTMLElement>('.module-effect-knob')
        ?.style.setProperty('--knob-progress', String(progress));
      const output = input.closest<HTMLElement>('.module-effect-knob')
        ?.querySelector<HTMLOutputElement>('[data-module-effect-output="milliseconds"]');
      if (output) output.value = settings.sync ? `${Math.round(bpm)} BPM` : `${Math.round(milliseconds)} ms`;
    }
    if (display) {
      display.value = settings.sync
        ? `${Math.round(bpm)} BPM`
        : `${Math.round(milliseconds)} ms`;
    }
  }

  private tapModuleDelay(modal: HTMLElement, moduleNumber: number, timestamp: number): void {
    const previousTap = this.lastDelayTapAt;
    this.lastDelayTapAt = timestamp;
    const button = modal.querySelector<HTMLButtonElement>('[data-module-delay-tap]');
    if (button?.disabled) return;
    button?.classList.add('is-tapped');
    window.setTimeout(() => button?.classList.remove('is-tapped'), 110);
    if (previousTap === null) return;
    const interval = Math.round(timestamp - previousTap);
    if (interval < 120 || interval > 2_000) return;
    const input = modal.querySelector<HTMLInputElement>('[data-module-effect-control="milliseconds"]');
    if (!input) return;
    input.value = String(interval);
    this.updateModuleEffectControl(modal, input, moduleNumber);
  }

  private applySelectedMidiInputs(): void {
    this.syncKeyboardExpressionInput();
    this.midiInput.setSelectedInputIds(this.selectedMidiInputIds);
    this.syncBlockedNotes();
  }

  private scheduleAudioDeviceMonitor(): void {
    if (this.audioDeviceMonitorTimer !== null) window.clearTimeout(this.audioDeviceMonitorTimer);
    this.audioDeviceMonitorTimer = window.setTimeout(() => {
      this.audioDeviceMonitorTimer = null;
      void this.monitorSelectedAudioDevice()
        .catch(() => this.setStatus('A saída padrão será restaurada assim que estiver disponível.'))
        .finally(() => {
          if (this.mounted) this.scheduleAudioDeviceMonitor();
        });
    }, 500);
  }

  private async monitorSelectedAudioDevice(): Promise<void> {
    await this.nativeBootPromise.catch(() => undefined);
    if (!this.mounted) return;
    const selectedId = this.selectedAudioDeviceId;
    if (!hookKeysNative.isAvailable()) return;
    if (await hookKeysNative.audioOutputFailed()) {
      this.selectedAudioDeviceMissCount += 1;
      if (this.iosRuntime) {
        // Uma troca física de rota costuma se resolver sozinha. Duas leituras
        // falhando confirmam o caso permanente causado pela mídia da WebView;
        // reabre apenas o stream e preserva SF2, vozes e o pad contínuo ativo.
        if (this.selectedAudioDeviceMissCount < 2) return;
        this.selectedAudioDeviceMissCount = 0;
        await this.recoverPreservedNativeAudioIfNeeded(true);
        return;
      }
      if (this.selectedAudioDeviceMissCount < 3) return;
      this.selectedAudioDeviceMissCount = 0;
      await this.fallbackToDefaultAudioOutput(true);
      return;
    }
    try {
      const devices = await this.audioOutput.listDevices();
      if (!this.mounted || selectedId !== this.selectedAudioDeviceId) return;
      const deviceListChanged = JSON.stringify(this.audioDevices) !== JSON.stringify(devices);
      this.audioDevices = devices;
      if (deviceListChanged && this.currentModalKind === 'app-settings-audio' && this.modal) {
        this.renderAudioDeviceOptions(this.modal);
      }
      if (this.currentModalKind === 'app-settings-audio' && this.modal) void this.refreshAudioInputOptions(this.modal);
      if (!selectedId || devices.some(({ id }) => id === selectedId)) {
        this.selectedAudioDeviceMissCount = 0;
        return;
      }
      // No iOS quem escolhe a saída é o sistema: uma interface USB some da
      // rota por alguns instantes ao renegociar canais/taxa. Voltar para
      // "Padrão" aqui reiniciava a sessão, derrubava a interface de novo e
      // apagava a escolha. Mantém a seleção ("reconectando") até ela voltar.
      if (this.iosRuntime) return;
      // O Windows pode entregar uma enumeração incompleta durante o hot-plug.
      // Só tratamos como queda depois de três leituras consecutivas.
      this.selectedAudioDeviceMissCount += 1;
      if (this.selectedAudioDeviceMissCount < 3) return;
      this.selectedAudioDeviceMissCount = 0;
      await this.fallbackToDefaultAudioOutput();
    } catch {
      // Uma falha transitória na enumeração não significa que o dispositivo
      // saiu. Só fazemos o fallback quando uma lista válida confirma a queda.
    }
  }

  private async fallbackToDefaultAudioOutput(forceRestart = false): Promise<void> {
    if (!this.selectedAudioDeviceId && !forceRestart) return;
    this.selectedAudioDeviceId = '';
    this.normalizeAudioRoutes();
    this.nativeLoadedTimbres.fill(null);
    this.nativeBankSignature = '';
    this.markPlayerStateChanged();
    if (forceRestart) {
      this.soundfontSelectionRevision += 1;
      await this.nativeSoundfontSyncQueue.catch(() => undefined);
      const restarted = await hookKeysNative.recoverDefaultAudioOutput(this.bufferSize, this.sampleRate);
      if (restarted) {
        this.nativeEngineReady = false;
        this.applySelectedMidiInputs();
        await this.syncNativeEngine();
        if (this.liveMidiEnabled) await hookKeysNative.setMidiInputEnabled(true);
      }
    } else {
      await this.applyNativeAudioOutput();
    }
    if (this.currentModalKind === 'app-settings-audio' && this.modal) {
      await this.refreshAudioDeviceOptions(this.modal);
    }
    this.setStatus('A saída de áudio foi desconectada. Usando o dispositivo padrão.');
  }

  private async recoverPreservedNativeAudioIfNeeded(knownFailed = false): Promise<void> {
    if (!this.mounted || !hookKeysNative.isAvailable()) return;
    if (this.nativeRecoveryPromise) return this.nativeRecoveryPromise;
    this.nativeRecoveryPromise = (async () => {
      if (!knownFailed && (await hookKeysNative.audioOutputStatus()).ready) return;
      this.nativeEngineReady = false;
      const device = this.audioDevices.find(({ id }) => id === this.selectedAudioDeviceId);
      const recovered = await hookKeysNative.recoverAudioOutput(
        device?.id ?? '',
        device?.channels ?? 2,
        this.bufferSize,
        this.sampleRate,
      );
      if (!recovered || !this.mounted) return;
      for (let attempt = 0; attempt < 12; attempt += 1) {
        if ((await hookKeysNative.audioOutputStatus()).ready) {
          this.nativeEngineReady = true;
          this.selectedAudioDeviceMissCount = 0;
          this.applySelectedMidiInputs();
          if (this.liveMidiEnabled) await hookKeysNative.setMidiInputEnabled(true);
          return;
        }
        await new Promise(resolve => window.setTimeout(resolve, 25));
      }
    })().finally(() => { this.nativeRecoveryPromise = null; });
    return this.nativeRecoveryPromise;
  }

  private applyNativeAudioOutputWithFeedback(preserveEngine: boolean): Promise<void> {
    const shownAt = performance.now();
    this.showAudioRestartFeedback();
    return this.applyNativeAudioOutput(preserveEngine).finally(async () => {
      const remaining = Math.max(0, 260 - (performance.now() - shownAt));
      if (remaining > 0) await new Promise(resolve => window.setTimeout(resolve, remaining));
      this.hideAudioRestartFeedback();
    });
  }

  private showAudioRestartFeedback(): void {
    this.audioRestartFeedbackDepth += 1;
    if (this.audioRestartOverlay?.isConnected) return;
    const overlay = document.createElement('section');
    overlay.className = 'player-audio-restart';
    overlay.dataset.audioRestart = '';
    overlay.setAttribute('role', 'status');
    overlay.setAttribute('aria-live', 'assertive');
    overlay.innerHTML = `
      <span class="loading-orbit" aria-hidden="true"></span>
      <strong>Aguarde</strong>
      <small>Reiniciando o áudio…</small>
    `;
    this.audioRestartOverlay = overlay;
    this.root.setAttribute('aria-busy', 'true');
    this.root.append(overlay);
  }

  private hideAudioRestartFeedback(): void {
    this.audioRestartFeedbackDepth = Math.max(0, this.audioRestartFeedbackDepth - 1);
    if (this.audioRestartFeedbackDepth > 0) return;
    this.audioRestartOverlay?.remove();
    this.audioRestartOverlay = null;
    this.root.removeAttribute('aria-busy');
  }

  private applyNativeAudioOutput(preserveEngine = false): Promise<void> {
    if (!hookKeysNative.isAvailable()) return Promise.resolve();
    this.nativeAudioOutputSync = this.nativeAudioOutputSync.catch(() => undefined).then(async () => {
      if (this.selectedAudioDeviceId && this.audioDevices.length === 0) {
        this.audioDevices = await this.audioOutput.listDevices();
      }
      const device = this.audioDevices.find(({ id }) => id === this.selectedAudioDeviceId);
      if (this.selectedAudioDeviceId && !device && !this.iosRuntime) this.selectedAudioDeviceId = '';
      // Nenhuma configuração pode atravessar a troca do stream: aguarde o
      // lote anterior e só então crie o runtime seguinte.
      await this.nativeEngineSyncQueue.catch(() => undefined);
      this.soundfontSelectionRevision += 1;
      await this.nativeSoundfontSyncQueue.catch(() => undefined);
      this.nativeEngineReady = false;
      await hookKeysNative.setMidiInputEnabled(false);
      if (!preserveEngine) this.nativeLoadedTimbres.fill(null);
    this.nativeBankSignature = '';
      const openingId = device?.id ?? '';
      const restarted = await hookKeysNative.setAudioOutputDevice(
        openingId,
        device?.channels ?? 2,
        this.bufferSize,
        this.sampleRate,
        preserveEngine,
      );
      if (!this.mounted) return;
      this.applySelectedMidiInputs();
      if (restarted && !preserveEngine) await this.syncNativeEngine();
      // Só anuncie o runtime como pronto depois de o stream novo realmente
      // entregar callback. Isso evita notas irem para uma troca de buffer que
      // ainda não chegou à placa de áudio.
      let lastStatus = await hookKeysNative.audioOutputStatus();
      for (let attempt = 0; attempt < 20; attempt += 1) {
        if (lastStatus.ready) {
          if (lastStatus.outputChannels && this.selectedAudioDeviceId === openingId) {
            this.openedAudioDevice = { id: openingId, channels: lastStatus.outputChannels };
            this.refreshAudioRoutingSelects(this.modal);
          }
          if (preserveEngine || !restarted) this.nativeEngineReady = true;
          if (this.liveMidiEnabled) await hookKeysNative.setMidiInputEnabled(true);
          return;
        }
        await new Promise(resolve => window.setTimeout(resolve, 25));
        lastStatus = await hookKeysNative.audioOutputStatus();
      }
      throw new Error(lastStatus.error ?? 'audio_callback_not_ready_after_restart');
    }).catch((error) => {
      this.nativeEngineReady = false;
      this.nativeEngineSyncError = error;
      this.nativeLoadedTimbres.fill(null);
    this.nativeBankSignature = '';
      this.setStatus('Não foi possível aplicar a saída de áudio selecionada.');
    });
    return this.nativeAudioOutputSync;
  }

  private activeAudioChannelCount(): number {
    if (this.openedAudioDevice?.id === this.selectedAudioDeviceId) return this.openedAudioDevice.channels;
    return this.audioDevices.find(({ id }) => id === this.selectedAudioDeviceId)?.channels ?? 2;
  }

  private enhanceAppSelects(modal: HTMLElement): void {
    for (const select of modal.querySelectorAll<HTMLSelectElement>(APP_SELECT_QUERY)) {
      if (select.dataset.appSelectEnhanced === 'true') continue;
      select.dataset.appSelectEnhanced = 'true';
      select.classList.add('app-select__native');
      select.tabIndex = -1;
      // Um <select> dentro de <label> pode ser ativado pelo gesto no botão
      // customizado antes mesmo do click/preventDefault (especialmente no
      // WKWebView). Trocar somente o contêiner por <div> remove de vez essa
      // ação nativa, sem mudar classes, layout ou o select usado pelo estado.
      const label = select.closest<HTMLLabelElement>('label');
      if (label) {
        const container = document.createElement('div');
        for (const attribute of Array.from(label.attributes)) {
          if (attribute.name !== 'for') container.setAttribute(attribute.name, attribute.value);
        }
        while (label.firstChild) container.append(label.firstChild);
        label.replaceWith(container);
      }
      const custom = document.createElement('div');
      custom.className = 'app-select';
      custom.innerHTML = `
        <button class="app-select__toggle" type="button" data-app-select-toggle aria-haspopup="listbox" aria-expanded="false">
          <span></span><i aria-hidden="true"></i>
        </button>
        <div class="app-select__menu" role="listbox" hidden></div>
      `;
      select.insertAdjacentElement('afterend', custom);
      this.syncAppSelect(select);
    }
  }

  private syncAppSelect(select: HTMLSelectElement): void {
    const custom = select.parentElement?.querySelector<HTMLElement>('.app-select');
    const label = custom?.querySelector<HTMLElement>('.app-select__toggle span');
    const menu = custom?.querySelector<HTMLElement>('.app-select__menu');
    if (!custom || !label || !menu) return;
    label.textContent = select.selectedOptions[0]?.textContent?.trim() || 'Selecionar';
    custom.querySelector<HTMLButtonElement>('[data-app-select-toggle]')!.disabled = select.disabled;
    menu.replaceChildren(...Array.from(select.options, (option) => {
      const button = document.createElement('button');
      button.type = 'button';
      button.dataset.appSelectValue = option.value;
      button.textContent = option.textContent?.trim() || option.value;
      button.disabled = option.disabled;
      button.classList.toggle('is-selected', option.value === select.value);
      button.setAttribute('role', 'option');
      button.setAttribute('aria-selected', String(option.value === select.value));
      return button;
    }));
  }

  private closeAppSelectMenus(modal: HTMLElement): void {
    for (const menu of modal.querySelectorAll<HTMLElement>('.app-select__menu')) menu.hidden = true;
    for (const toggle of modal.querySelectorAll<HTMLButtonElement>('[data-app-select-toggle]')) {
      toggle.setAttribute('aria-expanded', 'false');
    }
  }

  private normalizeAudioRoutes(): void {
    // Interface do iOS reconectando: sem a contagem real de canais, não
    // reduza as saídas escolhidas para 1+2.
    if (this.iosRuntime && this.selectedAudioDeviceId
      && !this.audioDevices.some(({ id }) => id === this.selectedAudioDeviceId)) return;
    const channels = this.activeAudioChannelCount();
    for (const bus of AUDIO_ROUTING_BUSES) {
      if (!isAudioBusRoute(this.audioRouting[bus], channels)) this.audioRouting[bus] = channels === 1 ? 'mono:0' : 'stereo:0';
    }
  }

  private applyMetronomeOutput(): Promise<void> {
    const route = parseAudioBusRoute(this.audioRouting.metronome);
    return hookKeysNative.setMetronomeOutput(route.start, route.count).catch(() => undefined);
  }

  private async refreshAudioDeviceOptions(modal: HTMLElement): Promise<void> {
    try {
      this.audioDevices = await this.audioOutput.listDevices();
      if (!modal.isConnected) return;
      this.normalizeAudioRoutes();
      this.renderAudioDeviceOptions(modal);
      this.refreshAudioRoutingSelects(modal);
    } catch {
      // Mantém a saída padrão se o ambiente não permitir enumerar dispositivos.
    }
  }

  private applyAudioInputChoice(): void {
    try {
      window.localStorage.setItem(VOICE_INPUT_DEVICE_KEY, this.selectedAudioInputId);
      window.localStorage.setItem(VOICE_INPUT_CHANNEL_KEY, String(this.selectedAudioInputChannel));
    } catch { /* sem storage */ }
    void this.updateVoiceInput();
  }

  private async refreshAudioInputOptions(modal: HTMLElement): Promise<void> {
    const devices = await hookKeysNative.listAudioInputDevices().catch(() => null);
    if (!devices || !modal.isConnected) return;
    if (JSON.stringify(devices) === JSON.stringify(this.audioInputDevices)) return;
    this.audioInputDevices = devices;
    this.renderAudioInputOptions(modal);
  }

  private renderAudioInputOptions(modal: HTMLElement): void {
    const device = modal.querySelector<HTMLSelectElement>('[data-setting="audio-input"]');
    const channel = modal.querySelector<HTMLSelectElement>('[data-setting="audio-input-channel"]');
    if (!device || !channel) return;
    const input = { devices: this.audioInputDevices, deviceId: this.selectedAudioInputId, channel: this.selectedAudioInputChannel };
    device.innerHTML = createAudioInputOptions(input);
    channel.innerHTML = createAudioInputChannelOptions(input);
    this.syncAppSelect(device);
    this.syncAppSelect(channel);
  }

  private renderAudioDeviceOptions(modal: HTMLElement): void {
    if (!modal.isConnected) return;
    const select = modal.querySelector<HTMLSelectElement>('[data-setting="audio-device"]');
    if (!select) return;
    const selectedIsMissing = this.selectedAudioDeviceId
      && !this.audioDevices.some(({ id }) => id === this.selectedAudioDeviceId);
    select.innerHTML = `<option value="">Padrão</option>${this.audioDevices.map((device) => (
      `<option value="${escapeMarkup(device.id)}">${escapeMarkup(device.name)} · ${device.channels} canais</option>`
    )).join('')}${selectedIsMissing ? (
      `<option value="${escapeMarkup(this.selectedAudioDeviceId)}">Dispositivo reconectando…</option>`
    ) : ''}`;
    select.value = this.selectedAudioDeviceId;
    this.syncAppSelect(select);
  }

  private refreshAudioRoutingSelects(modal: HTMLElement | null): void {
    if (!modal) return;
    const channels = this.activeAudioChannelCount();
    for (const select of modal.querySelectorAll<HTMLSelectElement>('[data-setting="audio-route"]')) {
      const bus = select.dataset.audioBus;
      if (!isAudioRoutingBus(bus)) continue;
      select.innerHTML = createAudioRouteOptions(channels, this.audioRouting[bus]);
      this.syncAppSelect(select);
    }
  }

  private refreshMidiDeviceOptions(modal: HTMLElement): void {
    if (!modal.isConnected) return;
    const devices = this.midiInput.getInputDevices();
    for (const select of modal.querySelectorAll<HTMLSelectElement>('[data-setting="midi-device"]')) {
      const slot = Number.parseInt(select.dataset.midiSlot ?? '', 10);
      if (!Number.isInteger(slot) || slot < 0 || slot > 2) continue;
      const selectedId = this.selectedMidiInputIds[slot] ?? null;
      select.replaceChildren(new Option('Nenhum', ''));
      for (const device of devices) {
        const option = new Option(device.name, device.id);
        option.disabled = this.selectedMidiInputIds.some((id, index) => index !== slot && id === device.id);
        select.append(option);
      }
      if (selectedId && !devices.some(({ id }) => id === selectedId)) {
        select.append(new Option('Dispositivo indisponível', selectedId));
      }
      select.value = selectedId ?? '';
      this.syncAppSelect(select);
    }
  }

  private refreshModuleMidiOptions(modal: HTMLElement, moduleNumber: number | null): void {
    if (!modal.isConnected || moduleNumber === null) return;
    const select = modal.querySelector<HTMLSelectElement>('[data-module-setting="midi-device"]');
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!select || !moduleState) return;
    const devices = new Map(this.midiInput.getInputDevices().map((device) => [device.id, device.name]));
    select.replaceChildren(new Option('Todos os dispositivos ativos', ''));
    this.selectedMidiInputIds.forEach((deviceId, index) => {
      if (!deviceId) return;
      select.append(new Option(`MIDI ${index + 1} · ${devices.get(deviceId) ?? 'Dispositivo indisponível'}`, deviceId));
    });
    select.value = moduleState.midiInputId ?? '';
    this.syncAppSelect(select);
  }

  private commitPresetName(modal: HTMLElement, presetNumber: number): void {
    const input = modal.querySelector<HTMLInputElement>('[data-preset-name-input]');
    const preset = this.bankStates.get(this.activeBank)?.presets[presetNumber - 1];
    if (!input || !preset) return;
    preset.name = input.value.trim().slice(0, 20) || 'Preset';
    const colorButton = modal.querySelector<HTMLButtonElement>('[data-preset-color-index].is-selected');
    preset.colorIndex = presetColorIndex(colorButton?.dataset.presetColorIndex, presetNumber);
    this.restoreActivePresetState();
    this.markPlayerStateChanged();
  }

  private selectPresetColor(modal: HTMLElement, button: HTMLButtonElement): void {
    const colorIndex = Number.parseInt(button.dataset.presetColorIndex ?? '', 10);
    const colors = PRESET_COLORS[colorIndex];
    const preview = modal.querySelector<HTMLElement>('.preset-name-editor__preview-button');
    if (!preview || !colors) return;
    preview.style.setProperty('--preset-accent', colors[0]);
    preview.style.setProperty('--preset-dark', colors[1]);
    for (const option of modal.querySelectorAll<HTMLButtonElement>('[data-preset-color-index]')) {
      const selected = option === button;
      option.classList.toggle('is-selected', selected);
      option.setAttribute('aria-checked', String(selected));
    }
  }

  private commitSynthPresetName(modal: HTMLElement, presetNumber: number): void {
    const input = modal.querySelector<HTMLInputElement>('[data-synth-preset-name-input]');
    const moduleState = this.getActivePresetState()?.modules[7];
    if (!input || !moduleState || presetNumber < 1 || presetNumber > SYNTH_PRESET_COUNT) return;
    const names = this.synthPresetNames(moduleState);
    names[presetNumber - 1] = input.value.trim().slice(0, 20) || names[presetNumber - 1]!;
    moduleState.settings.synthPresetNames = names;
    const choice = modal.querySelector<HTMLInputElement>('input[name="synth-preset-color"]:checked');
    if (choice) {
      const colors = readSynthPresetColors(moduleState.settings.synthPresetColors);
      colors[presetNumber - 1] = Number(choice.value);
      moduleState.settings.synthPresetColors = readSynthPresetColors(colors);
    }
    if (presetNumber === (moduleState.settings.synthActivePreset ?? 1)) this.persistActiveSynthPreset();
    this.schedulePlayerStateSave();
  }

  private commitBankName(modal: HTMLElement): void {
    if (!this.pendingBankEdit) return;
    const input = modal.querySelector<HTMLInputElement>('[data-bank-name-input]');
    const bank = this.bankStates.get(this.pendingBankEdit);
    if (!input || !bank) return;
    bank.name = input.value.trim().slice(0, 12) || this.pendingBankEdit;
    this.updateVisibleView();
    this.markPlayerStateChanged(false);
  }

  private commitEffectBankName(modal: HTMLElement): void {
    if (!this.pendingEffectBankEdit) return;
    if (this.pendingEffectBankEdit === '1') return;
    const input = modal.querySelector<HTMLInputElement>('[data-effect-bank-name-input]');
    if (!input) return;
    const bank = this.pendingEffectBankEdit;
    this.effectBankNames.set(bank, input.value.trim().slice(0, 12) || `FX ${bank}`);
    this.renderActiveEffectBank();
    this.markPlayerStateChanged();
  }

  private setBankFaderMode(bankId: BankId, mode: FaderBehaviorMode, modal: HTMLElement): void {
    const bank = this.bankStates.get(bankId);
    if (!bank || bank.faderMode === mode) return;
    this.saveActivePresetState();
    const wasShared = faderModeUsesPersistentVolumes(bank.faderMode);
    const shared = faderModeUsesPersistentVolumes(mode);
    if (shared && !wasShared && bankId === this.activeBank) {
      bank.masterVolumes = Array.from({ length: MODULE_COUNT }, (_, index) =>
        this.faders.get(index + 1)?.getValueDb() ?? 0);
    }
    bank.faderMode = mode;
    const bankButton = this.root.querySelector<HTMLButtonElement>(`[data-action="show-bank"][data-bank="${bankId}"]`);
    if (bankButton) bankButton.dataset.bankModeLabel = faderModeLabel(mode);
    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-bank-fader-mode]')) {
      const selected = button.dataset.bankFaderMode === mode;
      button.classList.toggle('is-selected', selected);
      button.setAttribute('aria-checked', String(selected));
    }
    if (bankId === this.activeBank && wasShared && !shared) {
      const preset = this.getActivePresetState();
      if (preset) {
        // Each notified change snapshots all faders. Read the full preset before the first one.
        const volumes = preset.modules.map(module => module.volumeDb);
        for (const [moduleNumber, fader] of this.faders) {
          fader.setValueDb(volumes[moduleNumber - 1] ?? 0, true);
        }
      }
    }
    this.markPlayerStateChanged();
  }

  private selectEffectPadColor(modal: HTMLElement, button: HTMLButtonElement): void {
    const colorIndex = Number.parseInt(button.dataset.effectColorIndex ?? '', 10);
    const colors = EFFECT_PAD_COLORS[colorIndex];
    const editor = modal.querySelector<HTMLElement>('.effect-pad-editor');
    const preview = modal.querySelector<HTMLElement>('.effect-pad-editor__preview-button');
    if (!editor || !preview || !colors) return;
    editor.dataset.effectColorIndex = String(colorIndex);
    preview.style.setProperty('--effect-accent', colors[0]);
    preview.style.setProperty('--effect-dark', colors[1]);
    for (const option of modal.querySelectorAll<HTMLButtonElement>('[data-effect-color-index]')) {
      const selected = option === button;
      option.classList.toggle('is-selected', selected);
      option.setAttribute('aria-checked', String(selected));
    }
  }

  private updateEffectPadVolumeControl(modal: HTMLElement, input: HTMLInputElement): void {
    const value = boundedNumber(input.value, EFFECT_PAD_MIN_DB, EFFECT_PAD_MAX_DB, EFFECT_PAD_MAX_DB);
    const position = ((value - EFFECT_PAD_MIN_DB) / (EFFECT_PAD_MAX_DB - EFFECT_PAD_MIN_DB)) * 100;
    input.value = String(value);
    input.setAttribute('aria-valuetext', formatOutputDb(value));
    input.closest<HTMLElement>('.effect-pad-volume__control')?.style.setProperty(
      '--effect-pad-volume-position',
      `${position}%`,
    );
    const output = modal.querySelector<HTMLOutputElement>('[data-effect-pad-volume-value]');
    if (output) output.value = formatOutputDb(value);
  }

  private selectEffectMode(modal: HTMLElement, button: HTMLButtonElement): void {
    const mode = button.dataset.effectMode;
    const editor = modal.querySelector<HTMLElement>('.effect-pad-editor');
    if (!editor || (mode !== 'toggle' && mode !== 'gate')) return;
    editor.dataset.effectMode = mode;
    const label = modal.querySelector<HTMLElement>('[data-effect-mode-label]');
    if (label) label.textContent = mode === 'gate' ? 'Gate' : 'Toggle';
    for (const option of modal.querySelectorAll<HTMLButtonElement>('button[data-effect-mode]')) {
      option.classList.toggle('is-selected', option === button);
    }
    const gateOptions = modal.querySelector<HTMLElement>('[data-effect-gate-options]');
    if (gateOptions) gateOptions.hidden = mode !== 'gate';
  }

  private selectEffectGateRelease(modal: HTMLElement, button: HTMLButtonElement): void {
    const release = button.dataset.effectGateRelease;
    const editor = modal.querySelector<HTMLElement>('.effect-pad-editor');
    if (!editor || (release !== 'infinite' && release !== 'continue-press')) return;
    editor.dataset.effectGateRelease = release;
    for (const option of modal.querySelectorAll<HTMLButtonElement>('button[data-effect-gate-release]')) {
      option.classList.toggle('is-selected', option === button);
    }
  }

  private async importEffectAudio(
    modal: HTMLElement,
    effectNumber: number,
    input: HTMLInputElement,
  ): Promise<void> {
    const file = input.files?.[0];
    if (!file) return;
    const label = modal.querySelector<HTMLElement>('[data-effect-audio-label]');
    if (!isSupportedEffectFile(file)) {
      if (label) label.textContent = 'Use WAV, AIFF ou MP3';
      input.value = '';
      return;
    }
    if (label) label.textContent = 'Salvando...';
    try {
      await this.effectAudioLibrary.save(this.activeEffectBank, effectNumber, file);
      this.disposeEffectPadAudio(`${this.activeEffectBank}:${effectNumber}`);
      const effect = this.effectPadStates.get(this.activeEffectBank)?.[effectNumber - 1];
      if (effect) effect.audioFileName = file.name.slice(0, 180);
      if (modal.isConnected && label) label.textContent = 'Arquivo importado';
      // Como no Mac: o arquivo importado dá o nome ao efeito (sem a extensão).
      const baseName = file.name.replace(/\.[^.]+$/, '').trim() || `FX ${effectNumber}`;
      if (effect) effect.name = baseName.slice(0, 120);
      const nameInput = modal.isConnected ? modal.querySelector<HTMLInputElement>('[data-effect-name-input]') : null;
      if (nameInput) {
        nameInput.value = baseName.slice(0, 12);
        const previewName = modal.querySelector<HTMLElement>('.effect-pad-editor__preview-button span');
        if (previewName) previewName.textContent = nameInput.value;
      }
      this.markPlayerStateChanged();
    } catch {
      if (modal.isConnected && label) label.textContent = 'Não foi possível adicionar';
    } finally {
      input.value = '';
    }
  }

  private commitEffectPad(modal: HTMLElement, effectNumber: number): void {
    const input = modal.querySelector<HTMLInputElement>('[data-effect-name-input]');
    const editor = modal.querySelector<HTMLElement>('.effect-pad-editor');
    const effect = this.effectPadStates.get(this.activeEffectBank)?.[effectNumber - 1];
    if (!editor || !effect) return;
    const requestedColorIndex = Number.parseInt(editor.dataset.effectColorIndex ?? '', 10);
    if (this.activeEffectBank !== '1' && input) {
      effect.name = input.value.trim().slice(0, 12) || `FX ${effectNumber}`;
    }
    effect.colorIndex = EFFECT_PAD_COLORS[requestedColorIndex]
      ? requestedColorIndex
      : effect.colorIndex;
    const triggerMode = editor.dataset.effectMode;
    const gateRelease = editor.dataset.effectGateRelease;
    if (this.activeEffectBank === '1') {
      effect.triggerMode = 'gate';
      effect.gateRelease = 'infinite';
    } else {
      if (triggerMode === 'toggle' || triggerMode === 'gate') {
        if (effect.triggerMode !== triggerMode) effect.active = false;
        effect.triggerMode = triggerMode;
      }
      if (gateRelease === 'infinite' || gateRelease === 'continue-press') effect.gateRelease = gateRelease;
    }
    const volumeInput = modal.querySelector<HTMLInputElement>('[data-effect-pad-volume]');
    effect.volumeDb = boundedNumber(
      volumeInput?.value,
      EFFECT_PAD_MIN_DB,
      EFFECT_PAD_MAX_DB,
      effect.volumeDb,
    );
    this.renderActiveEffectBank();
    this.markPlayerStateChanged();
  }

  private selectSoundCategory(
    modal: HTMLElement,
    moduleNumber: number,
    category: SoundCategoryId,
  ): void {
    const categories = this.soundCatalog.categoriesForModule(moduleNumber);
    const folder = category === 'user' || category === FAVORITES_CATEGORY
      ? undefined
      : findSoundLibraryFolder(soundLibraryFolders(categories), category);
    if (category !== 'user' && category !== FAVORITES_CATEGORY && !folder) return;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    // Favorites is a shortcut, not where the module's timbre lives.
    if (moduleState && category !== FAVORITES_CATEGORY) {
      // A folder such as Pro is not a catalog category: the module keeps a real one.
      if (!folder) moduleState.category = category;
      else if (!folder.categoryIds.includes(moduleState.category)) moduleState.category = folder.categoryIds[0] ?? category;
      this.markPlayerStateChanged();
    }

    for (const button of modal.querySelectorAll<HTMLButtonElement>('[data-sound-category]')) {
      const isSelected = button.dataset.soundCategory === (folder?.id ?? category);
      button.classList.toggle('is-selected', isSelected);
      button.setAttribute('aria-pressed', String(isSelected));
    }

    const content = modal.querySelector<HTMLElement>('.sound-browser__content');
    if (content) {
      content.innerHTML = createSoundCategoryContentMarkup(
        category,
        categories,
        !this.desktopRuntime,
        this.installedFixedSoundIds,
        moduleState?.timbreId ?? null,
        this.seenSoundIds,
        this.favoriteSummaries(),
        this.lockedLibrarySoundIds(moduleNumber),
        this.soundLibraryView(),
      );
      if (category === 'user') void this.renderUserSoundfonts(modal);
      else this.syncSoundDownloadButtons(content);
      content.scrollTop = 0;
      if (folder) this.showCurrentLibrarySound(content);
    }
  }

  // Com várias faixas, a pasta abre já no timbre que está no módulo.
  private showCurrentLibrarySound(container: HTMLElement): void {
    container.querySelector('.is-current-timbre')?.scrollIntoView?.({ block: 'center' });
  }

  /** Backup: o estado do app mais os kits e presets do Bronze Drummer (mesma chave do Mac). */
  private createBackupState(): object {
    const state = this.createSavedPlayerState() as Record<string, unknown>;
    const drummer = this.drummer?.backupPayload();
    if (drummer) state.appleDrummer = drummer;
    // View do Config (botões que aparecem nos módulos) também vai no backup.
    state.moduleView = moduleView();
    return state;
  }

  /** Módulo ligado (ou em Solo): só então o MIDI toca o kit dele. */
  private drummerModuleReceives(index: number): boolean {
    const moduleNumber = index + 1;
    if (this.soloedModuleNumber !== null) return this.soloedModuleNumber === moduleNumber;
    return this.getActivePresetState()?.modules[index]?.enabled === true;
  }

  /** Um SF2 no módulo tira o Bronze Drummer dele (igual ao Mac). */
  private drummerOnModule(moduleNumber: number, timbreId: string | null): boolean {
    if (!this.drummer || !isTimbreModuleNumber(moduleNumber)) return false;
    if (timbreId && this.drummerStateReady && this.drummer.kits.has(moduleNumber - 1)) this.drummer.remove(moduleNumber - 1);
    if (timbreId) return false;
    return this.drummer.isDrummer(moduleNumber - 1);
  }

  // ---- Vocoder -----------------------------------------------------------------

  /** O Vocoder no módulo tira o Bronze Drummer dele (igual ao Mac). */
  private vocoderOnModule(moduleNumber: number, moduleState: ModulePresetState): boolean {
    if (!isTimbreModuleNumber(moduleNumber) || !hasVocoder(moduleState.settings)) return false;
    if (this.drummer && this.drummerStateReady && this.drummer.kits.has(moduleNumber - 1)) this.drummer.remove(moduleNumber - 1);
    return true;
  }

  /** Põe o Vocoder no módulo, no lugar do timbre ou do Drummer. */
  private selectVocoder(moduleNumber: number): void {
    const moduleState = this.ensureActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !isTimbreModuleNumber(moduleNumber)) return;
    if (!hasVocoder(moduleState.settings)) {
      const vocoder = readModuleVocoderSettings({});
      const sound = savedCatalogSound(this.soundCatalog, moduleState.timbreId);
      // Timbre de Synth, Synth Pad ou Lead continua no módulo e vira o som do Vocoder.
      if (vocoderAcceptsSound(this.soundCatalog.categories, sound?.id)) {
        vocoder.carrier = VOCODER_LIBRARY_CARRIER;
      } else {
        moduleState.settings = settingsForSoundSelection(moduleState.settings, false);
        moduleState.category = '' as SoundCategoryId;
        moduleState.timbreId = null;
        moduleState.timbreName = moduleEmptySoundName(moduleNumber);
        moduleState.timbreColor = null;
      }
      this.soundfontSelectionRevision += 1;
      this.drummer?.remove(moduleNumber - 1);
      moduleState.settings = { ...moduleState.settings, vocoder };
      moduleState.enabled = true;
      this.moduleConfigPages.set(moduleNumber, 'vocoder');
    }
    this.closeModal();
    this.restoreActivePresetState();
    this.patternPlayback.settingsChanged();
    this.markPlayerStateChanged();
    this.setStatus(`Vocoder no módulo ${moduleDisplayName(moduleNumber)}.`);
    if (hookKeysNative.isAvailable()) void this.syncNativeEngine();
  }

  /** Preenche a página Vocoder ou a Biblioteca dele no Settings do módulo. */
  private renderVocoderPage(modal: HTMLElement, moduleNumber: number): void {
    const page = this.moduleConfigPage;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    const workspace = modal.querySelector<HTMLElement>('[data-module-settings-workspace]');
    if (!workspace || !moduleState || this.modulePerformanceSection || !hasVocoder(moduleState.settings)) return;
    if (page === 'vocoder') {
      workspace.innerHTML = createVocoderPageMarkup(readModuleVocoderSettings(moduleState.settings.vocoder), {
        soundName: moduleState.timbreId ? moduleState.timbreName : null,
        synthNames: this.vocoderSynthNames(),
        denied: this.voiceInputDenied,
      });
      this.startVocoderLevels(modal, moduleNumber);
      void this.updateVoiceInput();
    } else if (page === 'vocoder-library') {
      const scroll = workspace.querySelector<HTMLElement>('.fixed-sound-sections')?.scrollTop ?? 0;
      workspace.innerHTML = createVocoderLibraryMarkup(
        this.soundCatalog.categories, this.vocoderLibrarySection, moduleState.timbreId,
        this.installedFixedSoundIds, this.seenSoundIds, this.lockedLibrarySoundIds(moduleNumber),
      );
      this.syncSoundDownloadButtons(workspace);
      const list = workspace.querySelector<HTMLElement>('.fixed-sound-sections');
      if (list) list.scrollTop = scroll;
    }
  }

  private vocoderSynthNames(): string[] {
    const synth = this.getActivePresetState()?.modules[7];
    return synth ? this.synthPresetNames(synth) : [];
  }

  private editVocoder(modal: HTMLElement, moduleNumber: number, change: (vocoder: ModuleVocoderSettings) => void): void {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !hasVocoder(moduleState.settings)) return;
    const vocoder = readModuleVocoderSettings(moduleState.settings.vocoder);
    change(vocoder);
    moduleState.settings.vocoder = vocoder;
    this.markPlayerStateChanged();
    this.renderVocoderPage(modal, moduleNumber);
  }

  /** Toques nas páginas do Vocoder. Devolve false quando o toque não é delas. */
  private handleVocoderClick(modal: HTMLElement, moduleNumber: number, target: Element): boolean {
    const page = target.closest<HTMLElement>('[data-module-effect-editor="vocoder"]');
    if (!page) return false;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState || !hasVocoder(moduleState.settings)) return false;

    const sectionButton = target.closest<HTMLElement>('[data-vocoder-section]');
    if (sectionButton) {
      this.vocoderLibrarySection = sectionButton.dataset.vocoderSection ?? null;
      page.querySelector('.fixed-sound-sections')?.scrollTo({ top: 0 });
      this.renderVocoderPage(modal, moduleNumber);
      return true;
    }
    const soundButton = target.closest<HTMLButtonElement>('button[data-fixed-sound-id]');
    if (soundButton) {
      const soundId = soundButton.dataset.fixedSoundId;
      if (this.suppressNextFixedSoundClick) {
        this.suppressNextFixedSoundClick = false;
        return true;
      }
      if (!soundId || this.activeSoundDownloads.has(soundId)) return true;
      if (this.isLockedLibrarySound(soundId)) this.openChildModal('library-unlock', null, soundButton);
      else if (this.installedFixedSoundIds.has(soundId)) void this.selectFixedSound(moduleNumber, soundId, soundButton, true);
      else this.openLibrarySoundSheet(soundId);
      return true;
    }
    const timbre = VOCODER_TIMBRES[Number(target.closest<HTMLElement>('[data-vocoder-timbre]')?.dataset.vocoderTimbre ?? -1)];
    if (timbre) {
      this.editVocoder(modal, moduleNumber, (vocoder) => applyVocoderTimbre(vocoder, timbre));
      return true;
    }
    const synthButton = target.closest<HTMLElement>('[data-vocoder-synth]');
    if (synthButton) {
      const index = Number(synthButton.dataset.vocoderSynth);
      const synthModule = this.getActivePresetState()?.modules[7];
      const synth = synthModule ? this.synthPresetSlots(synthModule)[index] : null;
      if (synth) {
        this.editVocoder(modal, moduleNumber, (vocoder) => Object.assign(vocoder, {
          carrier: VOCODER_SYNTH_CARRIER, synthPreset: index, synth: cloneSettings(synth as unknown as Record<string, unknown>),
        }));
      }
      return true;
    }
    const action = target.closest<HTMLElement>('[data-vocoder-action]')?.dataset.vocoderAction;
    if (!action) return false;
    if (action === 'timbres' || action === 'synths') {
      page.querySelector('[data-vocoder-picker]')?.remove();
      page.insertAdjacentHTML('beforeend', createVocoderPickerMarkup(
        action, readModuleVocoderSettings(moduleState.settings.vocoder), this.vocoderSynthNames()));
      page.querySelector('[data-vocoder-picker] .is-selected')?.scrollIntoView({ block: 'center' });
    } else if (action === 'close-picker') {
      page.querySelector('[data-vocoder-picker]')?.remove();
    } else if (action === 'library') {
      const usesLibrary = readModuleVocoderSettings(moduleState.settings.vocoder).carrier === VOCODER_LIBRARY_CARRIER;
      if (moduleState.timbreId && !usesLibrary) {
        this.editVocoder(modal, moduleNumber, (vocoder) => { vocoder.carrier = VOCODER_LIBRARY_CARRIER; });
      } else {
        this.selectModuleSettingsPage(modal, moduleNumber, 'vocoder-library');
      }
    } else if (action === 'bands-16' || action === 'bands-32') {
      this.editVocoder(modal, moduleNumber, (vocoder) => { vocoder.bands = action === 'bands-16' ? 16 : 32; });
    } else if (action === 'isolate') {
      this.editVocoder(modal, moduleNumber, (vocoder) => { vocoder.isolate = !vocoder.isolate; });
    } else if (action === 'permission') {
      void hookKeysNative.openVoiceInputSettings().catch(() => undefined);
    }
    return true;
  }

  /** Barras e voz do Vocoder aberto, 30 vezes por segundo, só enquanto a página está na tela. */
  private startVocoderLevels(modal: HTMLElement, moduleNumber: number): void {
    const canvas = modal.querySelector<HTMLCanvasElement>('[data-vocoder-display]');
    if (!canvas) return;
    const levels: VocoderLevels = { voice: 0, open: false, bands: [] };
    const bands = (): number => readModuleVocoderSettings(this.getActivePresetState()?.modules[moduleNumber - 1]?.settings.vocoder).bands;
    let last = performance.now();
    let idle = false;
    let size = '';
    const poll = async (): Promise<void> => {
      if (this.modal !== modal || !canvas.isConnected) return;
      const start = performance.now();
      if (document.visibilityState !== 'hidden') {
        const values = await hookKeysNative.vocoderLevels(moduleNumber - 1).catch(() => [] as number[]);
        if (this.modal !== modal || !canvas.isConnected) return;
        const fall = 0.5 ** ((start - last) / 60);
        const smooth = (peak: number, previous: number): number => {
          const next = Math.max(peak, previous * fall);
          return next < 0.0005 ? 0 : next;
        };
        levels.voice = smooth(values[0] ?? 0, levels.voice);
        levels.open = (values[1] ?? 0) > 0;
        const count = bands();
        levels.bands = Array.from({ length: count }, (_, index) => smooth(values[index + 2] ?? 0, levels.bands[index] ?? 0));
        // Parado e do mesmo tamanho, não precisa redesenhar.
        const quiet = levels.voice === 0 && !levels.open && levels.bands.every((value) => value === 0);
        const currentSize = `${canvas.clientWidth}x${canvas.clientHeight}`;
        if (!quiet || !idle || size !== currentSize) drawVocoderDisplay(canvas, levels, count);
        idle = quiet;
        size = currentSize;
      }
      last = start;
      const interval = document.visibilityState === 'hidden' ? 250 : 1000 / 30;
      window.setTimeout(() => { void poll(); }, Math.max(0, interval - (performance.now() - start)));
    };
    void poll();
  }

  /** Manda ao motor só o que mudou em cada Vocoder e abre ou fecha a entrada de voz. */
  private async syncVocoders(): Promise<void> {
    const preset = this.getActivePresetState();
    for (const moduleIndex of moduleIndices) {
      if (!isTimbreModuleNumber(moduleIndex + 1)) continue;
      const moduleState = preset?.modules[moduleIndex];
      if (!moduleState || !hasVocoder(moduleState.settings)) {
        await hookKeysNative.setVocoder(moduleIndex, null);
        continue;
      }
      const vocoder = readModuleVocoderSettings(moduleState.settings.vocoder);
      // Sem timbre da biblioteca no módulo não há o que moldar: toca o Clássico.
      const loaded = moduleState.timbreId && moduleState.timbreId === this.nativeLoadedTimbres[moduleIndex];
      // Enquanto o SF2 ainda está chegando ele espera calado, sem tocar outro som no lugar.
      const missing = !moduleState.timbreId || (!loaded && this.settledTimbres[moduleIndex] === moduleState.timbreId);
      const carrier = vocoder.carrier === VOCODER_LIBRARY_CARRIER && missing ? VOCODER_CLASSIC_CARRIER : vocoder.carrier;
      const synth = carrier === VOCODER_SYNTH_CARRIER ? readSynthSettings(vocoder.synth) : null;
      const { voice, formant, attack, release, consonants, mix, gate, ensemble, bands } = vocoder;
      await hookKeysNative.setVocoder(moduleIndex, {
        moduleIndex, bands, carrier, voice, formant, attack, release, consonants, mix, gate, ensemble,
        catPatch: synth ? [...synth.catPatch] : [], holdMs: synth?.holdMs ?? 0, options: synth ? synthEngineOptions(synth) : 0,
      });
    }
    // Sem esperar: a pergunta do microfone não pode segurar o som.
    void this.updateVoiceInput();
  }

  /** A entrada fica aberta enquanto o preset atual, ou algum do mesmo banco, usa o Vocoder:
   * trocar de preset ao vivo não pode reabrir o áudio. */
  private async updateVoiceInput(): Promise<void> {
    if (!hookKeysNative.isAvailable() || !hookKeysNative.engineInitialized) return;
    if (this.voiceInputBusy) {
      this.voiceInputStale = true;
      return;
    }
    this.voiceInputBusy = true;
    try {
      const modules = this.getActivePresetState()?.modules ?? [];
      await hookKeysNative.setVoiceIsolation(modules.some(({ settings }) =>
        hasVocoder(settings) && readModuleVocoderSettings(settings.vocoder).isolate));
      const wanted = modules.some(({ settings }) => hasVocoder(settings)) || (this.voiceInputOpen
        && (this.bankStates.get(this.activeBank)?.presets ?? []).some((preset) => preset.modules.some(({ settings }) => hasVocoder(settings))));
      let denied = false;
      if (wanted) {
        // Pergunta uma vez só; depois de um "não", quem libera é o Ajustes do aparelho.
        const granted = this.voiceInputOpen || await hookKeysNative.requestVoiceInput(!this.voiceInputAsked);
        this.voiceInputAsked = true;
        denied = !granted;
        this.voiceInputOpen = granted;
      } else {
        this.voiceInputOpen = false;
      }
      await hookKeysNative.setVoiceCapture(this.voiceInputOpen, this.selectedAudioInputId, this.selectedAudioInputChannel);
      if (denied !== this.voiceInputDenied) {
        this.voiceInputDenied = denied;
        const moduleNumber = this.currentModalModuleNumber;
        if (this.modal && this.currentModalKind === 'module-settings' && this.moduleConfigPage === 'vocoder' && moduleNumber !== null) {
          this.renderVocoderPage(this.modal, moduleNumber);
        }
      }
    } catch {
      // Entrada fora do ar: a próxima sincronização tenta de novo.
    } finally {
      this.voiceInputBusy = false;
      if (this.voiceInputStale) {
        this.voiceInputStale = false;
        void this.updateVoiceInput();
      }
    }
  }

  /** Biblioteca na tela: a normal ou a aba Biblioteca do Vocoder. */
  private showingSoundLibrary(): boolean {
    return this.currentModalKind === 'sound-selection' || this.showingVocoderLibrary();
  }

  private showingVocoderLibrary(): boolean {
    return this.currentModalKind === 'module-settings' && this.moduleConfigPage === 'vocoder-library';
  }

  /** Botão Bronze Drummer da biblioteca: cadeado → desbloqueio; sem o pacote → pergunta e baixa. */
  private async chooseDrummer(moduleNumber: number, button: HTMLButtonElement): Promise<void> {
    const drummer = this.drummer;
    if (!drummer) return;
    if (!this.libraryUnlock.unlocked) {
      this.openChildModal('library-unlock', null, button);
      return;
    }
    button.disabled = true;
    const installed = await drummer.packInstalled().catch(() => false);
    button.disabled = false;
    if (!installed) {
      const modal = this.modal;
      if (!modal) return;
      modal.querySelector('[data-drummer-pack-confirmation]')?.remove();
      const confirmation = document.createElement('section');
      confirmation.className = 'user-sf2-remove-confirmation sound-library-download-confirmation';
      confirmation.dataset.drummerPackConfirmation = '';
      confirmation.setAttribute('role', 'alertdialog');
      confirmation.setAttribute('aria-modal', 'true');
      confirmation.setAttribute('aria-label', 'Pacote adicional');
      confirmation.innerHTML = `
        <div>
          <small>Bronze Drummer</small>
          <strong>Pacote adicional</strong>
          <p>${drummerPackMessage()}</p>
          <span>
            <button type="button" data-drummer-pack-choice="cancel">Cancelar</button>
            <button type="button" data-drummer-pack-choice="confirm">Confirmar</button>
          </span>
        </div>`;
      modal.append(confirmation);
      confirmation.addEventListener('click', (event) => {
        const choice = (event.target as Element).closest<HTMLElement>('[data-drummer-pack-choice]')?.dataset.drummerPackChoice;
        if (!choice) return;
        event.stopPropagation();
        confirmation.remove();
        if (choice !== 'confirm') return;
        void runDrummerDownload(this.root, drummer).then((done) => {
          if (done && this.mounted) this.selectDrummer(moduleNumber);
        });
      });
      confirmation.querySelector<HTMLButtonElement>('[data-drummer-pack-choice="cancel"]')?.focus();
      return;
    }
    this.selectDrummer(moduleNumber);
  }

  /** Coloca o Bronze Drummer no módulo: o SF2 sai antes (o kit volta no último salvo). */
  private selectDrummer(moduleNumber: number): void {
    const drummer = this.drummer;
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!drummer || !moduleState) return;
    if (moduleState.timbreId || moduleState.category) {
      moduleState.settings = settingsForSoundSelection(moduleState.settings, false);
      moduleState.category = '' as SoundCategoryId;
      moduleState.timbreId = null;
      moduleState.timbreName = moduleEmptySoundName(moduleNumber);
      moduleState.timbreColor = null;
      this.markPlayerStateChanged();
    }
    if (hasVocoder(moduleState.settings)) {
      moduleState.settings = withoutVocoder(moduleState.settings);
      this.markPlayerStateChanged();
    }
    drummer.select(moduleNumber - 1);
    this.closeModal();
    this.restoreActivePresetState();
    if (drummer.isDrummer(moduleNumber - 1)) this.setStatus(`Bronze Drummer no módulo ${moduleDisplayName(moduleNumber)}.`);
    if (hookKeysNative.isAvailable()) void this.syncNativeEngine();
  }

  private openDrummerEditor(index: number): void {
    const drummer = this.drummer;
    if (!drummer || this.drummerEditor) return;
    this.closeModal();
    this.drummerEditor = new DrummerEditor({
      controller: drummer,
      module: index,
      parent: this.root,
      showKnobFocus: (input) => this.showKnobFocus(input),
      bpm: () => this.metronome.getBpm(),
      onClose: () => { this.drummerEditor = null; },
    });
    this.drummerEditor.open();
  }

  // Clean: devolve o modulo ao estado sem timbre. O motor nativo desliga o
  // modulo sozinho na proxima sincronizacao, porque configureModule so o
  // habilita quando ha um timbre carregado.
  private async clearModuleTimbre(moduleNumber: number): Promise<void> {
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!moduleState) return;
    // O Bronze Drummer não é um SF2 do módulo: o Clean também tira o kit (o salvo continua guardado).
    const hadDrummer = this.drummer?.kits.has(moduleNumber - 1) ?? false;
    this.drummer?.remove(moduleNumber - 1);
    const alreadyEmpty = !moduleState.timbreId && !moduleState.category && !hadDrummer && !hasVocoder(moduleState.settings);
    moduleState.settings = withoutVocoder(settingsForSoundSelection(moduleState.settings, false));
    moduleState.category = '' as SoundCategoryId;
    moduleState.timbreId = null;
    moduleState.timbreName = moduleEmptySoundName(moduleNumber);
    moduleState.timbreColor = null;
    this.restoreActivePresetState();
    this.closeModal();
    if (alreadyEmpty) return;
    this.markPlayerStateChanged();
    this.setStatus(`Modulo ${moduleDisplayName(moduleNumber)} sem timbre selecionado.`);
    if (hookKeysNative.isAvailable()) await this.syncNativeEngine();
  }

  // Some a faixa RGB e o rótulo "new" assim que o timbre é aberto pela
  // primeira vez, mesmo que o usuário não baixe nem escute o preview. A
  // categoria segue com o "new" enquanto tiver outro timbre não visto dentro.
  private markSoundSeen(soundId: string, button: HTMLButtonElement, modal: HTMLElement): void {
    if (this.seenSoundIds.has(soundId)) return;
    this.seenSoundIds.add(soundId);
    this.markPlayerStateChanged();
    button.classList.remove('is-new');
    button.querySelector('.fixed-sound-new-badge')?.remove();
    const category = this.soundCatalog.get(soundId)?.category;
    if (!category) return;
    const folder = findSoundLibraryFolder(soundLibraryFolders(this.soundCatalog.categories), category);
    const stillHasNewSound = (folder?.sections ?? [])
      .some(({ sounds }) => sounds.some((sound) => !this.seenSoundIds.has(sound.id)));
    if (stillHasNewSound) return;
    const categoryButton = modal.querySelector<HTMLButtonElement>(`[data-sound-category="${folder?.id ?? category}"]`);
    categoryButton?.classList.remove('is-new');
    categoryButton?.querySelector('.fixed-sound-new-badge')?.remove();
  }

  /** `vocoder`: o timbre vira o som do Vocoder do módulo (aba Biblioteca dele). Pela biblioteca normal, entra no lugar do Vocoder. */
  private async selectFixedSound(moduleNumber: number, soundId: string, button?: HTMLButtonElement, vocoder = false): Promise<void> {
    const sound = this.soundCatalog.get(soundId);
    const moduleState = this.getActivePresetState()?.modules[moduleNumber - 1];
    if (!sound || !moduleState || !this.installedFixedSoundIds.has(soundId)) return;
    const previousSelection = {
      settings: moduleState.settings,
      category: moduleState.category,
      timbreId: moduleState.timbreId,
      timbreName: moduleState.timbreName,
      timbreColor: moduleState.timbreColor,
    };
    const selectionRevision = ++this.soundfontSelectionRevision;
    if (this.liveMidiEnabled) {
      this.nativePresetTransitionPending = true;
      this.preparePatternPlaybackForPresetTransition();
    }
    const keep = vocoder && hasVocoder(moduleState.settings) ? readModuleVocoderSettings(moduleState.settings.vocoder) : null;
    moduleState.settings = {
      ...withoutVocoder(this.librarySoundSettings(moduleState, moduleNumber, sound)),
      ...(keep ? { vocoder: { ...keep, carrier: VOCODER_LIBRARY_CARRIER } } : {}),
    };
    moduleState.category = sound.category;
    moduleState.timbreId = `fixed:${sound.id}`;
    moduleState.timbreName = sound.name;
    moduleState.timbreColor = sound.color;
    if (button) {
      for (const candidate of button.closest('.fixed-sound-panel, .vocoder-library-page')?.querySelectorAll<HTMLButtonElement>('[data-fixed-sound-id]') ?? []) {
        const selected = candidate === button;
        candidate.classList.toggle('is-current-timbre', selected);
        candidate.setAttribute('aria-current', String(selected));
      }
    }
    this.restoreActivePresetState();
    this.markPlayerStateChanged();
    if (!hookKeysNative.isAvailable()) {
      if (!keep) this.closeModal();
      return;
    }
    const loading = this.showSoundLoadingOverlay(this.modal, sound.name, moduleNumber);
    if (this.nativeSyncTimer !== null) {
      window.clearTimeout(this.nativeSyncTimer);
      this.nativeSyncTimer = null;
    }
    await this.syncNativeEngine();
    if (selectionRevision !== this.soundfontSelectionRevision) return;
    if (this.nativeLoadedTimbres[moduleNumber - 1] !== moduleState.timbreId) {
      Object.assign(moduleState, previousSelection);
      this.restoreActivePresetState();
      this.markPlayerStateChanged();
      this.showSoundLoadingError(loading, `Não foi possível carregar ${sound.name}. Tente novamente.`);
      return;
    }
    this.setStatus(`${sound.name} carregado no módulo ${moduleDisplayName(moduleNumber)}.`);
    // No Vocoder a aba Biblioteca continua aberta, para ouvir um timbre atrás do outro.
    if (keep) loading?.remove();
    else this.closeModal();
  }

  private showSoundLoadingOverlay(modal: HTMLElement | null, name: string, moduleNumber: number): HTMLElement | null {
    if (!modal) return null;
    modal.querySelector('[data-sound-loading]')?.remove();
    const overlay = document.createElement('div');
    overlay.className = 'sound-loading-overlay';
    overlay.dataset.soundLoading = '';
    overlay.setAttribute('role', 'status');
    overlay.setAttribute('aria-live', 'polite');
    overlay.innerHTML = `
      <div>
        <span class="loading-orbit" aria-hidden="true"></span>
        <strong>Carregando timbre…</strong>
        <p>${escapeMarkup(name)} · Módulo ${moduleDisplayName(moduleNumber)}</p>
        <small data-sound-loading-progress>Preparando o timbre no motor…</small>
      </div>
    `;
    modal.querySelector('.player-modal__surface')?.append(overlay);
    return overlay;
  }

  private showSoundLoadingError(overlay: HTMLElement | null, message: string): void {
    if (!overlay) return;
    overlay.classList.add('is-error');
    overlay.innerHTML = `
      <div>
        <strong>O timbre não ficou pronto</strong>
        <p>${escapeMarkup(message)}</p>
        <button type="button">Entendi</button>
      </div>
    `;
    overlay.querySelector<HTMLButtonElement>('button')?.addEventListener('click', () => overlay.remove(), { once: true });
  }

  private async toggleSoundPreview(button: HTMLButtonElement): Promise<void> {
    const sound = this.selectedCatalogSoundId ? this.soundCatalog.get(this.selectedCatalogSoundId) : null;
    if (!sound) return;
    if (button.classList.contains('is-playing')) {
      this.soundLibraryEngine.preview.stop();
      button.classList.remove('is-playing');
      button.querySelector<HTMLElement>('span')!.textContent = 'Ouvir preview';
      return;
    }
    const label = button.querySelector<HTMLElement>('span');
    button.disabled = true;
    if (label) label.textContent = 'Carregando preview...';
    try {
      await this.soundLibraryEngine.preview.play(sound);
      if (!button.isConnected) return;
      button.classList.add('is-playing');
      if (label) label.textContent = 'Parar preview';
    } catch {
      if (label) label.textContent = 'Ouvir preview';
      this.updateSoundDownloadMessage('Não foi possível reproduzir o preview.');
    } finally {
      if (button.isConnected) button.disabled = false;
    }
  }

  private downloadSelectedSound(button: HTMLButtonElement): void {
    const sound = this.selectedCatalogSoundId ? this.soundCatalog.get(this.selectedCatalogSoundId) : null;
    if (!sound) return;
    // Já está baixando (por ex. o usuário voltou e entrou de novo no mesmo
    // timbre): não começa outro download por cima.
    if (this.activeSoundDownloads.has(sound.id)) return;
    button.disabled = true;
    const abort = new AbortController();
    this.activeSoundDownloads.set(sound.id, {
      sound, percentage: 0, abort, state: 'queued', source: 'manual',
    });
    button.textContent = this.soundDownloadQueueRunning ? 'Na fila…' : 'Baixando…';
    this.renderActiveSoundDownloadsBanner();
    this.syncSoundDownloadButtons();
    void this.processSoundDownloadQueue();
  }

  private async uninstallSelectedSound(button: HTMLButtonElement): Promise<void> {
    const soundId = this.selectedCatalogSoundId;
    if (!soundId) return;
    button.disabled = true;
    try {
      await this.removeInstalledFixedSound(soundId);
      this.returnToPreviousModal();
    } catch {
      this.updateSoundDownloadMessage('Não foi possível desinstalar este timbre.');
      button.disabled = false;
    }
  }

  private async removeInstalledFixedSound(soundId: string): Promise<void> {
    {
      await this.soundLibraryEngine.remove(soundId);
      this.installedFixedSoundIds.delete(soundId);
      const reference = `fixed:${soundId}`;
      for (const bank of this.bankStates.values()) {
        for (const preset of bank.presets) {
          for (const moduleIndex of moduleIndices) {
            const module = preset.modules[moduleIndex];
            if (!module || module.timbreId !== reference) continue;
            module.settings = settingsForSoundSelection(module.settings, false);
            module.timbreId = null;
            module.timbreName = moduleEmptySoundName(moduleIndex + 1);
            module.timbreColor = null;
          }
        }
      }
      this.nativeLoadedTimbres.fill(null);
      this.nativeBankSignature = '';
      this.restoreActivePresetState();
      this.markPlayerStateChanged();
    }
  }

  private async downloadSelectedPerformanceAsset(button: HTMLButtonElement): Promise<void> {
    const asset = this.selectedPerformanceAsset;
    if (!asset) return;
    if (!asset.assetUrl) {
      this.updateSoundDownloadMessage('O arquivo ainda não foi publicado pelo administrador.');
      return;
    }
    if (!(await hasStorageFor(asset.byteSize))) {
      this.updateSoundDownloadMessage('Armazenamento insuficiente para baixar este som.');
      return;
    }
    const trigger = this.modalTrigger instanceof HTMLButtonElement ? this.modalTrigger : null;
    button.disabled = true;
    this.soundDownloadAbort?.abort();
    this.soundDownloadAbort = new AbortController();
    try {
      this.updateSoundDownloadMessage('Baixando...');
      const response = await fetch(asset.assetUrl, { signal: this.soundDownloadAbort.signal, cache: 'no-store' });
      if (!response.ok) throw new Error(`performance_download_failed:${response.status}`);
      const file = await response.blob();
      if (file.size === 0) throw new Error('performance_download_empty');
      if (asset.byteSize && file.size !== asset.byteSize) throw new Error('performance_size_mismatch');
      const sha256 = await sha256ForBlob(file);
      const storageId = performanceStorageId(asset.id);
      await this.soundLibrary.installFixed({
        soundId: storageId,
        file,
        byteSize: file.size,
        sha256,
        catalogVersion: asset.assetVersion,
        installedAt: new Date().toISOString(),
      });
      this.installedFixedSoundIds.add(storageId);
      this.updateSoundDownloadProgress(100, 'Download concluído');
      this.closeModal();
      if (trigger?.isConnected) this.activatePerformanceButton(trigger);
    } catch (error) {
      if (!(error instanceof DOMException && error.name === 'AbortError')) {
        this.updateSoundDownloadMessage('Não foi possível baixar este som. Confira a conexão e tente novamente.');
      }
    } finally {
      this.soundDownloadAbort = null;
      if (button.isConnected) button.disabled = false;
    }
  }

  private async downloadBackupSounds(modal: HTMLElement, button: HTMLButtonElement): Promise<void> {
    const sounds = this.pendingBackupDownloads;
    const message = modal.querySelector<HTMLElement>('[data-backup-download-message]');
    button.disabled = true;
    this.soundDownloadAbort?.abort();
    this.soundDownloadAbort = new AbortController();
    let completed = 0;
    try {
      for (const sound of sounds) {
        if (message) message.textContent = `Baixando ${sound.name} (${completed + 1} de ${sounds.length})...`;
        await this.soundLibraryEngine.install(sound.id, undefined, this.soundDownloadAbort.signal);
        this.installedFixedSoundIds.add(sound.id);
        completed += 1;
      }
      this.pendingBackupDownloads = this.pendingBackupDownloads.filter((sound) => !this.installedFixedSoundIds.has(sound.id));
      this.syncNativeEngine();
      this.returnToPreviousModal();
      const restoredMessage = this.modal?.querySelector<HTMLElement>('[data-user-profile-message]');
      if (restoredMessage) {
        restoredMessage.textContent = this.pendingBackupDownloads.length > 0
          ? `Backup restaurado. ${this.pendingBackupDownloads.length} timbre(s) ainda aguardam download.`
          : 'Backup restaurado e timbres baixados.';
      }
    } catch (error) {
      if (!(error instanceof DOMException && error.name === 'AbortError') && message) {
        message.textContent = `O download parou após ${completed} de ${sounds.length} timbres. Confira a conexão ou o armazenamento.`;
      }
      if (button.isConnected) button.disabled = false;
    } finally {
      this.soundDownloadAbort = null;
    }
  }

  private updateSoundDownloadProgress(percentage: number, label: string): void {
    const progress = this.modal?.querySelector<HTMLElement>('[data-sound-download-progress]');
    const message = this.modal?.querySelector<HTMLElement>('[data-sound-download-message]');
    if (progress) progress.style.setProperty('--download-progress', `${Math.max(0, Math.min(100, percentage))}%`);
    if (message) message.textContent = label;
  }

  private updateSoundDownloadMessage(message: string): void {
    const element = this.modal?.querySelector<HTMLElement>('[data-sound-download-message]');
    if (element) element.textContent = message;
  }

  private async submitLibraryUnlock(form: HTMLFormElement, modal: HTMLElement): Promise<void> {
    const submit = requiredElement<HTMLButtonElement>(form, 'button[type="submit"]');
    if (submit.disabled) return;
    const fields = new FormData(form);
    const status = requiredElement<HTMLElement>(form, '[data-library-unlock-status]');
    submit.disabled = true;
    status.textContent = 'Validando…';
    try {
      const limit = await this.libraryUnlock.activate(String(fields.get('email') ?? ''), String(fields.get('cpf') ?? ''));
      this.libraryTermsLimit = limit ?? 6;
      this.refreshLibraryAccess();
      this.setStatus('Biblioteca desbloqueada neste dispositivo.');
      if (this.modal === modal) {
        const trigger = this.modalTrigger ?? this.root;
        this.returnToPreviousModal();
        if (this.modal) this.openChildModal('library-terms', null, trigger);
        else this.openModal('library-terms', null, trigger);
      }
    } catch (error) {
      status.textContent = error instanceof Error ? error.message : 'Não foi possível validar o cadastro agora.';
    } finally {
      submit.disabled = false;
    }
  }

  private openChildModal(kind: ModalKind, moduleNumber: number | null, trigger: HTMLElement): void {
    this.pushModalHistory();
    this.openModal(kind, moduleNumber, trigger, true);
  }

  // Redesenha o diálogo aberto (com o rascunho do campo) depois de uma mudança feita nele.
  private reopenCurrentModal(): void {
    if (!this.currentModalKind || !this.modalTrigger) return;
    this.pushModalHistory();
    this.returnToPreviousModal();
  }

  private pushModalHistory(): void {
    if (this.currentModalKind && this.modalTrigger) {
      const field = this.currentModalKind === 'bank-name' ? '[data-bank-name-input]'
        : this.currentModalKind === 'tempo-edit' ? '[data-tempo-input]' : undefined;
      const input = field && this.modal?.querySelector<HTMLInputElement>(field);
      this.modalHistory.push({
        learnDraft: this.currentModalKind === 'cc-learn' && this.pendingCcLearn ? {
          target: this.pendingCcLearn, controller: this.pendingCcController, source: this.pendingCcSource,
          options: { inverted: this.pendingCcInverted, minimumPercent: this.pendingCcMinimumPercent,
            maximumPercent: this.pendingCcMaximumPercent }, endpoint: this.pendingCcLimitEndpoint,
        } : undefined,
        draft: input && field ? { field, value: input.value,
          bankAdvanced: Boolean(this.modal?.querySelector('[data-bank-modes]:not([hidden])')) } : undefined,
        kind: this.currentModalKind,
        moduleNumber: this.currentModalModuleNumber,
        trigger: this.modalTrigger,
      });
    }
  }

  private returnToPreviousModal(): void {
    const previous = this.modalHistory.pop();
    if (!previous) {
      this.closeModal();
      return;
    }
    this.closeModal(false, true);
    if (previous.learnDraft) {
      const draft = previous.learnDraft;
      this.pendingCcLearn = draft.target;
      this.pendingCcController = draft.controller;
      this.pendingCcSource = draft.source;
      this.pendingCcInverted = draft.options.inverted;
      this.pendingCcMinimumPercent = draft.options.minimumPercent;
      this.pendingCcMaximumPercent = draft.options.maximumPercent;
      this.pendingCcLimitEndpoint = draft.endpoint;
    }
    this.openModal(previous.kind, previous.moduleNumber, previous.trigger, true);
    if (previous.draft) {
      const input = this.modal?.querySelector<HTMLInputElement>(previous.draft.field);
      if (input) input.value = previous.draft.value;
      if (previous.draft.bankAdvanced) this.modal?.querySelector<HTMLButtonElement>('[data-modal-action="open-bank-advanced"]')?.click();
    }
  }

  /** Nota do teclado geral da tela (o do Player e o da CAM). */
  private readonly screenKeyboardNote = (noteNumber: number, pressed: boolean, velocity: number): string | null => {
    const inputId = this.keyboardMidiRouter?.note(noteNumber, pressed, velocity) ?? null;
    this.updatePerformanceNoteDisplay(`touch:${noteNumber}`, noteNumber, pressed);
    this.patternPlayback.handleInput({ inputId, noteNumber, pressed, velocity });
    if (pressed) this.learnNoteRangeFrom(noteNumber, inputId);
    return inputId;
  };

  /** Liga os teclados das telas do B3 (dois manuais) e do Synth que estão na janela aberta. */
  private mountEditorKeyboards(modal: HTMLElement): void {
    this.destroyEditorKeyboards();
    for (const root of modal.querySelectorAll<HTMLElement>('[data-editor-keyboard]')) {
      const manual = root.dataset.organManual;
      const controller = new PerformanceKeyboardController(root, () => {},
        manual ? this.moduleScreenNote(MODULE_SCREEN_INPUT[manual === 'lower' ? 'organLower' : 'organUpper'], 7)
          : this.moduleScreenNote(MODULE_SCREEN_INPUT.synth, 8));
      controller.mount();
      this.editorKeyboards.push({ controller, midi: root.hasAttribute('data-editor-keyboard-midi') });
    }
  }

  /**
   * Teclados de dentro das telas do B3 e do Synth: cada um tem a sua entrada no motor, que só o módulo
   * dono escuta. Não passam pelo caminho do teclado geral.
   */
  private moduleScreenNote(slot: number, moduleNumber: number): (noteNumber: number, pressed: boolean, velocity: number) => string | null {
    const held = new Map<number, string | null>();
    return (noteNumber, pressed, velocity) => {
      const inputId = pressed
        ? this.getActivePresetState()?.modules[moduleNumber - 1]?.midiInputId ?? null
        : held.get(noteNumber) ?? null;
      if (pressed) held.set(noteNumber, inputId);
      else held.delete(noteNumber);
      this.sendNativeMidi(slot, pressed ? 0x90 : 0x80, noteNumber, pressed ? velocity : 0);
      this.updatePerformanceNoteDisplay(`touch:${slot}:${noteNumber}`, noteNumber, pressed);
      this.patternPlayback.handleInput({ inputId, noteNumber, pressed, velocity }, moduleNumber);
      if (pressed) this.learnNoteRangeFrom(noteNumber, inputId);
      return inputId;
    };
  }

  /** Nome do dispositivo em MIDI 1 a 3, como o midiSlotName do Swift. */
  private midiSlotName(slot: number): string {
    const deviceId = this.selectedMidiInputIds[slot];
    if (!deviceId) return 'Nenhum';
    return this.midiInput.getInputDevices().find(({ id }) => id === deviceId)?.name ?? 'Não conectado';
  }

  private setOrganManualInput(lower: boolean, input: number): void {
    const moduleState = this.getActivePresetState()?.modules[6];
    if (!moduleState) return;
    const settings = readOrganSettings(moduleState.settings.organ);
    const slot = Number.isInteger(input) && input >= 0 && input <= 2 ? input : -2;
    if (lower) settings.lowerInput = slot;
    else settings.upperInput = slot;
    moduleState.settings.organ = settings;
    this.markPlayerStateChanged();
    void this.syncNativeEngine();
  }

  /** Abas UPPER/LOWER: só os drawbars e o registro mudam (os manuais seguem tocando). */
  private showOrganManualDrawbars(modal: HTMLElement, lower: boolean): void {
    this.organEditingLower = lower;
    const settings = readOrganSettings(this.getActivePresetState()?.modules[6]?.settings.organ);
    const bars = lower ? settings.lowerDrawbars : settings.drawbars;
    const console = modal.querySelector<HTMLElement>('[data-organ-drawbars]');
    if (console) {
      console.dataset.organManual = lower ? 'lower' : 'upper';
      console.innerHTML = organDrawbarsMarkup(bars);
    }
    const registration = modal.querySelector<HTMLOutputElement>('[data-organ-registration]');
    if (registration) registration.value = organRegistration(bars);
    for (const tab of modal.querySelectorAll<HTMLButtonElement>('[data-organ-manual-tab]')) {
      const selected = (tab.dataset.organManualTab === 'lower') === lower;
      tab.classList.toggle('is-selected', selected);
      tab.setAttribute('aria-pressed', String(selected));
    }
  }

  private destroyEditorKeyboards(): void {
    for (const { controller } of this.editorKeyboards) controller.destroy();
    this.editorKeyboards = [];
  }

  private closeModal(restoreFocus = true, preserveHistory = false): void {
    if (!this.modal) return;
    this.destroyEditorKeyboards();
    queueMicrotask(() => this.syncBlockedNotes());
    this.hideStudioContextMenu();

    if (this.currentModalKind === 'user') this.userPhotoCrop = null;
    this.eqBandDrag = null;
    this.knobDrag = null;
    // Fechando a janela o visor do knob sai junto, sem esperar o tempo dele.
    this.hideKnobFocus();
    if (this.currentModalKind === 'sound-download' || this.currentModalKind === 'performance-download' || this.currentModalKind === 'backup-download') {
      // Sair da janela não cancela o download: ele continua e o andamento passa
      // a aparecer na faixa do topo, no lugar do nome da música.
      this.soundLibraryEngine.preview.stop();
    }

    if (this.modal.classList.contains('player-modal--cc-learn')) {
      this.pendingCcLearn = null;
      this.pendingCcController = null;
      this.pendingCcSource = null;
      this.pendingCcInverted = false;
      this.pendingCcMinimumPercent = 0;
      this.pendingCcMaximumPercent = 100;
      this.pendingCcLimitEndpoint = 'maximum';
    }
    if (this.modal.classList.contains('player-modal--cc-clear-confirm') && !preserveHistory) {
      this.pendingCcClear = null;
    }
    if (this.modal.classList.contains('player-modal--compatibility-mode')) {
      this.pendingCompatibilityMode = null;
    }

    this.tracksPanelController?.destroy();
    this.tracksPanelController = null;
    this.outputFaderController?.destroy();
    this.outputFaderController = null;
    this.tabletInputKeyboardController?.destroy();
    this.tabletInputKeyboardController = null;
    this.modal.removeEventListener('keydown', this.handleModalKeydown);
    this.modal.remove();
    this.modal = null;
    this.currentModalKind = null;
    this.currentModalModuleNumber = null;
    this.renderedAnalysisModuleIndex = null;
    this.root.querySelector<HTMLElement>('.player-screen')?.removeAttribute('aria-hidden');

    if (restoreFocus && this.modalTrigger?.isConnected) this.modalTrigger.focus();
    this.modalTrigger = null;
    if (!preserveHistory) this.modalHistory = [];
    this.syncUnlockOrientation();
  }

  /** Só no Android celular: com a janela de desbloquear aberta a tela fica na vertical; ao sair volta à paisagem.
   * O adiamento junta o fechar e abrir seguidos (Voltar, ou ir para os termos) numa rotação só. */
  private syncUnlockOrientation(): void {
    if (document.documentElement.dataset.platform !== 'android' || !this.cellularLayout) return;
    if (this.unlockOrientationTimer !== null) window.clearTimeout(this.unlockOrientationTimer);
    this.unlockOrientationTimer = window.setTimeout(() => {
      this.unlockOrientationTimer = null;
      const wantPortrait = this.currentModalKind === 'library-unlock';
      if (wantPortrait === this.unlockPortrait) return;
      this.unlockPortrait = wantPortrait;
      void hookKeysNative.lockOrientation(wantPortrait ? 'portrait' : 'landscape');
    }, 0);
  }

  private onModalKeydown(event: KeyboardEvent): void {
    if (!this.modal) return;

    if (
      this.desktopRuntime
      && event.key === 'Enter'
      && !event.repeat
      && !event.isComposing
      && !event.ctrlKey
      && !event.metaKey
      && !event.altKey
      && !event.shiftKey
    ) {
      const target = event.target;
      // Enter confirma campos simples no desktop. Em controles que usam Enter
      // para editar a própria opção ou inserir uma nova linha, ele permanece
      // com o comportamento nativo.
      if (!(target instanceof Element) || !target.closest('textarea, select, [contenteditable="true"]')) {
        const nestedDialog = Array.from(
          this.modal.querySelectorAll<HTMLElement>('[role="alertdialog"]'),
        ).at(-1);
        const nestedButtons = nestedDialog
          ? Array.from(nestedDialog.querySelectorAll<HTMLButtonElement>('button:not(:disabled)'))
          : [];
        const confirmButton = nestedButtons.at(-1)
          ?? this.modal.querySelector<HTMLButtonElement>('.player-modal__confirm-button:not(:disabled)');
        if (confirmButton) {
          event.preventDefault();
          event.stopPropagation();
          confirmButton.click();
          return;
        }
      }
    }

    if (event.key === 'Escape') {
      event.preventDefault();
      if (this.currentModalKind === 'library-terms') return;
      const ccClearAlert = this.modal.querySelector('[data-cc-clear-alert]');
      if (ccClearAlert) {
        ccClearAlert.remove();
        this.pendingCcClear = null;
        return;
      }
      if (this.currentModalKind === 'cc-clear-confirm' && this.modalHistory.length > 0) {
        this.leaveCcClearConfirmation();
        return;
      }
      if (this.currentModalKind === 'cc-clear-confirm') this.pendingCcClear = null;
      if (this.modalHistory.length > 0) this.returnToPreviousModal();
      else this.closeModal();
      return;
    }

    if (event.key !== 'Tab') return;
    const focusable = Array.from(
      this.modal.querySelectorAll<HTMLElement>(
        'button:not(:disabled), input:not(:disabled), select:not(:disabled), textarea:not(:disabled)',
      ),
    );
    if (focusable.length === 0) {
      event.preventDefault();
      return;
    }

    const first = focusable[0];
    const last = focusable[focusable.length - 1];
    if (!first || !last) return;

    if (event.shiftKey && document.activeElement === first) {
      event.preventDefault();
      last.focus();
    } else if (!event.shiftKey && document.activeElement === last) {
      event.preventDefault();
      first.focus();
    }
  }

  private async logout(button: HTMLButtonElement): Promise<void> {
    if (this.logoutBusy) return;
    this.logoutBusy = true;
    button.disabled = true;
    button.setAttribute('aria-busy', 'true');
    this.setStatus('Saindo...');

    try {
      await this.onLogout();
    } catch {
      this.logoutBusy = false;
      button.disabled = false;
      button.removeAttribute('aria-busy');
      const message = navigator.onLine
        ? 'Não foi possível sair agora. Tente novamente.'
        : 'Conecte este dispositivo à internet para sair da conta.';
      const modalMessage = this.modal?.querySelector<HTMLElement>('.user-device-message');
      if (modalMessage) {
        modalMessage.textContent = message;
        modalMessage.classList.add('is-error');
      }
      this.setStatus(message);
    }
  }

  private async restoreSavedPlayerState(): Promise<void> {
    try {
      const saved = await this.playerState.load();
      if (this.stateChangedBeforeRestore) { this.drummerStateReady = true; return; }
      if (saved) this.applySavedPlayerState(saved);
      await this.restoreEffectAudioAssignments();
      // Só com os presets do usuário carregados um SF2 no módulo pode tirar o Bronze Drummer.
      this.drummerStateReady = true;
      this.restoreActivePresetState();
      this.renderActivePadBank();
      this.renderActiveEffectBank();
      this.updateVisibleView();
      if (isRecord(saved)) await this.restoreSongSelection(saved.tracksSelectedId);
    } catch {
      this.setStatus('Suas configurações serão sincronizadas quando houver conexão.');
    } finally {
      this.drummerStateReady = true;
    }
  }

  private async restoreSongSelection(id: unknown): Promise<void> {
    if (typeof id !== 'string' || !this.trackTransport) return;
    const track = await this.trackLibrary.getTrack(id);
    if (track && !this.trackTransport.getSnapshot().selectedTrackId) await this.trackTransport.selectTrack(track);
  }

  private async restoreEffectAudioAssignments(): Promise<void> {
    await Promise.all(EFFECT_BANK_IDS.filter((bank) => bank !== '1').flatMap((bank) => (
      (this.effectPadStates.get(bank) ?? []).map(async (effect, index) => {
        const fileName = await this.effectAudioLibrary.getFileName(bank, index + 1).catch(() => null);
        effect.audioFileName = fileName;
      })
    )));
  }

  private markPlayerStateChanged(syncNative = true): void {
    this.persistActiveSynthPreset();
    this.syncBlockedNotes();
    this.schedulePlayerStateSave();
    if (syncNative) this.scheduleNativeEngineSync();
  }

  private schedulePlayerStateSave(): void {
    this.stateChangedBeforeRestore = true;
    this.playerStateDirty = true;
    this.saveActivePresetState();
    if (this.playerStateSaveTimer !== null) window.clearTimeout(this.playerStateSaveTimer);
    this.playerStateSaveTimer = window.setTimeout(() => this.flushPlayerStateSave(), 180);
  }

  // `immediate` is for the paths where the app is going away, so the debounced
  // writes further down the chain would never get their turn.
  private flushPlayerStateSave(immediate = false): void {
    if (this.playerStateSaveTimer !== null) window.clearTimeout(this.playerStateSaveTimer);
    this.playerStateSaveTimer = null;
    if (!this.stateChangedBeforeRestore || !this.playerStateDirty) {
      if (immediate) this.playerState.persistNow();
      return;
    }
    this.playerStateDirty = false;
    this.saveActivePresetState();
    const state = this.createSavedPlayerState();
    if (immediate) this.playerState.saveNow(state);
    else this.playerState.save(state);
  }

  // Knobs send while they move. Resetting the timer on every change (debounce)
  // held the engine back until the finger stopped; now a pending send is kept,
  // and changes made while one is still running merge into a single follow-up
  // instead of queueing a backlog on slower devices.
  private scheduleNativeEngineSync(): void {
    this.drummer?.refreshRealtime();
    if (!hookKeysNative.isAvailable()) return;
    if (this.nativeSyncInFlight) {
      this.nativeSyncRequested = true;
      return;
    }
    if (this.nativeSyncTimer !== null) return;
    const run = () => {
      this.nativeSyncTimer = null;
      this.nativeSyncInFlight = true;
      void this.syncNativeEngine().finally(() => {
        this.nativeSyncInFlight = false;
        if (!this.nativeSyncRequested || !this.mounted) return;
        this.nativeSyncRequested = false;
        this.scheduleNativeEngineSync();
      });
    };
    // Com a tela apagada o WebView segura os timers (1 s, e depois de alguns
    // minutos 1 minuto): um preset trocado pelo teclado só chegaria ao motor
    // muito depois. Uma mensagem do MessageChannel não é segurada.
    if (document.visibilityState === 'hidden' && typeof MessageChannel === 'function') {
      this.nativeSyncTimer = -1;
      const channel = new MessageChannel();
      // Cancelado (clearTimeout zera o marcador): não roda.
      channel.port1.onmessage = () => { channel.port1.close(); if (this.nativeSyncTimer === -1) run(); };
      channel.port2.postMessage(null);
      return;
    }
    this.nativeSyncTimer = window.setTimeout(run, NATIVE_SYNC_INTERVAL_MS);
  }

  private sendNativeMidi(inputSlot: number, status: number, data1: number, data2: number): void {
    if (!hookKeysNative.isAvailable() || !this.liveMidiEnabled) return;
    const type = status & 0xf0;
    const releasesHeldVoices = type === 0x80 || (type === 0x90 && data2 === 0) ||
      (type === 0xb0 && data1 === 64 && data2 < 64);
    if (this.nativeEngineReady || ((this.nativePresetTransitionPending || this.nativePresetTransitionInFlight) && releasesHeldVoices)) {
      // O caminho de execução ao vivo não espera round-trip da WebView: o
      // callback nativo recebe a mensagem imediatamente e o áudio continua
      // independente de qualquer trabalho da interface.
      void hookKeysNative.sendMidi(inputSlot, status, data1, data2).catch(() => {
        this.nativeEngineReady = false;
      });
      return;
    }
    // Mensagens de performance nunca são guardadas para reprodução posterior.
    // Recupere a saída uma vez, mas descarte esta nota/expressão.
    if (this.nativeRecoveryPromise) return;
    this.nativeRecoveryPromise = this.ensureNativeAudioReady()
      .catch(() => {
        this.nativeEngineReady = false;
        this.setStatus('A saída de áudio está sendo recuperada.');
      }).finally(() => { this.nativeRecoveryPromise = null; });
  }

  private async ensureNativeAudioReady(): Promise<void> {
    if (!hookKeysNative.isAvailable() || !this.mounted) return;
    await this.nativeBootPromise.catch(() => undefined);
    if (!this.mounted) return;
    // Caminho normal de performance: nenhuma consulta JS/nativa extra por
    // nota. O monitor de rota invalida esta flag quando a saída cai.
    if (this.nativeEngineReady) return;
    let status = await hookKeysNative.audioOutputStatus();
    // Na primeira abertura o AVAudioEngine pode já estar rodando enquanto o
    // primeiro callback ainda não chegou. Dê tempo à rota antes de destruí-la
    // e criar outra — especialmente após login/orientação no iPhone.
    for (let attempt = 0; !status.ready && attempt < 8; attempt += 1) {
      await new Promise(resolve => window.setTimeout(resolve, 100));
      if (!this.mounted) return;
      status = await hookKeysNative.audioOutputStatus();
    }
    if (!status.ready) {
      this.nativeEngineReady = false;
      await this.fallbackToDefaultAudioOutput(true);
    }
    if (!this.nativeEngineReady) await this.syncNativeEngine();
    if (!this.nativeEngineReady) {
      throw new Error(this.nativeStartupErrorMessage());
    }
  }

  private nativeStartupErrorMessage(): string {
    const raw = nativeErrorMessage(this.nativeEngineSyncError) ?? hookKeysNative.initializationErrorMessage();
    if (!raw || raw === 'native_audio_unavailable') {
      return 'O áudio nativo do iPhone não iniciou. Toque em Tentar novamente.';
    }
    if (/not implemented|plugin.*unavailable|not available/i.test(raw)) {
      return 'A interface e o motor nativo são de versões diferentes. Instale novamente este build.';
    }
    return raw;
  }

  private syncNativeEngine(): Promise<void> {
    if (!hookKeysNative.isAvailable()) return Promise.resolve();
    const configurationReady = this.queueNativeConfiguration();
    // A fila leve de comandos fica livre enquanto o arquivo grande é lido.
    // Quem precisa aguardar o timbre (boot/seleção) aguarda somente esta fila.
    const revision = this.soundfontSelectionRevision;
    this.nativeSoundfontSyncQueue = this.nativeSoundfontSyncQueue
      .catch(() => undefined)
      .then(async () => {
        await configurationReady;
        // Trocou de preset, a próxima nota já é dele. A camada anterior segura
        // só as notas que já estavam soando (release, sustain); nenhuma nota
        // nova vai para o timbre antigo. Módulos cujo SF2 ainda está chegando
        // ficam desligados na camada nova (enabled exige o timbre carregado)
        // e entram sozinhos na reconfiguração depois do carregamento.
        if (this.mounted && this.nativePresetTransitionInFlight) {
          await hookKeysNative.commitPresetTransition();
          await this.releasePatternNotesAfterPresetCommit();
          this.nativePresetTransitionInFlight = false;
          await this.syncVocoders();
        }
        if (!this.mounted || revision !== this.soundfontSelectionRevision) return;
        this.prepareNativeBank();
        await this.syncNativeSoundfonts(revision);
        if (revision === this.soundfontSelectionRevision) {
          const modules = this.getActivePresetState()?.modules;
          for (const index of moduleIndices) this.settledTimbres[index] = modules?.[index]?.timbreId ?? null;
        }
        if (this.mounted) await this.queueNativeConfiguration();
      })
      .catch(() => {
        if (this.mounted) this.setStatus('Não foi possível sincronizar os timbres. Tente novamente.');
      });
    return this.nativeSoundfontSyncQueue;
  }

  private queueNativeConfiguration(): Promise<void> {
    this.nativeEngineSyncQueue = this.nativeEngineSyncQueue
      .catch(() => undefined)
      .then(() => this.performNativeEngineSync())
      .then(() => {
        if (this.mounted) {
          this.nativeEngineReady = true;
          this.nativeEngineSyncError = null;
        }
      })
      .catch((error) => {
        this.nativeEngineReady = false;
        this.nativeEngineSyncError = error;
        this.setStatus('O motor de áudio será sincronizado novamente.');
      });
    return this.nativeEngineSyncQueue;
  }

  private async performNativeEngineSync(): Promise<void> {
    if (!await hookKeysNative.initialize(this.bufferSize, this.sampleRate)) {
      throw new Error(hookKeysNative.initializationErrorMessage() ?? 'native_audio_unavailable');
    }
    await hookKeysNative.setLiteMode(this.liteMode);
    if (this.nativePresetTransitionPending || this.nativePresetTransitionInFlight) {
      this.nativePresetTransitionPending = false;
      if (!this.nativePresetTransitionInFlight) {
        this.nativePresetTransitionInFlight = true;
        try {
          await hookKeysNative.beginPresetTransition();
        } catch (error) {
          this.nativePresetTransitionInFlight = false;
          this.nativePresetTransitionPending = true;
          throw error; // never apply new settings onto the still-audible old layer
        }
      }
    }
    const preset = this.getActivePresetState();
    const configurationTasks: Promise<void>[] = [
      hookKeysNative.setGlobalTranspose(this.globalOctaveShift * 12 + this.globalTransposeSemitones),
    ];
    for (const moduleIndex of moduleIndices) {
      const moduleState = preset?.modules[moduleIndex];
      const selectedSlot = moduleState?.midiInputId
        ? this.selectedMidiInputIds.indexOf(moduleState.midiInputId)
        : -1;
      const outputRoute = isAudioBusRoute(moduleState?.settings.outputRoute, this.activeAudioChannelCount())
        ? moduleState.settings.outputRoute as AudioBusRoute
        : this.audioRouting.timbres;
      const nativeOutputRoute = parseAudioBusRoute(outputRoute);
      const synthSettings = moduleIndex === 7 ? readSynthSettings(moduleState?.settings.synth) : null;
      const organSettings = moduleIndex === 6 ? readOrganSettings(moduleState?.settings.organ) : null;
      // No Sens: desliga o envelope do amplificador (o que faz o volume
      // seguir o velocity), soando sempre no ganho pleno da wave. É o motor
      // quem aplica isso agora — inclusive nas notas já soando, na hora —
      // então a curva de velocity continua valendo do jeito real.
      const noSens = moduleIndex === 6 ? true : synthSettings
        ? synthSettings.noVelocitySensitivity
        : readAmpDepth(moduleState?.settings ?? {}) === 0;

      const velocityCurve = this.resolvedVelocityCurve(moduleState?.settings.velocityCurve);
      // Mono/Legato agora é o motor quem decide (substitui e devolve a nota
      // anterior ainda presa): não força mais a polifonia a 1, senão o
      // roteador rouba a nota antes do motor conseguir devolvê-la.
      const mono = moduleIndex !== 7 && moduleState?.settings.voiceMode === 'mono';
      const legato = mono && readLegato(moduleState?.settings ?? {});
      // O Bronze B3 não usa Arpeggiator. Os demais escutam seu próprio slot
      // gerado (base + índice do módulo) — ver arpeggiatorInputSlotForModule.
      const arpeggiatorSettings = readArpeggiatorSettings(moduleState?.settings.arpeggiator);
      if (moduleIndex === 6) arpeggiatorSettings.enabled = false;
      const patternInputSlot = arpeggiatorSettings.enabled
        ? arpeggiatorInputSlotForModule(moduleIndex + 1)
        : null;
      const drumSound = findDrumCatalogSound(this.soundCatalog, moduleState?.timbreId);
      const drumZeroReleaseMasks = drumSound
        ? encodeDrumZeroReleaseNotes(moduleState?.settings.drumZeroReleaseNotes ??
            drumSound.moduleSettings?.modules1To6.drumZeroReleaseNotes)
        : [0, 0, 0, 0] as const;
      configurationTasks.push(hookKeysNative.configureModule({
        moduleIndex,
        enabled: Boolean(moduleState?.enabled
          && (this.soloedModuleNumber === null || this.soloedModuleNumber === moduleIndex + 1)
          && (moduleIndex === 6 || moduleIndex === 7 ||
          (isTimbreModuleNumber(moduleIndex + 1) && hasVocoder(moduleState.settings)) ||
          (moduleState.timbreId && moduleState.timbreId === this.nativeLoadedTimbres[moduleIndex]))),
        inputSlot: patternInputSlot ?? (selectedSlot >= 0 ? selectedSlot : ALL_MIDI_INPUTS),
        lowNote: moduleState?.lowNote ?? 0,
        highNote: moduleState?.highNote ?? 127,
        octave: moduleState?.octaveShift ?? 0,
        // Com o arpeggiator ligado, o controlador segura as notas-fonte. O
        // motor não repassa CC64 às vozes geradas, para não formar um acorde.
        sustain: moduleState?.sustainInputEnabled ?? true,
        modulation: moduleState?.modulationInputEnabled ?? true,
        pitchBend: moduleState?.pitchBendInputEnabled ?? true,
        gmDrumHiHatChoke: drumSound !== null,
        drumZeroReleaseMask0: drumZeroReleaseMasks[0],
        drumZeroReleaseMask1: drumZeroReleaseMasks[1],
        drumZeroReleaseMask2: drumZeroReleaseMasks[2],
        drumZeroReleaseMask3: drumZeroReleaseMasks[3],
        volumeDb: faderModeUsesPersistentVolumes(
          this.bankStates.get(this.activeBank)?.faderMode ?? 'default',
        )
          ? this.bankStates.get(this.activeBank)?.masterVolumes[moduleIndex] ?? 0
          : moduleState?.volumeDb ?? 0,
        polyphony: modulePolyphony(moduleState?.settings.polyphony, moduleIndex === 6, moduleIndex === 7),
        velocityCurve0: velocityCurve.points[0],
        velocityCurve1: velocityCurve.points[1],
        velocityCurve2: velocityCurve.points[2],
        velocityCurve3: velocityCurve.points[3],
        velocityCurve4: velocityCurve.points[4],
        noVelocitySensitivity: Boolean(noSens),
        mono,
        legato,
        outputChannelStart: nativeOutputRoute.start,
        outputChannelCount: nativeOutputRoute.count,
        outputDualMono: this.moduleOutputMono,
      }));
      // Pedal Noise, Release Noise, Felt e a curva/% do Amp (módulos 1 a 4, como no iPad). O Organ
      // (módulo 7), o Synth e todos os timbres também recebem o modo da mesma tecla.
      if (moduleState && (hasNoiseControls(moduleIndex + 1) || moduleIndex === 6 || moduleIndex === 7)) {
        const noise = hasNoiseControls(moduleIndex + 1)
          ? moduleNoiseEngineConfig(moduleState.settings, this.moduleNoiseAvailability(moduleIndex + 1))
          : { ...moduleNoiseEngineConfig({}, { pedal: false, release: false, felt: false }), rePedaling: false };
        configurationTasks.push(hookKeysNative.configureModuleNoise({
          moduleIndex, ...noise, sameKeyMode: this.moduleSameKeyMode(moduleIndex),
        }));
        if (moduleIndex < 4) {
          configurationTasks.push(hookKeysNative.configureModuleAmp({
            moduleIndex,
            depth: readAmpDepth(moduleState.settings),
            curve: [...readAmpCurve(moduleState.settings.ampCurve).points],
          }));
        }
      }
      // Pontos livres (User e Global) das curvas de velocity e do Amp, depois do Amp.
      configurationTasks.push(hookKeysNative.configureModuleVelocityInputs({
        moduleIndex,
        velocity: [...(velocityCurve.inputs ?? VELOCITY_INPUT_GRID)],
        amp: [...(moduleIndex < 4 && moduleState ? readAmpCurve(moduleState.settings.ampCurve).inputs ?? VELOCITY_INPUT_GRID : VELOCITY_INPUT_GRID)],
      }));
      if (moduleState) {
        const modulationMode = readModuleModulationMode(moduleState.settings);
        configurationTasks.push(hookKeysNative.configureModuleModulation({
          moduleIndex,
          // No Organ, Rotary usa a roda exclusivamente no processador Leslie.
          // O modo 4 bloqueia tanto o LFO interno quanto o CC1 do próprio SF2.
          mode: moduleIndex === 6 && modulationMode === 'rotary'
            ? 4 : moduleModulationEngineMode(modulationMode),
          rateHz: readModuleModulationRate(moduleState.settings),
          intensity: (isModuleModulationIntensityMode(modulationMode)
            ? readModuleModulationIntensity(moduleState.settings, modulationMode) : 100) / 100,
        }));
        const glideSource = moduleIndex === 7 && synthSettings
          ? synthSettings as unknown as Readonly<Record<string, unknown>>
          : moduleState.settings;
        const glideVelocity = readGlideVelocity(glideSource);
        // Organ e Bronze Synth não têm Limite Velocity; os módulos de timbre (1-6, 9 e 10) têm topo e piso.
        configurationTasks.push(hookKeysNative.configureVelocityLimits(moduleIndex === 6 || moduleIndex === 7
          ? { moduleIndex, ignoreAbove: 127, ceiling: 127,
              oscillator1Limit: 127, oscillator2Limit: 127, oscillator3Limit: 127, ignoreBelow: 0 }
          : { moduleIndex, ignoreAbove: readVelocityLimit(moduleState.settings.velocityLimit),
              ceiling: readVelocityLimit(moduleState.settings.velocityCeiling),
              oscillator1Limit: 127, oscillator2Limit: 127, oscillator3Limit: 127,
              ignoreBelow: readVelocityFloor(moduleState.settings) }));
        configurationTasks.push(hookKeysNative.configureGlide({
          moduleIndex,
          portamento: moduleIndex === 6 ? false : readGlideMode(glideSource) === 'portamento',
          velocityGateEnabled: moduleIndex === 6 ? false : glideVelocity.enabled,
          velocityGateInverted: moduleIndex === 6 ? false : glideVelocity.inverted,
          velocityThreshold: moduleIndex === 6 ? 64 : glideVelocity.threshold,
        }));
        if (moduleIndex === 7 && synthSettings) {
          const catPatch = [...synthSettings.catPatch];
          if (synthSettings.glideSync) catPatch[30] = effectiveGlideMs(glideSource, this.metronome.getBpm()) / 1000;
          configurationTasks.push(hookKeysNative.configureSynth({
            catPatch, holdMs: synthSettings.holdMs, options: synthEngineOptions(synthSettings),
          }));
        } else {
          configurationTasks.push(hookKeysNative.configureModuleEnvelope({
            moduleIndex,
            attackMs: optionalBoundedNumber(moduleState.settings.attackMs, 0, 15_000),
            holdMs: optionalBoundedNumber(moduleState.settings.holdMs, 0, 15_000),
            decayMs: optionalBoundedNumber(moduleState.settings.decayMs, 0, 25_000),
            releaseMs: optionalBoundedNumber(moduleState.settings.releaseMs, 0, 25_000),
            glideMs: moduleIndex === 6 ? 0 : effectiveGlideMs(moduleState.settings, this.metronome.getBpm()),
            sustainDb: readModuleSustainDb(moduleState.settings),
          }));
        }
        // Tuner e Low Cut existem só nos módulos 1-4; o Trs vale para todos.
        configurationTasks.push(hookKeysNative.configureModulePitch({
          moduleIndex,
          tuning: hasNoiseControls(moduleIndex + 1) ? readModuleTuning(moduleState.settings) : 0,
          transpose: moduleState.transposeShift ?? 0,
          lowCutHz: hasNoiseControls(moduleIndex + 1) ? readModuleLowCutHz(moduleState.settings) : MODULE_LOW_CUT_OFF_HZ,
        }));
        if (moduleIndex === 6 && organSettings) {
          configurationTasks.push(hookKeysNative.configureOrgan({
            drawbars: organSettings.drawbars, lowerDrawbars: organSettings.lowerDrawbars,
            upperInput: organSettings.upperInput, lowerInput: organSettings.lowerInput,
          }));
        }
        // Todo módulo tem seu próprio Pulse (Trance Gate).
        {
          const gate = readTranceGateSettings(moduleState.settings.tranceGate);
          configurationTasks.push(hookKeysNative.configureTranceGate({
            moduleIndex, enabled: gate.enabled,
            steps: gate.steps.reduce((mask, enabled, index) => enabled ? mask | (1 << index) : mask, 0),
            length: gate.length, beatMultiplier: tranceGateStepBeats(gate, this.metronome.getBpm()),
            measureBeats: gate.sync
              ? this.metronome.getTimeSignatureNumerator() * 4 / this.metronome.getTimeSignatureDenominator()
              : 0,
            gate: gate.gate / 100, depth: gate.depth / 100, attackMs: gate.attackMs,
            releaseMs: gate.releaseMs, swing: gate.swing / 100,
          }));
        }
        const eqBands = readModuleEqBands(moduleState.settings.eqBands);
        const filterVelocity = readFilterVelocityCurve(moduleState.settings.filterVelocityCurve);
        const moduleCutoffHz = readModuleCutoffFrequency(moduleState.settings.cutoffHz);
        const cutoffFilterType = readCutoffFilterType(moduleState.settings.cutoffFilterType);
        const cutoffEnvelope = readModuleCutoffEnvelopeSettings(moduleState.settings.cutoffEnvelope);
        // Velocity do filtro desligado: todos os pontos em 127, o corte fica no Cutoff do Config.
        const cutoffVelocity: [number, number, number, number, number] = readFilterVelocityEnabled(moduleState.settings)
          ? filterVelocityEnginePoints(filterVelocity.points, readFilterVelocityCutoffHz(moduleState.settings), moduleCutoffHz)
          : [127, 127, 127, 127, 127];
        const eqEnabled = moduleState.settings.eqEnabled !== false;
        const compressor = readModuleCompressorSettings(moduleState.settings.compressor);
        const delay = readModuleDelaySettings(moduleState.settings.delay);
        const reverb = readModuleReverbSettings(moduleState.settings.reverb);
        const rotary = readModuleRotarySettings(moduleState.settings.rotary);
        const chorus = readModuleChorusSettings(moduleState.settings.chorus);
        const wah = readModuleWahSettings(moduleState.settings.wah);
        const phaser = readModulePhaserSettings(moduleState.settings.phaser);
        const amp = readModuleAmpSettings(moduleState.settings.amp);
        const loFi = readModuleLoFiSettings(moduleState.settings.lofi);
        // O Auto Fader mora dentro dos ajustes do arpeggiator.
        const autoFader = readModuleAutoFaderSettings(moduleState.settings.arpeggiator);
        configurationTasks.push(hookKeysNative.configureModuleEffects({
          moduleIndex,
          cutoffHz: moduleIndex === 6 ? 20_000 : moduleCutoffHz,
          cutoffVelocity0: moduleIndex === 6 ? 127 : cutoffVelocity[0],
          cutoffVelocity1: moduleIndex === 6 ? 127 : cutoffVelocity[1],
          cutoffVelocity2: moduleIndex === 6 ? 127 : cutoffVelocity[2],
          cutoffVelocity3: moduleIndex === 6 ? 127 : cutoffVelocity[3],
          cutoffVelocity4: moduleIndex === 6 ? 127 : cutoffVelocity[4],
          cutoffFilterType: moduleIndex === 6 ? 0 : CUTOFF_FILTER_TYPES.indexOf(cutoffFilterType),
          cutoffEnvelopeEnabled: moduleIndex === 6 ? false : cutoffEnvelope.enabled,
          cutoffEnvelopeAttackMs: cutoffEnvelope.attackMs,
          cutoffEnvelopeDecayMs: cutoffEnvelope.decayMs,
          cutoffEnvelopeSustain: cutoffEnvelope.sustain / 100,
          cutoffEnvelopeReleaseMs: cutoffEnvelope.releaseMs,
          cutoffEnvelopeDepthOctaves: cutoffEnvelope.depthOctaves,
          eqTypes: eqBands.map(({ type }) => !eqEnabled ? 2 : type === 'low-cut' ? 0
            : type === 'low-shelf' ? 1 : type === 'high-shelf' ? 3 : type === 'high-cut' ? 4 : 2),
          eqFrequencies: eqBands.map(({ frequency }) => frequency),
          eqGains: eqBands.map(({ gain }) => eqEnabled ? gain : 0),
          eqQualities: eqBands.map(({ q }) => q),
          eqCutStages: eqBands.map(({ cutSlope }) => cutSlope),
          compressorThresholdDb: compressor.thresholdDb,
          compressorRatio: compressor.ratio,
          compressorAttackMs: compressor.attackMs,
          compressorReleaseMs: compressor.releaseMs,
          compressorGainDb: compressor.gainDb,
          compressorMix: moduleIndex !== 6 && compressor.enabled ? compressor.mix / 100 : 0,
          delaySync: delay.sync,
          delayMs: delay.milliseconds,
          delayBeatMultiplier: delayDivisionMultiplier(delay.division),
          delayFeedback: delay.feedback / 100,
          delayMix: delay.enabled ? delay.mix / 100 : 0,
          reverbDecay: readReverbSpaceDecay(moduleState.settings) / 100,
          reverbDampen: reverb.dampen / 100,
          reverbMod: reverb.mod / 100,
          reverbLowCut: reverb.lowCutHz,
          reverbSize: reverb.size / 100,
          reverbMix: reverb.enabled ? readReverbSpaceMix(moduleState.settings) / 100 : 0,
          reverbImpulse: REVERB_SPACES[readReverbSpace(moduleState.settings.reverbSpace)].impulse,
          // O Swift não tem ON no Bronze B3: o Leslie do Organ está sempre ligado.
          rotaryEnabled: moduleIndex === 6,
          rotarySpeed: rotary.speed === 'brake' ? 0 : rotary.speed === 'fast' ? 2 : 1,
          rotarySlowHz: rotary.slowHz,
          rotaryFastHz: rotary.fastHz,
          rotaryRampSeconds: rotary.rampSeconds,
          rotaryDepth: rotary.depth / 100,
          rotaryMix: rotary.mix / 100,
          rotaryModulationEnabled: moduleIndex === 6
            && readModuleModulationMode(moduleState.settings) === 'rotary',
          rotaryCabinetEnabled: moduleIndex === 6 && rotary.cabinetEnabled,
          chorusEnabled: chorus.enabled,
          chorusRateHz: chorus.rateHz,
          chorusDepth: chorus.depth / 100,
          chorusMix: chorus.mix / 100,
          wahEnabled: wah.enabled,
          wahRateHz: wah.rateHz,
          wahDepth: wah.depth / 100,
          wahResonance: wah.resonance / 100,
          wahEnvelope: wah.envelope / 100,
          wahMix: wah.mix / 100,
          phaserEnabled: phaser.enabled,
          phaserRateHz: phaser.rateHz,
          phaserDepth: phaser.depth / 100,
          phaserFeedback: phaser.feedback / 100,
          phaserMix: phaser.mix / 100,
          ampEnabled: amp.enabled,
          ampDrive: amp.drive / 100,
          ampTone: amp.tone / 100,
          ampLevelDb: amp.levelDb,
          ampMix: amp.mix / 100,
          // A ponte nativa ainda usa os nomes históricos para manter o ABI das
          // três plataformas. Eles transportam Amount, Rate e não têm Mix.
          loFiEnabled: moduleIndex !== 6 && loFi.enabled,
          loFiBitDepth: loFi.amountSemitones,
          loFiSampleRateHz: loFi.rateHz,
          loFiMix: 1,
          loFiVinylEnabled: loFi.vinylEnabled,
          loFiNoise: loFi.noiseDb,
          // O Auto Fader é parte do Arpeggiator: a preferência continua salva,
          // mas o DSP só roda enquanto o Arpeggiator deste módulo estiver ON.
          autoFaderEnabled: arpeggiatorSettings.enabled && autoFader.enabled,
          // A volta completa segue o compasso global escolhido no metrônomo.
          autoFaderBeats: autoFaderCycleBeats(
            this.metronome.getTimeSignatureNumerator(),
            this.metronome.getTimeSignatureDenominator(),
            autoFader.division,
          ),
          autoFaderDepthDb: autoFader.depthDb,
          // Bronze B3 não tem o Gain interno: sempre 0 dB, mesmo de sessões antigas.
          inputGainDb: moduleIndex === 6 ? 0 : readModuleGainDb(moduleState.settings),
          // O limiter -0.1 dBFS do Gain fica sempre ligado em todos os módulos,
          // menos no Órgão, que trabalha com sinal quente antes do fader.
          gainLimiterEnabled: moduleIndex !== 6,
        }));
      }
    }
    const masterRoute = parseAudioBusRoute(this.audioRouting.timbres);
    const padRoute = parseAudioBusRoute(this.audioRouting.pads);
    configurationTasks.push(
      hookKeysNative.setTempo(this.metronome.getBpm()),
      hookKeysNative.setOutputGain(
        this.outputLevels.master, this.outputEnabled.master,
        masterRoute.start, masterRoute.count,
      ),
      this.applyMetronomeOutput(),
      hookKeysNative.configurePadOutput(
        padRoute.start, padRoute.count, this.outputLevels.pads,
        this.outputEnabled.pads, this.padLowCutHz, this.padHighCutHz,
      ),
      this.applyNativeMusicOutput(),
      hookKeysNative.setCompatibilityMode(this.compatibilityMode === 1 || this.compatibilityMode === 2),
      hookKeysNative.setSeamlessPresetSwitching(this.seamlessPresetSwitching),
      this.metronome.syncNativeState(),
    );
    // Synth, master, metrônomo, módulos e efeitos pertencem ao mesmo lote.
    // Só depois desse lote os SF2 são entregues e o motor aceita notas.
    await Promise.all(configurationTasks);
    // Na troca de preset os Vocoders entram junto com a camada nova, depois do commit.
    if (!this.nativePresetTransitionInFlight) await this.syncVocoders();
  }

  private nativeBankSignature = '';
  private nativeBankQueue: Promise<void> = Promise.resolve();

  private async readTimbreFile(id: string): Promise<Blob | null> {
    return id.startsWith('user:')
      ? await this.soundLibrary.getUserFile(id.slice(5))
      : (await this.soundLibrary.getFixed(id.replace(/^fixed:/, '')))?.file ?? null;
  }

  private prepareNativeBank(): void {
    if (!hookKeysNative.isAvailable()) return;
    const presets = this.bankStates.get(this.activeBank)?.presets ?? [];
    const ids = this.seamlessPresetSwitching ? [...new Set(presets.flatMap(preset =>
      preset.modules.filter((_, index) => hasNoiseControls(index + 1)).flatMap(module => module.timbreId ? [module.timbreId] : [])))].sort() : [];
    const organ = !this.liteMode && this.seamlessPresetSwitching && presets.some(preset => preset.modules[6]?.enabled);
    const signature = JSON.stringify([this.storageOwner, this.activeBank, this.seamlessPresetSwitching, ids, organ]);
    if (signature === this.nativeBankSignature) return;
    this.nativeBankSignature = signature;
    const cancelled = () => !this.mounted || signature !== this.nativeBankSignature;
    this.nativeBankQueue = this.nativeBankQueue.then(async () => {
      if (cancelled()) return;
      const byKey = new Map<string, string>();
      for (const id of ids) {
        if (cancelled()) return;
        const fixed = id.startsWith('user:') ? null : await this.soundLibrary.getFixed(id.replace(/^fixed:/, ''));
        if (fixed?.nativeAssetKey) {
          byKey.set(fixed.nativeAssetKey, id);
          continue;
        }
        const file = fixed?.file ?? (id.startsWith('user:') ? await this.soundLibrary.getUserFile(id.slice(5)) : null);
        if (file) byKey.set(await hookKeysNative.soundFontAssetKey(file,
          this.storageOwner.toLowerCase() + ':' + id), id);
      }
      if (cancelled()) return;
      const keys = [...byKey.keys()];
      const missing = await hookKeysNative.setPresetBankAssets(keys, organ);
      for (const key of missing) {
        if (cancelled()) return;
        const file = await this.readTimbreFile(byKey.get(key)!);
        if (!file || cancelled()) continue;
        await hookKeysNative.storeBankSound(file, key, cancelled);
        if (!cancelled()) await hookKeysNative.setPresetBankAssets(keys, organ);
      }
    }).catch(() => { if (!cancelled()) this.nativeBankSignature = ''; });
  }

  /** A downloaded library sound this device may not play now (the library is locked). */
  private isLockedTimbre(timbreId: string): boolean {
    if (timbreId.startsWith('user:') || this.libraryUnlock.unlocked) return false;
    const id = timbreId.replace(/^fixed:/, '');
    return !this.availableOfficialSounds.some(sound => sound.id === id);
  }

  /** CAM: a tela toda vira a câmera, com o teclado e o display de acordes por cima (como no iPad e no Mac). */
  /** CAM no transporte, depois do tempo da música (o REC entra entre os dois quando a biblioteca é desbloqueada).
   * Aparece sempre; sem a biblioteca desbloqueada a câmera abre sem o REC. */
  private mountCameraButton(): void {
    const play = this.root.querySelector<HTMLElement>('.track-transport [data-transport-action="play-stop"]');
    const transport = play?.closest<HTMLElement>('.track-transport');
    if (!play || !transport || transport.querySelector('.track-transport__cam')) return;
    const camera = document.createElement('button');
    camera.type = 'button';
    camera.className = 'track-transport__cam';
    camera.dataset.cameraAction = 'open';
    camera.textContent = 'CAM';
    camera.setAttribute('aria-label', 'Abrir câmera');
    camera.addEventListener('click', () => this.openCamera());
    const after = transport.querySelector('.track-transport__rec') ?? transport.querySelector('[data-transport-remaining]') ?? play;
    after.insertAdjacentElement('afterend', camera);
    transport.classList.add('has-cam');
  }

  private openCamera(): void {
    if (this.cameraStage?.isOpen || this.recordingController?.recording) return;
    const container = this.root.querySelector<HTMLElement>('.player-screen') ?? this.root;
    const stage: CameraStage = new CameraStage({
      container,
      keyboardStyle: this.keyboardStyle,
      phone: this.cellularLayout,
      onNote: this.screenKeyboardNote,
      heldMidiNotes: () => [],
      chordText: () => this.chordText(),
      recordSources: () => recordSources(),
      canRecord: () => recordingAvailable(this.libraryUnlock.unlocked),
      audioRecordingBusy: () => this.recordingController?.recording ?? false,
      setStatus: (message) => this.setStatus(message),
      onClose: () => { if (this.cameraStage === stage) this.cameraStage = null; },
      keyboardHeight: () => this.playerKeyboardHeight(),
      setRotation: (mode) => this.setCameraRotation(mode),
    });
    this.cameraStage = stage;
    void stage.open();
  }

  /** Altura das teclas do teclado do player: a do teclado aberto ou a da grade de presets que ele ocupa. */
  private playerKeyboardHeight(): number | null {
    const panel = this.root.querySelector<HTMLElement>('[data-player-bottom-panel]');
    for (const selector of ['.performance-keyboard', '.player-presets__grid']) {
      const height = panel?.querySelector<HTMLElement>(selector)?.getBoundingClientRect().height ?? 0;
      if (height > 0) return height;
    }
    return null;
  }

  /** Android: com a câmera a tela gira também para a vertical; gravando, trava; ao fechar, volta à paisagem. */
  private setCameraRotation(mode: 'free' | 'locked' | 'landscape' | 'portrait'): boolean {
    if (document.documentElement.dataset.platform !== 'android') return false;
    setOrientationOverride(mode === 'landscape' ? null : mode);
    void hookKeysNative.lockOrientation(mode);
    return true;
  }

  /** REC só com a biblioteca desbloqueada: aparece ao desbloquear e some ao bloquear. */
  private syncRecordingAvailability(): void {
    const available = recordingAvailable(this.libraryUnlock.unlocked);
    if (available && !this.recordingController) {
      this.recordingController = new RecordingController(this.root, this.trackLibrary,
        () => this.refreshTrackPanels(), (message) => this.setStatus(message));
      this.recordingController.mount();
      void this.trackLibrary.ensureMyRecord().then(() => this.refreshTrackPanels()).catch(() => {});
    } else if (available) {
      this.recordingController?.mount();
    } else if (this.recordingController) {
      // destroy() ainda para e salva uma gravação em andamento.
      this.recordingController.destroy();
      this.recordingController = null;
    }
  }

  /** Reloads module sounds after the library was locked or unlocked on this device. */
  private refreshLibraryAccess(): void {
    this.soundfontSelectionRevision += 1;
    // Playlist Loops: cadeados nos loops quando a biblioteca está bloqueada.
    this.tracksPanelController?.refreshLockState();
    this.splitTracksController?.refreshLockState();
    this.syncRecordingAvailability();
    // Bronze Drummer só toca com a biblioteca desbloqueada.
    this.drummer?.sync();
    this.scheduleNativeEngineSync();
  }

  private async verifyLibraryAccess(): Promise<void> {
    const message = await this.libraryUnlock.verify();
    if (!message || !this.mounted) return;
    this.refreshLibraryAccess();
    this.libraryBlockedMessage = message;
    if (this.modal) this.openChildModal('library-blocked', null, this.modalTrigger ?? this.root);
    else this.openModal('library-blocked', null, this.root);
  }

  private async syncNativeSoundfonts(revision = this.soundfontSelectionRevision): Promise<void> {
    const preset = this.getActivePresetState();
    const sourceByTimbre = new Map<string, number>();
    for (let index = 0; index < this.nativeLoadedTimbres.length - 1; index += 1) {
      const loaded = this.nativeLoadedTimbres[index];
      if (loaded && !sourceByTimbre.has(loaded)) sourceByTimbre.set(loaded, index);
    }
    for (const moduleIndex of moduleIndices) {
      if (!this.mounted || revision !== this.soundfontSelectionRevision) return;
      if (moduleIndex === 7) continue;
      // A library sound of a blocked library stays in the preset but is not loaded.
      const presetTimbre = preset?.modules[moduleIndex]?.timbreId ?? null;
      const timbreId = presetTimbre && this.isLockedTimbre(presetTimbre) ? null : presetTimbre;
      if (!timbreId) {
        if (this.nativeLoadedTimbres[moduleIndex]) {
          await hookKeysNative.unloadSoundFont(moduleIndex).catch(() => undefined);
          this.nativeLoadedTimbres[moduleIndex] = null;
        }
        continue;
      }
      if (timbreId === this.nativeLoadedTimbres[moduleIndex]) {
        if (!sourceByTimbre.has(timbreId)) sourceByTimbre.set(timbreId, moduleIndex);
        continue;
      }
      const sharedSource = sourceByTimbre.get(timbreId);
      if (sharedSource !== undefined && sharedSource !== moduleIndex &&
          this.nativeLoadedTimbres[sharedSource] === timbreId) {
        try {
          await hookKeysNative.cloneSoundFont(sharedSource, moduleIndex);
          this.nativeLoadedTimbres[moduleIndex] = timbreId;
          continue;
        } catch {
          // An older/native bridge may not support the optimized copy yet.
          // Fall through to a complete upload so sound is never lost.
        }
      }
      const fixed = timbreId.startsWith('user:') ? null
        : await this.soundLibrary.getFixed(timbreId.replace(/^fixed:/, ''));
      try {
        if (fixed?.nativeAssetKey) {
          await hookKeysNative.loadCatalogSound(moduleIndex, fixed.nativeAssetKey,
            () => !this.mounted || revision !== this.soundfontSelectionRevision);
          this.nativeLoadedTimbres[moduleIndex] = timbreId;
          sourceByTimbre.set(timbreId, moduleIndex);
          continue;
        }
        const blob = fixed?.file ?? (timbreId.startsWith('user:')
          ? await this.soundLibrary.getUserFile(timbreId.slice(5)) : null);
        if (!blob) continue;
        await hookKeysNative.loadSoundFont(moduleIndex, blob,
          () => !this.mounted || revision !== this.soundfontSelectionRevision,
          (progress) => {
            const loadingProgress = this.modal?.querySelector<HTMLElement>('[data-sound-loading-progress]');
            if (loadingProgress && this.currentModalModuleNumber === moduleIndex + 1) {
              loadingProgress.textContent = progress >= 99
                ? 'Preparando o timbre no motor…'
                : `Carregando timbre: ${progress}%`;
            }
            const button = this.modal?.querySelector<HTMLButtonElement>('[data-user-soundfont-id][aria-current="true"]');
            if (button && this.currentModalModuleNumber === moduleIndex + 1) {
              button.setAttribute('aria-label', `Carregando timbre: ${progress}%`);
              const message = this.modal?.querySelector<HTMLElement>('[data-user-sf2-load-status]');
              if (message) message.textContent = progress >= 99
                ? 'Preparando o timbre no motor…'
                : `Carregando timbre: ${progress}%`;
            }
          }, `${this.storageOwner.toLowerCase()}:${timbreId}`);
        this.nativeLoadedTimbres[moduleIndex] = timbreId;
        if (!sourceByTimbre.has(timbreId)) sourceByTimbre.set(timbreId, moduleIndex);
      } catch {
        if (revision !== this.soundfontSelectionRevision || !this.mounted) return;
        this.setStatus(`Não foi possível carregar o timbre do módulo ${moduleDisplayName(moduleIndex + 1)}.`);
      }
    }
  }

  private createSavedPlayerState(): object {
    const savedBanks = Object.fromEntries(BANK_IDS.map((bankId) => {
      const bank = this.bankStates.get(bankId);
      if (!bank) return [bankId, null];
      const savedBank = JSON.parse(JSON.stringify(bank)) as BankState;
      for (const preset of savedBank.presets) {
        const organ = preset.modules[6];
        if (!organ) continue;
        // A configuração do Organ é gravada uma vez em organModuleSettings.
        // O restante do estado do módulo ainda pertence a este preset.
        organ.settings = {};
      }
      return [bankId, savedBank];
    }));
    return {
      version: 1,
      velocityCurveDefault: 'soft-v2',
      fixedModuleVelocityDefault: 'v2',
      filterVelocityDefault: 'fixed-v1',
      moduleGlideDefault: 'ms-v1',
      modulationRateDefault: '6.85',
      organTranceGateDefault: 'off-v1',
      organModulationDefault: 'rotary-r-tg-v1',
      moduleReverbDefault: 'room-v1',
      activeBank: this.activeBank,
      activePadBank: this.activePadBank,
      padLowCutHz: this.padLowCutHz,
      padHighCutHz: this.padHighCutHz,
      activeEffectBank: this.activeEffectBank,
      bufferSize: this.bufferSize,
      bufferSizeDefault: 'safe-256',
      sampleRate: this.sampleRate,
      compatibilityMode: this.compatibilityMode === 1,
      presetCompatibilityMode: this.compatibilityMode,
      seamlessPresetSwitching: this.seamlessPresetSwitching,
      liteMode: this.liteMode,
      bottomView: this.bottomView,
      keyboardMidiSlot: this.keyboardMidiSlot,
      keyboardStyle: this.keyboardStyle,
      globalOctaveShift: this.globalOctaveShift,
      globalTransposeSemitones: this.globalTransposeSemitones,
      moduleOutputMono: this.moduleOutputMono,
      ...(this.globalVelocityCurve ? { globalVelocityCurve: {
        points: [...this.globalVelocityCurve.curve],
        inputs: [...(this.globalVelocityCurve.inputs ?? VELOCITY_INPUT_GRID)],
      } } : {}),
      midiInputIds: [...this.selectedMidiInputIds],
      audioDeviceId: this.selectedAudioDeviceId,
      audioRouting: { ...this.audioRouting },
      outputLevels: { ...this.outputLevels },
      outputEnabled: { ...this.outputEnabled },
      loopClickEnabled: this.loopClickEnabled,
      tracksActivePlaylistId: this.tracksActivePlaylistId,
      tracksSelectedId: this.trackTransport?.getSnapshot().selectedTrackId ?? null,
      tracksAutoEnabled: this.tracksAutoEnabled,
      tracksLoopEnabled: this.tracksLoopEnabled,
      metronome: {
        accentEnabled: this.metronome.isAccentEnabled(),
        bpm: this.metronome.getBpm(),
        clickSound: this.metronome.getClickSound(),
        doubleTimeEnabled: this.metronome.isDoubleTimeEnabled(),
        timeSignatureDenominator: this.metronome.getTimeSignatureDenominator(),
        timeSignatureNumerator: this.metronome.getTimeSignatureNumerator(),
        volume: this.metronome.getVolume(),
      },
      ccMappings: Object.fromEntries(this.ccMappings),
      ...(this.appleSettings && { appleSettings: this.appleSettings }),
      ...(this.appleMidi && { appleMidi: this.appleMidi }),
      ccMappingOptions: Object.fromEntries(this.ccMappingOptions),
      ccMappingSources: Object.fromEntries(this.ccMappingSources),
      padBankSelections: Object.fromEntries(this.padBankSelections),
      effectBankNames: Object.fromEntries(this.effectBankNames),
      effectPads: Object.fromEntries(
        EFFECT_BANK_IDS.map((bank) => [bank, (this.effectPadStates.get(bank) ?? []).map((effect) => ({
          colorIndex: effect.colorIndex,
          gateRelease: effect.gateRelease,
          name: effect.name,
          triggerMode: effect.triggerMode,
          volumeDb: effect.volumeDb,
        }))]),
      ),
      organModuleSettings: cloneSettings(this.organGlobalSettings),
      banks: savedBanks,
      seenSoundIds: [...this.seenSoundIds],
      moduleFavorites: JSON.parse(JSON.stringify(this.moduleFavorites)),
      presetFavorites: JSON.parse(JSON.stringify(this.presetFavorites)),
      libraryLayout: this.libraryLayout,
      ...cameraPreferences(),
      ...(!this.drummer && this.appleDrummer && { appleDrummer: this.appleDrummer }),
    };
  }

  private linkOrganSettingsToGlobal(): void {
    for (const bank of this.bankStates.values()) {
      for (const preset of bank.presets) {
        const organ = preset.modules[6];
        if (!organ) continue;
        organ.settings = this.organGlobalSettings;
      }
    }
  }

  private applySavedPlayerState(value: unknown): void {
    if (!isRecord(value) || value.version !== 1) return;
    this.appleSettings = isRecord(value.appleSettings) ? value.appleSettings : undefined;
    this.appleMidi = isRecord(value.appleMidi) ? value.appleMidi : undefined;
    const migrateLegacyVelocityDefault = value.velocityCurveDefault !== 'soft-v2';
    const migrateFixedModuleVelocity = value.fixedModuleVelocityDefault !== 'v1'
      && value.fixedModuleVelocityDefault !== 'v2';
    const migrateSynthFixedVelocity = value.fixedModuleVelocityDefault !== 'v2';
    const migrateLegacyFilterVelocity = value.filterVelocityDefault !== 'fixed-v1';
    const migrateModuleGlidePower = value.moduleGlideDefault !== 'ms-v1';
    const migrateModulationRate = value.modulationRateDefault !== '6.85';
    const migrateOrganTranceGate = value.organTranceGateDefault !== 'off-v1';
    const migrateOrganModulation = value.organModulationDefault !== 'rotary-r-tg-v1';
    const migrateModuleReverbRoom = value.moduleReverbDefault !== 'room-v1';
    const savedSeenSoundIds = Array.isArray(value.seenSoundIds) ? value.seenSoundIds : [];
    this.seenSoundIds = new Set(savedSeenSoundIds.filter((id): id is string => typeof id === 'string'));
    this.moduleFavorites = readModuleFavorites(value.moduleFavorites, createBankState().presets[0]?.modules[0]);
    this.presetFavorites = readPresetFavorites(value.presetFavorites);
    this.libraryLayout = value.libraryLayout === 'bands' ? 'bands' : 'split';
    restoreCameraPreferences(value.cameraQuality, value.cameraFilter, value.cameraMic, value.cameraMicInput, value.cameraLayout);
    // Bronze Drummer só existe na Apple: o que veio de lá fica guardado e volta no próximo backup.
    this.appleDrummer = isRecord(value.appleDrummer) ? value.appleDrummer : undefined;
    const savedMidiInputIds = Array.isArray(value.midiInputIds) ? value.midiInputIds : [];
    this.selectedMidiInputIds = Array.from({ length: 3 }, (_, index) => {
      const deviceId = savedMidiInputIds[index];
      return typeof deviceId === 'string' && deviceId.length > 0 ? deviceId.slice(0, 300) : null;
    });
    const savedBufferSize = Number(value.bufferSize);
    if (isBufferSize(savedBufferSize)) {
      // Estados gravados antes desta versao guardaram o padrao antigo de 128
      // quadros mesmo para quem nunca abriu a tela de audio. Sobe uma unica
      // vez; quem escolher 64 ou 128 depois disso mantem a escolha.
      this.bufferSize = value.bufferSizeDefault === 'safe-256'
        ? savedBufferSize
        : (Math.max(savedBufferSize, DEFAULT_BUFFER_SIZE) as BufferSize);
    }
    const savedSampleRate = Number(value.sampleRate);
    if (isSampleRate(savedSampleRate)) this.sampleRate = savedSampleRate;
    this.selectedAudioDeviceId = asString(value.audioDeviceId).slice(0, 500);
    const savedAudioRouting = isRecord(value.audioRouting) ? value.audioRouting : {};
    this.audioRouting = {
      music: isAudioBusRoute(savedAudioRouting.music) ? savedAudioRouting.music : 'stereo:0',
      timbres: isAudioBusRoute(savedAudioRouting.timbres) ? savedAudioRouting.timbres : 'stereo:0',
      pads: isAudioBusRoute(savedAudioRouting.pads) ? savedAudioRouting.pads : 'stereo:0',
      effects: isAudioBusRoute(savedAudioRouting.effects) ? savedAudioRouting.effects : 'stereo:0',
      metronome: isAudioBusRoute(savedAudioRouting.metronome) ? savedAudioRouting.metronome : 'stereo:0',
    };
    if (!hookKeysNative.tracksAvailable()) void this.applyNativeMusicOutput();
    if (value.presetCompatibilityMode === 0 || value.presetCompatibilityMode === 1 || value.presetCompatibilityMode === 2
        || value.presetCompatibilityMode === 3) {
      this.compatibilityMode = value.presetCompatibilityMode;
    } else {
      this.compatibilityMode = value.compatibilityMode === true ? 1 : 0;
    }
    this.liteMode = value.liteMode === true;
    this.seamlessPresetSwitching = value.seamlessPresetSwitching === true;
    this.applyLiteMode();
    this.bottomView = value.bottomView === 'keyboard' ? 'keyboard' : 'presets';
    const savedKeyboardMidiSlot = Number(value.keyboardMidiSlot);
    this.keyboardMidiSlot = savedKeyboardMidiSlot === 2 || savedKeyboardMidiSlot === 3 ? savedKeyboardMidiSlot : 1;
    const savedKeyboardStyle = asString(value.keyboardStyle);
    // Desktop sem escolha de estilo (igual ao Mac): sempre o teclado padrão.
    this.keyboardStyle = mobilePlayer ? 'black' : this.desktopRuntime ? 'standard' :
      savedKeyboardStyle === 'black' || savedKeyboardStyle === 'hook' ? savedKeyboardStyle : 'standard';
    this.globalOctaveShift = boundedNumber(value.globalOctaveShift, -3, 3, 0);
    this.globalTransposeSemitones = boundedNumber(value.globalTransposeSemitones, -24, 24, 0);
    this.moduleOutputMono = value.moduleOutputMono === true;
    this.globalVelocityCurve = readGlobalVelocityCurve(value.globalVelocityCurve);
    this.padLowCutHz = boundedNumber(value.padLowCutHz, 20, 20_000, 20);
    this.padHighCutHz = boundedNumber(
      value.padHighCutHz ?? value.padCutoffHz, 20, 20_000, 20_000,
    );
    this.renderGlobalOctaveButtons();
    this.renderGlobalTransposeButtons();
    this.renderModuleOutputModeButton();
    this.performanceKeyboard?.setStyle(this.keyboardStyle);
    const savedOutputLevels = isRecord(value.outputLevels) ? value.outputLevels : {};
    this.outputLevels = {
      music: boundedNumber(savedOutputLevels.music, OUTPUT_MIN_DB, MAX_OUTPUT_DB, DEFAULT_OUTPUT_LEVELS.music),
      pads: boundedNumber(savedOutputLevels.pads, OUTPUT_MIN_DB, MAX_OUTPUT_DB, DEFAULT_OUTPUT_LEVELS.pads),
      effects: boundedNumber(savedOutputLevels.effects, OUTPUT_MIN_DB, MAX_OUTPUT_DB, DEFAULT_OUTPUT_LEVELS.effects),
      master: boundedNumber(savedOutputLevels.master, OUTPUT_MIN_DB, MAX_OUTPUT_DB, DEFAULT_OUTPUT_LEVELS.master),
    };
    const savedOutputEnabled = isRecord(value.outputEnabled) ? value.outputEnabled : {};
    this.outputEnabled = {
      music: typeof savedOutputEnabled.music === 'boolean' ? savedOutputEnabled.music : true,
      pads: typeof savedOutputEnabled.pads === 'boolean' ? savedOutputEnabled.pads : true,
      effects: typeof savedOutputEnabled.effects === 'boolean' ? savedOutputEnabled.effects : true,
      master: typeof savedOutputEnabled.master === 'boolean' ? savedOutputEnabled.master : true,
    };
    this.loopClickEnabled = value.loopClickEnabled !== false;
    this.trackTransport?.setLoopClickEnabled(this.loopClickEnabled);
    this.tracksActivePlaylistId = typeof value.tracksActivePlaylistId === 'string' ? value.tracksActivePlaylistId : null;
    this.tracksAutoEnabled = value.tracksAutoEnabled === true;
    this.tracksLoopEnabled = value.tracksLoopEnabled === true;
    this.trackTransport?.setLoopEnabled(this.tracksLoopEnabled);
    const savedMetronome = isRecord(value.metronome) ? value.metronome : {};
    const savedClickSound = Number(savedMetronome.clickSound);
    this.metronome.applySavedSettings(
      boundedNumber(savedMetronome.bpm, 60, 600, 120),
      boundedNumber(savedMetronome.volume, 0, 1, 1),
      (savedClickSound === 2 || savedClickSound === 3 || savedClickSound === 4 || savedClickSound === 5
        ? savedClickSound : 1) as MetronomeClickSound,
      savedMetronome.accentEnabled === true,
      savedMetronome.doubleTimeEnabled === true,
      boundedNumber(savedMetronome.timeSignatureNumerator, 1, 16, 4),
      boundedNumber(savedMetronome.timeSignatureDenominator, 1, 16, 4),
    );
    this.ccMappings.clear();
    this.ccMappingOptions.clear();
    this.ccMappingSources.clear();
    const savedCcMappings = isRecord(value.ccMappings) ? value.ccMappings : {};
    for (const [targetKey, controllerValue] of Object.entries(savedCcMappings)) {
      const controller = Number(controllerValue);
      if (isCcMappingKey(targetKey) && Number.isInteger(controller) && controller >= 0 && controller <= 127) {
        this.ccMappings.set(targetKey, controller);
      }
    }
    const savedCcMappingOptions = isRecord(value.ccMappingOptions) ? value.ccMappingOptions : {};
    for (const [targetKey, optionsValue] of Object.entries(savedCcMappingOptions)) {
      if (!this.ccMappings.has(targetKey) || !isCcMappingKey(targetKey)) continue;
      this.ccMappingOptions.set(targetKey, normalizeCcMappingOptions(optionsValue));
    }
    // Estados anteriores deixavam o mesmo CC em vários controles. O Learn mais
    // recente é o último gravado, então ele fica e os antigos saem.
    const savedSources = isRecord(value.ccMappingSources) ? value.ccMappingSources : {};
    for (const [key, source] of Object.entries(savedSources)) {
      if (!this.ccMappings.has(key) || !isRecord(source)) continue;
      const channel = source.channel;
      if (typeof channel === 'number' && Number.isInteger(channel) && channel >= 1 && channel <= 16 &&
          (source.device === null || typeof source.device === 'string')) {
        const bankByte = (raw: unknown) => (typeof raw === 'number' && Number.isInteger(raw) && raw >= 0 && raw <= 127 ? raw : undefined);
        const bankMSB = bankByte(source.bankMSB);
        this.ccMappingSources.set(key, bankMSB === undefined
          ? { channel, device: source.device }
          : { channel, device: source.device, bankMSB, bankLSB: bankByte(source.bankLSB) ?? 0 });
      }
    }
    const mappedTargets = new Map<string, string[]>();
    for (const [targetKey, controller] of this.ccMappings) {
      const scopedController = `${ccMappingConflictScope(targetKey)}:${controller}`;
      const retained: string[] = [];
      for (const earlier of mappedTargets.get(scopedController) ?? []) {
        if (matchingCcSources(this.ccMappingSources.get(earlier), this.ccMappingSources.get(targetKey))) {
          this.ccMappings.delete(earlier);
          this.ccMappingOptions.delete(earlier);
          this.ccMappingSources.delete(earlier);
        } else {
          retained.push(earlier);
        }
      }
      retained.push(targetKey);
      mappedTargets.set(scopedController, retained);
    }
    this.renderOutputLevels();
    this.renderBottomView();
    this.applyMusicOutput();
    this.applySelectedMidiInputs();
    if (this.isBankId(asString(value.activeBank))) this.activeBank = asString(value.activeBank) as BankId;
    if (this.isPadBankId(asString(value.activePadBank))) {
      this.activePadBank = asString(value.activePadBank) as PadBankId;
    }
    if (this.isEffectBankId(asString(value.activeEffectBank))) {
      this.activeEffectBank = asString(value.activeEffectBank) as EffectBankId;
    }
    const savedEffectBankNames = isRecord(value.effectBankNames) ? value.effectBankNames : {};
    for (const effectBank of EFFECT_BANK_IDS) {
      if (effectBank === '1') {
        this.effectBankNames.set(effectBank, 'Church');
        continue;
      }
      const name = typeof savedEffectBankNames[effectBank] === 'string'
        ? savedEffectBankNames[effectBank].trim().slice(0, 12)
        : '';
      this.effectBankNames.set(effectBank, name || `FX ${effectBank}`);
    }

    const savedSelections = isRecord(value.padBankSelections) ? value.padBankSelections : {};
    let restoredPadSelection = false;
    const padRestorationOrder = [
      this.activePadBank,
      ...PAD_BANK_IDS.filter((padBank) => padBank !== this.activePadBank),
    ];
    for (const padBank of padRestorationOrder) {
      const selection = savedSelections[padBank];
      const canRestore = !restoredPadSelection
        && typeof selection === 'string' && selection.length <= 12;
      this.padBankSelections.set(
        padBank,
        canRestore ? selection : null,
      );
      if (canRestore) restoredPadSelection = true;
    }

    const savedEffectPads = isRecord(value.effectPads) ? value.effectPads : {};
    for (const effectBank of EFFECT_BANK_IDS) {
      const sourceEffects = Array.isArray(savedEffectPads[effectBank])
        ? savedEffectPads[effectBank]
        : [];
      const defaults = createEffectPadStates(effectBank);
      this.effectPadStates.set(
        effectBank,
        defaults.map((effect, index) => {
          const source = isRecord(sourceEffects[index]) ? sourceEffects[index] : null;
          if (!source) return effect;
          const requestedColorIndex = Number(source.colorIndex);
          return {
            active: false,
            audioFileName: null,
            // São 8 cores, como no Mac: cor salva da paleta antiga (9 a 16) dá a volta (12 → 4).
            colorIndex: Number.isInteger(requestedColorIndex) && requestedColorIndex >= 0
              ? requestedColorIndex % EFFECT_PAD_COLORS.length
              : effect.colorIndex,
            gateRelease: effectBank === '1'
              ? 'infinite'
              : source.gateRelease === 'continue-press' ? 'continue-press' : 'infinite',
            // O nome padrão é "FX 1", como no Mac; o "Efeito 1" antigo vira o padrão novo.
            name: effectBank !== '1' && typeof source.name === 'string' && source.name.trim() !== `Efeito ${index + 1}`
              ? source.name.trim().slice(0, 12) || effect.name
              : effect.name,
            triggerMode: effectBank === '1' || source.triggerMode === 'gate' ? 'gate' : 'toggle',
            volumeDb: boundedNumber(source.volumeDb, EFFECT_PAD_MIN_DB, EFFECT_PAD_MAX_DB, effect.volumeDb),
          };
        }),
      );
    }

    const savedOrganModuleSettings = isRecord(value.organModuleSettings)
      ? value.organModuleSettings
      : {};
    this.organGlobalSettings = mergeSettings(
      createDefaultModuleSettings(6),
      savedOrganModuleSettings,
    );
    const savedBanks = isRecord(value.banks) ? value.banks : {};
    for (const bankId of BANK_IDS) {
      const defaults = createBankState();
      const sourceBank = isRecord(savedBanks[bankId]) ? savedBanks[bankId] : null;
      if (!sourceBank) continue;
      defaults.name = typeof sourceBank.name === 'string'
        ? sourceBank.name.trim().slice(0, 12) || bankId
        : bankId;
      defaults.faderMode = storedFaderMode(sourceBank.faderMode);
      const savedMasterVolumes = Array.isArray(sourceBank.masterVolumes) ? sourceBank.masterVolumes : [];
      defaults.masterVolumes = Array.from({ length: MODULE_COUNT }, (_, index) =>
        boundedNumber(savedMasterVolumes[index], MODULE_FADER_MIN_DB, MODULE_FADER_MAX_DB, 0));
      const selectedPreset = sourceBank.selectedPreset;
      defaults.selectedPreset = typeof selectedPreset === 'number' && Number.isInteger(selectedPreset)
        ? selectedPreset >= 1 && selectedPreset <= PRESET_COUNT ? selectedPreset : 1
        : null;
      const sourcePresets = Array.isArray(sourceBank.presets) ? sourceBank.presets : [];
      defaults.presets = defaults.presets.map((preset, presetIndex) => {
        const sourcePreset = isRecord(sourcePresets[presetIndex]) ? sourcePresets[presetIndex] : null;
        if (!sourcePreset) return preset;
        const sourceModules = Array.isArray(sourcePreset.modules) ? sourcePreset.modules : [];
        return {
          colorIndex: presetColorIndex(sourcePreset.colorIndex, presetIndex + 1),
          name: typeof sourcePreset.name === 'string'
            ? sourcePreset.name.trim().slice(0, 20) || 'Preset'
            : 'Preset',
          modules: preset.modules.map((module, moduleIndex) => {
            const source = isRecord(sourceModules[moduleIndex]) ? sourceModules[moduleIndex] : null;
            if (!source) return module;
            const category = asString(source.category);
            // Legacy banks normally saved the active sound in settings. Some backups
            // only contain the alternate payload when User was the active mode.
            const activeSettings = isRecord(source.settings) ? source.settings
              : source.settingsMode === 'user' && isRecord(source.userSettings) ? source.userSettings : null;
            const restoredSettings = moduleIndex === 6
              ? this.organGlobalSettings
              : activeSettings ? { ...module.settings, ...activeSettings } : module.settings;
            // Versões anteriores salvaram uma divisão rítmica no Glide. Ela não
            // faz parte do controle: Sync depende somente do BPM global.
            delete restoredSettings.glideDivision;
            if (moduleIndex === 7) restoreSynthBank(restoredSettings, activeSettings);
            if (migrateLegacyVelocityDefault) {
              const velocity = readVelocityCurveSettings(restoredSettings.velocityCurve);
              const legacyMiddle = velocity.mode === 'middle'
                && velocity.points.every((point, index) => point === [0, 32, 64, 96, 127][index]);
              const invertedSoft = velocity.mode === 'soft'
                && velocity.points.every((point, index) => point === [0, 52, 84, 108, 127][index]);
              if (legacyMiddle || invertedSoft) {
                restoredSettings.velocityCurve = {
                  ...DEFAULT_VELOCITY_CURVE,
                  points: [...DEFAULT_VELOCITY_CURVE.points],
                  userPoints: [...DEFAULT_VELOCITY_CURVE.userPoints],
                };
              }
            }
            // Antes o módulo 6 nascia em Soft como os demais. Estados desse
            // período ainda carregam esse Soft de fábrica: aplique o Fixed 80.
            if (migrateFixedModuleVelocity && moduleIndex === 5
                && readVelocityCurveSettings(restoredSettings.velocityCurve).mode === 'soft') {
              restoredSettings.velocityCurve = module.settings.velocityCurve;
            }
            // A v1 levou o Synth para Fixed 127. Com o No Sens o volume já não
            // segue o toque, então o Synth volta para o Soft de fábrica.
            if (migrateSynthFixedVelocity && moduleIndex === 7) {
              const velocity = readVelocityCurveSettings(restoredSettings.velocityCurve);
              if (velocity.mode === 'fixed' && velocity.fixedValue === 127) {
                restoredSettings.velocityCurve = module.settings.velocityCurve;
              }
            }
            // O Glide dos módulos tinha um ON/OFF. Sem ele, 0 ms é o desligado:
            // quem estava OFF passa a 0 ms (e sem Sync), quem estava ON segue igual.
            if (migrateModuleGlidePower && moduleIndex !== 7) {
              if (restoredSettings.glideEnabled !== true) {
                restoredSettings.glideMs = DEFAULT_MODULE_GLIDE_MS;
                restoredSettings.glideSync = false;
              }
            }
            delete restoredSettings.glideEnabled;
            // O Rate do card Mod nascia em 7,55 Hz; o padrão agora é 6,85 Hz.
            if (migrateModulationRate && Number(restoredSettings.modulationRateHz) === 7.55) {
              restoredSettings.modulationRateHz = DEFAULT_MODULE_MODULATION_RATE_HZ;
            }
            // O Organ chegou a ser salvo com o Pulse ligado por padrão. Desliga
            // uma única vez nos estados antigos; depois a escolha do usuário é
            // preservada pelo marcador organTranceGateDefault.
            if (migrateOrganTranceGate && moduleIndex === 6) {
              restoredSettings.tranceGate = {
                ...readTranceGateSettings(restoredSettings.tranceGate),
                enabled: false,
              };
            }
            // O seletor Mod do Organ substituiu User por Rotary. Estados
            // antigos que ainda estavam no padrão User entram no Rotary; as
            // escolhas explícitas LFO/Tremolo/Pan permanecem intactas.
            if (moduleIndex === 6) {
              if (migrateOrganModulation
                  && (readModuleModulationMode(restoredSettings) === 'user'
                    || readModuleModulationMode(restoredSettings) === 'lfo')) {
                restoredSettings.modulationMode = 'rotary';
              }
              const organRotary = readModuleRotarySettings(restoredSettings.rotary);
              organRotary.modulationEnabled = readModuleModulationMode(restoredSettings) === 'rotary';
              restoredSettings.rotary = organRotary;
              Object.assign(restoredSettings, ORGAN_ENVELOPE);
            }
            // Somente o antigo Reverb de fábrica vira Room. Configurações que o
            // usuário já personalizou continuam exatamente como estavam.
            if (migrateModuleReverbRoom) {
              const reverb = readModuleReverbSettings(restoredSettings.reverb);
              const wasLegacyFactory = reverb.enabled && reverb.decay === 10
                && reverb.dampen === 50 && reverb.mod === 0
                && reverb.size === 0 && reverb.mix === 50;
              if (wasLegacyFactory) restoredSettings.reverb = { ...FACTORY_MODULE_REVERB };
            }
            // O Velocity do Cutoff já nasceu em Middle. Com o Cutoff em 20 kHz
            // isso fechava o filtro nas notas fracas (~650 Hz em velocity 64) e
            // soava como sensibilidade mesmo com o volume em Fixed. Hoje ele
            // nasce desligado (filtro aberto), com a curva de fábrica.
            if (migrateLegacyFilterVelocity && isRecord(restoredSettings.filterVelocityCurve)) {
              const filterVelocity = readFilterVelocityCurve(restoredSettings.filterVelocityCurve);
              if (filterVelocity.mode === 'middle') {
                restoredSettings.filterVelocityCurve = module.settings.filterVelocityCurve;
              }
            }
            return {
              category: isSoundCategoryId(category) ? category : module.category,
              enabled: typeof source.enabled === 'boolean' ? source.enabled : module.enabled,
              highNote: boundedNumber(source.highNote, 0, 127, module.highNote),
              lowNote: boundedNumber(source.lowNote, 0, 127, module.lowNote),
              modulationInputEnabled: typeof source.modulationInputEnabled === 'boolean'
                ? source.modulationInputEnabled : module.modulationInputEnabled,
              pitchBendInputEnabled: typeof source.pitchBendInputEnabled === 'boolean'
                ? source.pitchBendInputEnabled : true,
              midiInputId: typeof source.midiInputId === 'string'
                ? source.midiInputId.slice(0, 300) : null,
              octaveShift: boundedNumber(source.octaveShift, -3, 3, module.octaveShift),
              transposeShift: Math.round(boundedNumber(source.transposeShift, -12, 12, module.transposeShift)),
              sustainInputEnabled: typeof source.sustainInputEnabled === 'boolean'
                ? source.sustainInputEnabled : module.sustainInputEnabled,
              timbreId: moduleIndex === 7
                ? null
                : typeof source.timbreId === 'string' ? source.timbreId.slice(0, 200) : null,
              timbreName: moduleIndex === 7
                ? SYNTH_NAME
                : !source.timbreId
                ? moduleEmptySoundName(moduleIndex + 1)
                : typeof source.timbreName === 'string'
                  ? source.timbreName.slice(0, 120) : module.timbreName,
              timbreColor: moduleIndex === 7 ? null : normalizeSoundColor(source.timbreColor),
              volumeDb: boundedNumber(source.volumeDb, MODULE_FADER_MIN_DB, MODULE_FADER_MAX_DB, module.volumeDb),
              settings: restoredSettings,
            };
          }),
        };
      });
      this.bankStates.set(bankId, defaults);
    }
    this.linkOrganSettingsToGlobal();

    const activeBankState = this.bankStates.get(this.activeBank);
    const selectedBank = activeBankState && activeBankState.selectedPreset !== null
      ? this.activeBank
      : BANK_IDS.find((bankId) => {
        const bank = this.bankStates.get(bankId);
        return bank !== undefined && bank.selectedPreset !== null;
      }) ?? null;
    for (const bankId of BANK_IDS) {
      if (bankId !== selectedBank) {
        const bank = this.bankStates.get(bankId);
        if (bank) bank.selectedPreset = null;
      }
    }
  }

  private async refreshTrackPanels(): Promise<void> {
    await Promise.all([this.tracksPanelController?.refreshLibrary(), this.splitTracksController?.refreshLibrary()]);
  }

  private async deleteRecordingTrack(track: LocalTrack): Promise<void> {
    this.trackTransport?.removeTracks([track.id]);
    await deleteRecording(this.trackLibrary, track);
    await this.refreshTrackPanels();
  }

  private async deleteStoredTracks(tracks: LocalTrack[]): Promise<void> {
    this.trackTransport?.removeTracks(tracks.map(({ id }) => id));
    if (!hookKeysNative.tracksAvailable()) return;
    await Promise.all(tracks.map((track) => hookKeysNative.audioPicker.delete(
      track.nativeAssetKey ?? track.id,
      trackFileExtension(track.fileName),
    )));
  }

  // iOS: "Add música" abre direto o seletor de documentos do sistema, já
  // filtrado em áudio, sem o menu de câmera e fotos do campo de arquivo da web.
  // As músicas chegam copiadas no app e entram uma de cada vez.
  private async importTracksFromNativePicker(): Promise<void> {
    const picker = hookKeysNative.audioPicker;
    const message = (text: string) => {
      this.tracksPanelController?.showMessage(text);
      this.splitTracksController?.showMessage(text);
    };
    let picked: Awaited<ReturnType<typeof picker.pick>>;
    try {
      picked = await picker.pick();
    } catch {
      message('Não foi possível abrir os arquivos.');
      return;
    }
    if (picked.length === 0) return;
    const setLoading = (loading: boolean, label?: string, progress?: number) => {
      this.tracksPanelController?.setImportLoading(loading, label, progress);
      this.splitTracksController?.setImportLoading(loading, label, progress);
    };
    setLoading(true, picked.length === 1 ? 'Adicionando música...' : `Adicionando ${picked.length} músicas...`);
    await new Promise<void>((resolve) => {
      window.requestAnimationFrame(() => window.setTimeout(resolve, 0));
    });
    let added = 0;
    let firstFailure = '';
    try {
      for (const [index, file] of picked.entries()) {
        const progress = `Adicionando ${index + 1} de ${picked.length}...`;
        message(progress);
        setLoading(true, progress, index / picked.length);
        let adopted = false;
        try {
          const recordId = globalThis.crypto?.randomUUID?.()
            ?? `track-${Date.now()}-${index}-${Math.random().toString(16).slice(2)}`;
          // Primeiro guarda o arquivo no armazenamento nativo. Só depois cria
          // a linha visível da biblioteca, evitando registros sem áudio.
          await picker.adopt(file.path, recordId, trackFileExtension(file.name));
          adopted = true;
          await this.trackLibrary.addNativeFile({
            id: recordId,
            name: file.name,
            mimeType: audioTypeForFileName(file.name),
            size: file.size,
          });
          added += 1;
        } catch (error) {
          // Segue com as outras músicas, mas guarda o primeiro motivo para a
          // mensagem final: sem ele a falha no aparelho não tem diagnóstico.
          if (!firstFailure) {
            const stage = adopted ? 'biblioteca' : 'arquivo';
            const detail = error instanceof Error ? error.message : String(error);
            firstFailure = `${stage}: ${detail}`.slice(0, 140);
          }
        } finally {
          if (!adopted) void picker.release(file.path).catch(() => undefined);
        }
      }
      await Promise.all([
        this.tracksPanelController?.refreshLibrary(),
        this.splitTracksController?.refreshLibrary(),
      ]);
      const failed = picked.length - added;
      const addedText = `${added} ${added === 1 ? 'música adicionada' : 'músicas adicionadas'}`;
      message(failed > 0
        ? `${addedText}. ${failed} não ${failed === 1 ? 'pôde' : 'puderam'} ser lida${failed === 1 ? '' : 's'}${firstFailure ? ` (${firstFailure})` : ''}.`
        : `${addedText}.`);
    } finally {
      setLoading(false);
    }
  }

  private setStatus(message: string): void {
    const status = this.root.querySelector<HTMLElement>('.player-screen__status');
    if (status) status.textContent = message;
  }
}

function capturePointer(element: HTMLElement, pointerId: number): void {
  try {
    element.setPointerCapture?.(pointerId);
  } catch {
    // Sem captura, o arraste segue pelos eventos do modal/raiz.
  }
}

function releasePointer(element: HTMLElement, pointerId: number): void {
  try {
    if (element.hasPointerCapture?.(pointerId)) element.releasePointerCapture(pointerId);
  } catch {
    // Captura já liberada.
  }
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function ensureReverbMixPresets(settings: Record<string, unknown>): Record<keyof typeof REVERB_SPACES, { mix: number; decay: number }> {
  const existing = isRecord(settings.reverbSpaces) ? settings.reverbSpaces : {};
  const fallback = readModuleReverbSettings(settings.reverb).mix;
  const legacy: Partial<Record<keyof typeof REVERB_SPACES, string>> = { room1: 'room', room2: 'stage', hall1: 'hall' };
  const mixes = {} as Record<keyof typeof REVERB_SPACES, { mix: number; decay: number }>;
  for (const key of Object.keys(REVERB_SPACES) as Array<keyof typeof REVERB_SPACES>) {
    const legacyKey = legacy[key];
    const saved = existing[key] ?? (legacyKey ? existing[legacyKey] : undefined);
    const value = isRecord(saved) ? Number(saved.mix) : Number.NaN;
    const decay = isRecord(saved) ? Number(saved.decay) : Number.NaN;
    mixes[key] = { mix: Number.isFinite(value) ? Math.max(0, Math.min(100, value)) : fallback,
      decay: Number.isFinite(decay) ? Math.max(10, Math.min(100, decay)) : 100 };
  }
  settings.reverbSpaces = mixes;
  return mixes;
}

function isModuleEnvelopeParameter(value: string | undefined): value is ModuleEnvelopeParameter {
  return value !== undefined && Object.prototype.hasOwnProperty.call(MODULE_ENVELOPE_LIMITS, value);
}

function isModuleEffectKind(value: string | undefined): value is ModuleEffectKind {
  return value === 'compressor' || value === 'reverb' || value === 'delay' || value === 'rotary'
      || value === 'chorus' || value === 'wah' || value === 'phaser' || value === 'amp'
      || value === 'lofi' || value === 'cutoffEnvelope' || value === 'vocoder';
}

function isArpeggiatorModeValue(value: string | undefined): value is ArpeggiatorMode {
  return value !== undefined && (ARPEGGIATOR_MODES as readonly string[]).includes(value);
}

function isArpeggiatorDivisionValue(value: string | undefined): value is PatternDivision {
  return value !== undefined && (ARPEGGIATOR_DIVISIONS as readonly string[]).includes(value);
}

function delayDivisionMultiplier(division: string): number {
  if (division === '1/1') return 4;
  if (division === '1/2') return 2;
  if (division === '1/8') return 0.5;
  if (division === '1/16') return 0.25;
  if (division === '1/8 D') return 0.75;
  if (division === '1/8 T') return 1 / 3;
  return 1;
}

function moduleEmptySoundName(moduleNumber: number): string {
  if (moduleNumber === 8) return SYNTH_NAME;
  if (moduleNumber === 7) return 'Bronze B3';
  return 'Sem timbre';
}

function createDefaultModuleSettings(moduleIndex = -1): Record<string, unknown> {
  const factory = moduleIndex === 6 ? moduleFactory.organ.settings : moduleIndex === 7 ? {} : moduleFactory.instrument.settings;
  // Módulos 5 e 6 voltaram a ser módulos normais: sem curva de velocity fixa.
  // Todo timbre começa com a curva Middle.
  const velocityCurve = { ...DEFAULT_VELOCITY_CURVE, mode: 'middle' as const, points: [...VELOCITY_CURVES.middle] };
  return {
    ...MODULE_ENVELOPE_DEFAULTS,
    sustain: 100,
    sustainDb: 0,
    gainDb: 0,
    gainLimiterEnabled: true,
    cutoffHz: 20_000,
    eqEnabled: moduleIndex !== 6,
    polyphony: modulePolyphony(undefined, moduleIndex === 6, moduleIndex === 7),
    voiceMode: 'poly',
    glideMs: DEFAULT_MODULE_GLIDE_MS,
    glideSync: false,
    // O Organ nasce com a roda em Rotary; os demais módulos começam em User.
    modulationMode: moduleIndex === 6 ? 'rotary' : 'user',
    modulationRateHz: DEFAULT_MODULE_MODULATION_RATE_HZ,
    lfoIntensity: 100,
    tremoloIntensity: 100,
    panIntensity: 100,
    velocityLimit: 127,
    velocityFloor: 0,
    velocityCeiling: 127,
    reverb: { ...FACTORY_MODULE_REVERB, enabled: moduleIndex !== 6 },
    lofi: { ...readModuleLoFiSettings(undefined) },
    rotary: {
      ...readModuleRotarySettings(undefined),
      enabled: moduleIndex === 6,
      modulationEnabled: moduleIndex === 6,
    },
    ...(moduleIndex === 6 ? {
      organ: readOrganSettings(undefined),
      compressor: { ...readModuleCompressorSettings(undefined), enabled: false },
      chorus: { ...readModuleChorusSettings(undefined), enabled: false },
      delay: { ...readModuleDelaySettings(undefined), enabled: false },
    } : {}),
    tranceGate: {
      ...readTranceGateSettings(undefined),
      enabled: moduleIndex !== 6,
    },
    arpeggiator: { ...DEFAULT_ARPEGGIATOR_SETTINGS },
    velocityCurve: {
      ...velocityCurve,
      points: [...velocityCurve.points],
      userPoints: [...DEFAULT_VELOCITY_CURVE.userPoints],
    },
    filterVelocityEnabled: false,
    filterVelocityCutoffHz: DEFAULT_FILTER_VELOCITY_CUTOFF_HZ,
    filterVelocityCurve: {
      ...DEFAULT_VELOCITY_CURVE,
      fixedValue: 127,
      points: [...DEFAULT_VELOCITY_CURVE.points],
      userPoints: [...DEFAULT_VELOCITY_CURVE.userPoints],
    },
    ...cloneSettings(factory),
    ...(moduleIndex === 7 ? factorySynthBankSettings() : {}),
  };
}

function settingsForSoundSelection(settings: Record<string, unknown>, drum: boolean): Record<string, unknown> {
  if (drum) {
    return { ...settings, releaseBeforeDrumMs: settings.releaseBeforeDrumMs ?? settings.releaseMs,
      releaseMs: MODULE_ENVELOPE_LIMITS.releaseMs };
  }
  const { releaseBeforeDrumMs, ...rest } = settings;
  if (typeof releaseBeforeDrumMs !== 'number' || !Number.isFinite(releaseBeforeDrumMs)) return settings;
  return { ...rest, releaseMs: Math.max(0, Math.min(MODULE_ENVELOPE_LIMITS.releaseMs, releaseBeforeDrumMs)) };
}

function isDrumCategory(catalog: SoundCatalog, categoryId: SoundCategoryId): boolean {
  const name = catalog.getCategory(categoryId)?.name.trim().toLowerCase();
  return categoryId.toLowerCase() === 'drum' || name === 'drum' || name === 'bateria';
}

/** Nome do som do módulo nos títulos: o Vocoder, o timbre, ou `empty`. */
function moduleSoundTitle(module: ModulePresetState | null | undefined, empty: string): string {
  if (hasVocoder(module?.settings)) return VOCODER_NAME;
  return module?.timbreId && module.timbreName !== 'Sem timbre' ? module.timbreName : empty;
}

function withoutVocoder(settings: Record<string, unknown>): Record<string, unknown> {
  const { vocoder: _vocoder, ...rest } = settings;
  return rest;
}

function savedCatalogSound(catalog: SoundCatalog, timbreId: string | null | undefined): FixedSoundDefinition | null {
  if (!timbreId?.startsWith('fixed:')) return null;
  const id = timbreId.slice(6);
  return catalog.get(id);
}

function findDrumCatalogSound(catalog: SoundCatalog, timbreId: string | null | undefined): FixedSoundDefinition | null {
  const sound = savedCatalogSound(catalog, timbreId);
  return sound && isDrumCategory(catalog, sound.category) ? sound : null;
}

function encodeDrumZeroReleaseNotes(value: unknown): readonly [number, number, number, number] {
  const masks = [0, 0, 0, 0];
  if (!Array.isArray(value)) return masks as [number, number, number, number];
  for (const rawNote of value) {
    const note = Number(rawNote);
    if (!Number.isInteger(note) || note < 0 || note > 127) continue;
    const group = note >>> 5;
    masks[group] = ((masks[group] ?? 0) | (1 << (note & 31))) | 0;
  }
  return masks as [number, number, number, number];
}

function cloneSettings(value: Readonly<Record<string, unknown>>): Record<string, unknown> {
  return JSON.parse(JSON.stringify(value)) as Record<string, unknown>;
}

function mergeSettings(
  base: Readonly<Record<string, unknown>>,
  override: Readonly<Record<string, unknown>>,
): Record<string, unknown> {
  const result = cloneSettings(base);
  for (const [key, value] of Object.entries(override)) {
    const current = result[key];
    if (isRecord(current) && isRecord(value)) result[key] = mergeSettings(current, value);
    else result[key] = value === undefined ? current : JSON.parse(JSON.stringify(value)) as unknown;
  }
  return result;
}

function formatGigabytes(bytes: number): string {
  const gigabytes = bytes / 1024 ** 3;
  return gigabytes >= 10 ? `${Math.round(gigabytes)} GB` : `${gigabytes.toFixed(1)} GB`;
}

// O download falhava sempre com a mesma frase. Cada erro conhecido vira uma
// mensagem que diz o que aconteceu, e o resto mostra o código real.
function soundDownloadErrorMessage(error: unknown): string {
  const raw = error instanceof Error ? error.message : String(error ?? '');
  const status = /^sound_download_failed:(\d+)$/.exec(raw)?.[1];
  if (status === '401' || status === '403') {
    return `O servidor recusou o download deste timbre (${status}). Confira o link e a permissão do arquivo.`;
  }
  if (status === '404') return 'O arquivo deste timbre não está no servidor (404).';
  if (status) return `O servidor respondeu ${status} ao baixar este timbre.`;
  if (error instanceof DOMException && error.name === 'QuotaExceededError') {
    return isDesktopRuntime()
      ? 'A biblioteca local do desktop atingiu o limite de armazenamento. Tente liberar espaço na biblioteca e baixar novamente.'
      : 'Sem espaço neste aparelho para guardar o timbre.';
  }
  if (error instanceof RangeError || /allocation failed|out of memory|maximum size/i.test(raw)) {
    return 'O aparelho ficou sem memória para este timbre. Feche outros apps e tente de novo.';
  }
  if (raw === 'sound_storage_full') return 'Armazenamento insuficiente no aparelho para este timbre.';
  if (raw === 'sound_too_large') return 'O arquivo do timbre é maior que o limite do app.';
  if (raw === 'sound_download_incomplete') {
    return 'O download veio incompleto. Confira a conexão e tente de novo.';
  }
  if (raw === 'sound_download_empty' || raw === 'sound_download_body_missing') {
    return 'O servidor não enviou o arquivo do timbre.';
  }
  if (raw === 'sound_integrity_failed') return 'O arquivo baixado não confere com o do servidor.';
  if (!navigator.onLine) return 'Sem conexão com a internet.';
  if (error instanceof TypeError) {
    return 'Não foi possível falar com o servidor do timbre. Confira a conexão.';
  }
  return `Não foi possível baixar este timbre (${raw || 'erro desconhecido'}).`;
}

// O ".sf2" nao diz nada para quem toca: fica so o nome do arquivo.
function withoutSoundfontExtension(fileName: string): string {
  return fileName.replace(/\.sf2$/i, '');
}

function presetSlotLabel(bank: BankId, presetNumber: number): string {
  return `Preset ${presetNumber.toString().padStart(2, '0')} do Banco ${bank}`;
}

const CHORD_DISPLAY_STORAGE_KEY = 'hookkeys.chordDisplay';

function readChordDisplayPreference(): boolean {
  try { return window.localStorage.getItem(CHORD_DISPLAY_STORAGE_KEY) === '1'; } catch { return false; }
}

function moduleDisplayName(moduleNumber: number): string {
  const position = moduleNumbers.indexOf(moduleNumber);
  return String(position < 0 ? moduleNumber : position + 1);
}

function readFilterVelocityCurve(value: unknown) {
  return readVelocityCurveSettings(value ?? {
    mode: 'soft', fixedValue: 127,
    points: [...DEFAULT_VELOCITY_CURVE.points],
    userPoints: [...DEFAULT_VELOCITY_CURVE.userPoints],
  });
}

function asString(value: unknown): string {
  return typeof value === 'string' ? value : '';
}

function normalizeSoundColor(value: unknown): string | null {
  return typeof value === 'string' && /^#[0-9a-f]{6}$/i.test(value) ? value : null;
}

function presetTransferMarkup(kind: PresetTransferKind): string {
  const noun = kind === 'bank' ? 'banco' : 'preset';
  return `
    <div class="bank-clipboard-actions preset-transfer-actions" data-preset-transfer-actions>
      <button class="bank-name-editor__advanced" type="button" data-modal-action="export-preset-file">${kind === 'bank' ? 'Exportar banco' : 'Export preset'}</button>
      <button class="bank-name-editor__advanced" type="button" data-modal-action="import-preset-file">${kind === 'bank' ? 'Importar banco' : 'Import preset'}</button>
      ${kind === 'preset' ? '<button class="bank-name-editor__advanced" type="button" data-modal-action="save-preset-favorite">Salvar nos Favoritos</button>' : ''}
      <input type="file" accept=".zip,application/zip" data-preset-transfer-file hidden aria-label="Arquivo de ${noun}">
    </div>
    <p class="preset-transfer-message" data-preset-transfer-message role="status" aria-live="polite"></p>
  `;
}

function setPresetTransferMessage(modal: HTMLElement, text: string): void {
  const element = modal.querySelector<HTMLElement>('[data-preset-transfer-message]');
  if (element) element.textContent = text;
}

function favoriteLabel(index: number, name: string): string {
  return `${String(index + 1).padStart(3, '0')} - ${name}`;
}

function createFavoriteId(): string {
  return typeof crypto !== 'undefined' && typeof crypto.randomUUID === 'function'
    ? crypto.randomUUID()
    : `favorite-${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 10)}`;
}

/** Reads saved favorites over the factory module, so a missing field keeps its default. */
function readModuleFavorites(value: unknown, base: ModulePresetState | undefined): ModuleFavorite[] {
  if (!Array.isArray(value) || !base) return [];
  const favorites: ModuleFavorite[] = [];
  const ids = new Set<string>();
  for (const item of value.slice(0, MODULE_FAVORITE_LIMIT)) {
    if (!isRecord(item) || typeof item.id !== 'string' || !item.id || item.id.length > 100 || ids.has(item.id)) continue;
    const source = isRecord(item.module) ? item.module : null;
    const timbreId = typeof source?.timbreId === 'string' && source.timbreId ? source.timbreId.slice(0, 200) : null;
    if (!source || (!timbreId && !hasVocoder(isRecord(source.settings) ? source.settings : null))) continue;
    const name = typeof item.name === 'string' ? item.name.trim().slice(0, 40) : '';
    const fallback = JSON.parse(JSON.stringify(base)) as ModulePresetState;
    ids.add(item.id);
    favorites.push({
      id: item.id,
      name: name || 'Favorito',
      module: {
        ...fallback,
        category: typeof source.category === 'string' && isSoundCategoryId(source.category) ? source.category : fallback.category,
        highNote: boundedNumber(source.highNote, 0, 127, fallback.highNote),
        lowNote: boundedNumber(source.lowNote, 0, 127, fallback.lowNote),
        modulationInputEnabled: typeof source.modulationInputEnabled === 'boolean'
          ? source.modulationInputEnabled : fallback.modulationInputEnabled,
        pitchBendInputEnabled: typeof source.pitchBendInputEnabled === 'boolean'
          ? source.pitchBendInputEnabled : true,
        midiInputId: null,
        octaveShift: boundedNumber(source.octaveShift, -3, 3, fallback.octaveShift),
        transposeShift: Math.round(boundedNumber(source.transposeShift, -12, 12, fallback.transposeShift)),
        sustainInputEnabled: typeof source.sustainInputEnabled === 'boolean'
          ? source.sustainInputEnabled : fallback.sustainInputEnabled,
        timbreId,
        timbreName: typeof source.timbreName === 'string' ? source.timbreName.slice(0, 120) : fallback.timbreName,
        timbreColor: normalizeSoundColor(source.timbreColor),
        volumeDb: boundedNumber(source.volumeDb, MODULE_FADER_MIN_DB, MODULE_FADER_MAX_DB, fallback.volumeDb),
        settings: isRecord(source.settings) ? { ...fallback.settings, ...source.settings } : fallback.settings,
      },
    });
  }
  return favorites;
}

/** Presets favoritos salvos: entra o que tem nome e módulos; o resto do preset é lido como os presets dos bancos. */
function readPresetFavorites(value: unknown): PresetFavorite[] {
  if (!Array.isArray(value)) return [];
  const favorites: PresetFavorite[] = [];
  const ids = new Set<string>();
  for (const item of value.slice(0, MODULE_FAVORITE_LIMIT)) {
    if (!isRecord(item) || typeof item.id !== 'string' || !item.id || item.id.length > 100 || ids.has(item.id)) continue;
    const modules = Array.isArray(item.modules) ? item.modules.filter(isRecord) : [];
    if (!modules.length) continue;
    ids.add(item.id);
    favorites.push({
      id: item.id,
      name: (typeof item.name === 'string' ? item.name.trim().slice(0, 40) : '') || 'Preset',
      colorIndex: Math.round(boundedNumber(item.colorIndex, 0, PRESET_COLORS.length - 1, 0)),
      modules: modules.map((module) => ({ ...module, midiInputId: null })),
    });
  }
  return favorites;
}

function boundedNumber(value: unknown, minimum: number, maximum: number, fallback: number): number {
  const number = Number(value);
  return Number.isFinite(number) ? Math.min(maximum, Math.max(minimum, number)) : fallback;
}

async function hasStorageFor(byteSize: number | undefined): Promise<boolean> {
  // navigator.storage.estimate() no desktop/Tauri pode reportar uma cota de
  // WebView muito menor que o espaço do disco. A gravação no IndexedDB é a
  // verificação real; um QuotaExceededError será tratado no download.
  if (isDesktopRuntime()) return true;
  if (!byteSize || !navigator.storage?.estimate) return true;
  try {
    const estimate = await navigator.storage.estimate();
    if (estimate.quota === undefined || estimate.usage === undefined) return true;
    const available = Math.max(0, estimate.quota - estimate.usage);
    return available >= Math.ceil(byteSize * 1.08);
  } catch {
    return true;
  }
}

function formatBpm(value: number): string {
  return Number.isInteger(value) ? String(value) : value.toFixed(1);
}

function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return '';
  if (bytes >= 1024 ** 3) return `${(bytes / (1024 ** 3)).toFixed(2)} GB`;
  if (bytes >= 1024 ** 2) return `${(bytes / (1024 ** 2)).toFixed(1)} MB`;
  if (bytes >= 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${Math.round(bytes)} B`;
}

function formatPublishedDate(value: string | null): string | null {
  if (!value) return null;
  const date = new Date(value);
  return Number.isNaN(date.getTime()) ? null : `Publicado em ${date.toLocaleDateString('pt-BR')}`;
}

function formatSoundfontTotal(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return '0 GB';
  if (bytes >= 1024 ** 3) return `${(bytes / (1024 ** 3)).toFixed(2)} GB`;
  const megabytes = bytes / (1024 ** 2);
  return `${megabytes < 10 ? megabytes.toFixed(2) : megabytes.toFixed(1)} MB`;
}

function performanceStorageId(assetId: string): string {
  return `performance:${assetId}`;
}

const AUDIO_ROUTING_BUSES = ['music', 'timbres', 'pads', 'effects', 'metronome'] as const satisfies readonly (keyof AudioBusRouting)[];

function isAudioRoutingBus(value: string | undefined): value is keyof AudioBusRouting {
  return (AUDIO_ROUTING_BUSES as readonly string[]).includes(value ?? '');
}

function parseAudioBusRoute(route: AudioBusRoute): { start: number; count: 1 | 2 } {
  const [mode, channel] = route.split(':');
  return {
    start: Math.max(0, Math.min(31, Number.parseInt(channel ?? '0', 10) || 0)),
    count: mode === 'mono' ? 1 : 2,
  };
}

async function sha256ForBlob(file: Blob): Promise<string> {
  const digest = await crypto.subtle.digest('SHA-256', await file.arrayBuffer());
  return Array.from(new Uint8Array(digest), (byte) => byte.toString(16).padStart(2, '0')).join('');
}

function optionalBoundedNumber(value: unknown, minimum: number, maximum: number): number {
  const number = Number(value);
  return value !== null && value !== undefined && Number.isFinite(number)
    ? Math.min(maximum, Math.max(minimum, number))
    : -1;
}

function nativeErrorMessage(error: unknown): string | null {
  if (error instanceof Error && error.message.trim()) return error.message.trim();
  if (typeof error === 'string' && error.trim()) return error.trim();
  if (error && typeof error === 'object' && 'message' in error) {
    const message = (error as { message?: unknown }).message;
    if (typeof message === 'string' && message.trim()) return message.trim();
  }
  return null;
}

function escapeMarkup(value: string): string {
  return value.replace(/[&<>'"]/g, (character) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', "'": '&#39;', '"': '&quot;',
  })[character] ?? character);
}

function initialsFor(name: string): string {
  const parts = name.trim().split(/\s+/).filter(Boolean);
  const initials = parts.length > 1
    ? `${parts[0]?.[0] ?? ''}${parts.at(-1)?.[0] ?? ''}`
    : (parts[0] ?? 'U').slice(0, 2);
  return initials.toLocaleUpperCase('pt-BR');
}

async function loadProfilePhoto(file: File): Promise<HTMLImageElement> {
  if (!file.type.startsWith('image/')) throw new Error('invalid_image');
  const sourceUrl = URL.createObjectURL(file);
  try {
    return await new Promise<HTMLImageElement>((resolve, reject) => {
      const element = new Image();
      element.onload = () => resolve(element);
      element.onerror = () => reject(new Error('invalid_image'));
      element.src = sourceUrl;
    });
  } finally {
    URL.revokeObjectURL(sourceUrl);
  }
}

function createProfilePhotoCrop(state: {
  image: HTMLImageElement;
  canvas: HTMLCanvasElement;
  zoom: number;
  offsetX: number;
  offsetY: number;
} | null): string {
  if (!state) return '';
  const { image, canvas } = state;
  const diameter = canvas.height * .68;
  const scale = Math.max(diameter / image.naturalWidth, diameter / image.naturalHeight) * state.zoom;
  const renderedWidth = image.naturalWidth * scale;
  const renderedHeight = image.naturalHeight * scale;
  const renderedLeft = canvas.width / 2 + state.offsetX - renderedWidth / 2;
  const renderedTop = canvas.height / 2 + state.offsetY - renderedHeight / 2;
  const sourceSide = diameter / scale;
  const sourceX = (canvas.width / 2 - diameter / 2 - renderedLeft) / scale;
  const sourceY = (canvas.height / 2 - diameter / 2 - renderedTop) / scale;
  const output = document.createElement('canvas');
  output.width = 256;
  output.height = 256;
  const context = output.getContext('2d');
  if (!context) throw new Error('canvas_unavailable');
  context.drawImage(image, sourceX, sourceY, sourceSide, sourceSide, 0, 0, 256, 256);
  return output.toDataURL('image/jpeg', .82);
}
