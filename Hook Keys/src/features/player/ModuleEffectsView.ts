import { createParameterKnobMarkup } from './ParameterKnobView';
import { formatVocoderValue, readModuleVocoderSettings } from './Vocoder';

export type ModuleEffectKind = 'compressor' | 'reverb' | 'delay' | 'rotary' | 'chorus' | 'wah' | 'phaser' | 'amp' | 'lofi' | 'cutoffEnvelope' | 'vocoder';
export type ModuleProcessorReplacement =
  'compressor' | 'chorus' | 'rotary' | 'arpeggiator' | 'trance-gate' | 'organ' | 'synth';

export type RotarySpeed = 'brake' | 'slow' | 'fast';
export interface ModuleRotarySettings {
  enabled: boolean;
  cabinetEnabled: boolean;
  modulationEnabled: boolean;
  speed: RotarySpeed;
  slowHz: number;
  fastHz: number;
  rampSeconds: number;
  depth: number;
  mix: number;
}

export interface ModuleCompressorSettings {
  enabled: boolean;
  thresholdDb: number;
  ratio: number;
  gainDb: number;
  attackMs: number;
  releaseMs: number;
  mix: number;
}

export interface ModuleReverbSettings {
  enabled: boolean;
  decay: number;
  dampen: number;
  // Ondulação do Shimmer (0 a 100); os outros ambientes ignoram.
  mod: number;
  // Low Cut do sinal do reverb em Hz (20 = desligado), como o BronzeReverb do Swift.
  lowCutHz: number;
  // Valores legados preservados para importar presets anteriores. O motor de
  // convolução usa o IR selecionado, o Mix, o Decay e o Mod.
  size: number;
  mix: number;
}

export interface ModuleDelaySettings {
  enabled: boolean;
  feedback: number;
  mix: number;
  division: string;
  milliseconds: number;
  sync: boolean;
}

export const DELAY_DIVISIONS = ['1/1', '1/2', '1/4', '1/8', '1/16', '1/8 D', '1/8 T'] as const;

// LP2/HP2: um estágio (12 dB/oitava), o filtro de sempre. LP4/HP4: dois em
// série (24 dB/oitava, curva mais íngreme). Lowpass corta os agudos; Highpass
// é o mesmo filtro ao contrário, cortando os graves.
export const CUTOFF_FILTER_TYPES = ['lowpass2', 'lowpass4', 'highpass2', 'highpass4'] as const;
export type CutoffFilterType = typeof CUTOFF_FILTER_TYPES[number];

export interface ModuleCutoffEnvelopeSettings {
  enabled: boolean;
  attackMs: number;
  decayMs: number;
  sustain: number;
  releaseMs: number;
  depthOctaves: number;
}

// Attack abaixo de 1 ms faz o compressor sujar o som, então 1 ms é o mínimo
// do knob e também do que se lê de um preset salvo.
const MIN_COMPRESSOR_ATTACK_MS = 1;

const DEFAULT_COMPRESSOR: ModuleCompressorSettings = {
  enabled: false,
  thresholdDb: -30,
  ratio: 4,
  gainDb: 6,
  attackMs: MIN_COMPRESSOR_ATTACK_MS,
  releaseMs: 10,
  mix: 100,
};

const DEFAULT_REVERB: ModuleReverbSettings = {
  enabled: false,
  decay: 2.5,
  dampen: 50,
  mod: 0,
  lowCutHz: 20,
  size: 60,
  mix: 25,
};

// Reverb com que todo módulo nasce (e para onde o Reset do Reverb volta).
export const FACTORY_MODULE_REVERB: ModuleReverbSettings = {
  enabled: true,
  decay: 1.2,
  dampen: 62,
  mod: 0,
  lowCutHz: 20,
  size: 18,
  mix: 50,
};

const DEFAULT_DELAY: ModuleDelaySettings = {
  enabled: false,
  feedback: 35,
  mix: 25,
  division: '1/4',
  milliseconds: 500,
  sync: false,
};

const DEFAULT_ROTARY: ModuleRotarySettings = {
  enabled: false,
  cabinetEnabled: true,
  modulationEnabled: false,
  speed: 'slow',
  // Configuração inicial do Rotary do Bronze B3 (a mesma do BronzeOrganRotary do Swift).
  slowHz: 1.12,
  fastHz: 7.75,
  rampSeconds: 1.2,
  depth: 100,
  mix: 100,
};

const DEFAULT_CUTOFF_ENVELOPE: ModuleCutoffEnvelopeSettings = {
  enabled: false,
  attackMs: 5,
  decayMs: 200,
  sustain: 100,
  releaseMs: 200,
  depthOctaves: 4,
};

interface EffectControlDefinition {
  key: string;
  label: string;
  min: number;
  max: number;
  step: number;
  value: number;
  formatted: string;
}

export function createModuleEffectCardsMarkup(
  settings: Readonly<Record<string, unknown>>,
  bpm: number,
  replacement: ModuleProcessorReplacement = 'compressor',
): string {
  const compressor = readModuleCompressorSettings(settings.compressor);
  const reverb = readModuleReverbSettings(settings.reverb);
  const delay = readModuleDelaySettings(settings.delay);
  const delayMilliseconds = delay.sync ? delayMillisecondsForBpm(bpm, '1/4') : delay.milliseconds;
  return `
      ${createProcessorShortcutCard(
        replacement === 'compressor' || replacement === 'synth' ? 'chorus' : replacement,
        compressor.enabled,
        readModuleChorusSettings(settings.chorus).enabled,
      )}

      <article class="module-effect-card module-effect-card--reverb${reverb.enabled ? ' is-enabled' : ' is-disabled'}">
        <button type="button" data-module-setting-action="open-reverb">Reverb</button>
        <span class="module-effect-card__badge">Convolution</span>
        <div class="module-reverb-preview" aria-label="Prévia do reverb">
          <span class="module-reverb-preview__impulse"><strong>${reverbSpaceLabel(readReverbSpace(settings.reverbSpace))}</strong><small>IR</small></span>
          ${createPreviewKnob('Mix', readReverbSpaceMix(settings) / 100)}
        </div>
      </article>

      <article class="module-effect-card module-effect-card--delay${delay.enabled ? ' is-enabled' : ' is-disabled'}">
        <button type="button" data-module-setting-action="open-delay">Delay</button>
        <div class="module-delay-preview" aria-label="Prévia do delay">
          <span><strong>${delay.division}</strong><small>Divisão</small></span>
          <span><strong>${delay.sync ? `${Math.round(bpm)} BPM` : Math.round(delayMilliseconds)}</strong><small>${delay.sync ? 'Sync' : 'ms'}</small></span>
          <span><strong>${Math.round(delay.feedback)}%</strong><small>Feedback</small></span>
          <span><strong>${Math.round(delay.mix)}%</strong><small>Mix</small></span>
        </div>
      </article>
  `;
}

// O compressor não tem prévia em lugar nenhum: é só o botão, com o segundo
// processador do módulo logo abaixo.
function createProcessorShortcutCard(
  replacement: Exclude<ModuleProcessorReplacement, 'compressor' | 'synth'>,
  compressorEnabled: boolean,
  chorusEnabled: boolean,
): string {
  const label = replacement === 'arpeggiator'
    ? 'Arpeggiator'
    : replacement === 'trance-gate' ? 'Pulse'
      : replacement === 'organ' ? 'Organ'
      : replacement === 'rotary' ? 'Rotary' : 'Chorus';
  const secondEnabled = replacement === 'chorus' ? chorusEnabled : null;
  return `
    <article class="module-effect-card module-effect-card--processor-shortcuts" aria-label="Processadores do módulo">
      <button class="module-processor-shortcut module-processor-shortcut--compressor${compressorEnabled ? ' is-enabled' : ''}" type="button" data-module-setting-action="open-compressor">Compressor</button>
      <button class="module-processor-shortcut module-processor-shortcut--${replacement}${secondEnabled ? ' is-enabled' : ''}" type="button" data-module-setting-action="open-${replacement}">${label}</button>
    </article>
  `;
}

export function createModuleCompressorMarkup(settings: Readonly<Record<string, unknown>>): string {
  const value = readModuleCompressorSettings(settings.compressor);
  const controls: EffectControlDefinition[] = [
    // Faixas e textos iguais aos do app Swift (BronzeProcessorKind.compressor).
    control('thresholdDb', 'Threshold', -60, 0, 0.1, value.thresholdDb, formatModuleEffectValue('compressor', 'thresholdDb', value.thresholdDb)),
    control('ratio', 'Ratio', 1, 20, 0.1, value.ratio, `${value.ratio.toFixed(1)}:1`),
    control('gainDb', 'Gain', -24, 24, 0.1, value.gainDb, formatModuleEffectValue('compressor', 'gainDb', value.gainDb)),
    control('attackMs', 'Attack', MIN_COMPRESSOR_ATTACK_MS, 250, 0.1, value.attackMs, formatModuleEffectValue('compressor', 'attackMs', value.attackMs)),
    control('releaseMs', 'Release', 5, 3_000, 1, value.releaseMs, formatModuleEffectValue('compressor', 'releaseMs', value.releaseMs)),
    control('mix', 'Mix', 0, 100, 1, value.mix, `${Math.round(value.mix)}%`),
  ];
  return `
    <section class="module-effect-editor module-compressor-editor" data-module-effect-editor="compressor">
      <div class="module-compressor-editor__meters" aria-label="Medidores do compressor">
        ${createVerticalMeter('Input')}
        <div class="module-compressor-editor__ratio">
          <span>Ratio</span>
          <strong data-compressor-ratio>${value.ratio.toFixed(1)}:1</strong>
          <i aria-hidden="true"></i>
        </div>
        ${createVerticalMeter('Output')}
      </div>
      <div class="module-effect-controls module-effect-controls--compressor">
        ${controls.map((item) => createEffectKnob('compressor', item)).join('')}
      </div>
    </section>
  `;
}

// O ambiente agora vem integralmente do arquivo de resposta ao impulso.
export const REVERB_SPACES = {
  room1: { label: 'Room 1', impulse: 0 },
  room2: { label: 'Room 2', impulse: 1 },
  hall1: { label: 'Hall 1', impulse: 2 },
  hall2: { label: 'Hall 2', impulse: 3 },
  shimmer: { label: 'Shimmer', impulse: 4 },
} as const;

export type ReverbSpace = keyof typeof REVERB_SPACES;

// Duração de cada IR inteiro (Time 100%), medida no motor nativo (ModuleEffects::reverbImpulseSeconds).
const REVERB_IMPULSE_SECONDS: Record<ReverbSpace, number> = {
  room1: 0.8004, room2: 0.8785, hall1: 4.5007, hall2: 1.2659, shimmer: 7,
};

// Time em ms: a fração da cauda (10-100%) vezes a duração do IR do ambiente.
export function formatReverbLowCut(hz: number): string {
  if (hz <= 20.5) return 'Off';
  return hz >= 1_000 ? `${(hz / 1_000).toFixed(1)} kHz` : `${Math.round(hz)} Hz`;
}

export function formatReverbTime(decay: number, space: ReverbSpace): string {
  return `${Math.round(decay / 100 * REVERB_IMPULSE_SECONDS[space] * 1000)} ms`;
}

export function isReverbSpace(value: string | undefined): value is ReverbSpace {
  return value !== undefined && Object.prototype.hasOwnProperty.call(REVERB_SPACES, value);
}

export function readReverbSpace(value: unknown): ReverbSpace {
  if (isReverbSpace(value as string | undefined)) return value as ReverbSpace;
  // Migração dos presets salvos antes da troca para convolução.
  if (value === 'hall') return 'hall1';
  if (value === 'stage') return 'room2';
  return 'room1';
}

export function currentReverbSpace(_value: ModuleReverbSettings): ReverbSpace {
  return 'room1';
}

export function reverbSpaceLabel(value: ReverbSpace): string {
  return REVERB_SPACES[value].label;
}

export function readReverbSpaceMix(settings: Readonly<Record<string, unknown>>, space = readReverbSpace(settings.reverbSpace)): number {
  const spaces = record(settings.reverbSpaces);
  const saved = Number(record(spaces[space]).mix);
  return Number.isFinite(saved) ? Math.max(0, Math.min(100, saved))
    : readModuleReverbSettings(settings.reverb).mix;
}

export function readReverbSpaceDecay(settings: Readonly<Record<string, unknown>>, space = readReverbSpace(settings.reverbSpace)): number {
  const saved = Number(record(record(settings.reverbSpaces)[space]).decay);
  return Number.isFinite(saved) ? Math.max(10, Math.min(100, saved)) : 100;
}

export function createModuleReverbMarkup(settings: Readonly<Record<string, unknown>>): string {
  const space = readReverbSpace(settings.reverbSpace);
  const mix = readReverbSpaceMix(settings, space);
  const decay = readReverbSpaceDecay(settings, space);
  const { mod, lowCutHz } = readModuleReverbSettings(settings.reverb);
  // Mesma ordem do Swift: Mix, Time, Mod (só no Shimmer) e Low Cut.
  const controls: EffectControlDefinition[] = [
    control('mix', 'Mix', 0, 100, 1, mix, `${Math.round(mix)}%`),
    // Time: quanto da cauda do IR fica (10-100%), guardado por ambiente.
    control('decay', 'Time', 10, 100, 1, decay, formatReverbTime(decay, space)),
    ...(space === 'shimmer' ? [control('mod', 'Mod', 0, 100, 1, mod, `${Math.round(mod)}%`)] : []),
    control('lowCutHz', 'Low Cut', 20, 1_000, 1, lowCutHz, formatReverbLowCut(lowCutHz)),
  ];
  return `
    <div class="module-reverb-page">
      <div class="module-reverb-spaces" role="group" aria-label="Ambiente do reverb">
        ${(Object.keys(REVERB_SPACES) as ReverbSpace[]).map((item) => `
          <button type="button" data-module-reverb-space="${item}"
            class="${item === space ? 'is-selected' : ''}"
            aria-pressed="${item === space}">${REVERB_SPACES[item].label}</button>
        `).join('')}
      </div>
      <section class="module-effect-editor module-reverb-editor" data-module-effect-editor="reverb">
        <span class="module-reverb-convolution-badge">Convolution</span>
        <div class="module-effect-controls module-effect-controls--reverb${controls.length > 3 ? ' has-four' : ''}">
          ${controls.map((item) => createEffectKnob('reverb', item)).join('')}
        </div>
      </section>
    </div>
  `;
}

export interface ModuleChorusSettings {
  enabled: boolean;
  rateHz: number;
  depth: number;
  mix: number;
}

export interface ModuleLoFiSettings {
  enabled: boolean;
  rateHz: number;
  amountSemitones: number;
  vinylEnabled: boolean;
  noiseDb: number;
}

const DEFAULT_CHORUS: ModuleChorusSettings = {
  enabled: false,
  rateHz: 0.6,
  depth: 50,
  mix: 35,
};

const DEFAULT_LOFI: ModuleLoFiSettings = {
  enabled: false,
  rateHz: 1,
  amountSemitones: 0.25,
  vinylEnabled: true,
  noiseDb: -24,
};

export function readModuleChorusSettings(value: unknown): ModuleChorusSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    rateHz: numberInRange(source.rateHz, 0.05, 8, DEFAULT_CHORUS.rateHz),
    depth: numberInRange(source.depth, 0, 100, DEFAULT_CHORUS.depth),
    mix: numberInRange(source.mix, 0, 100, DEFAULT_CHORUS.mix),
  };
}

export function createModuleChorusMarkup(settings: Readonly<Record<string, unknown>>): string {
  const value = readModuleChorusSettings(settings.chorus);
  const controls: EffectControlDefinition[] = [
    control('rateHz', 'Rate', 0.05, 8, 0.01, value.rateHz, `${value.rateHz.toFixed(2)} Hz`),
    control('depth', 'Depth', 0, 100, 1, value.depth, `${Math.round(value.depth)}%`),
    control('mix', 'Mix', 0, 100, 1, value.mix, `${Math.round(value.mix)}%`),
  ];
  return `
    <section class="module-effect-editor module-chorus-editor" data-module-effect-editor="chorus">
      <div class="module-effect-controls module-effect-controls--chorus">
        ${controls.map((item) => createEffectKnob('chorus', item)).join('')}
      </div>
    </section>
  `;
}

export interface ModuleWahSettings {
  enabled: boolean;
  rateHz: number;
  depth: number;
  resonance: number;
  envelope: number;
  mix: number;
}

export interface ModulePhaserSettings {
  enabled: boolean;
  rateHz: number;
  depth: number;
  feedback: number;
  mix: number;
}

export interface ModuleAmpSettings {
  enabled: boolean;
  drive: number;
  tone: number;
  levelDb: number;
  mix: number;
}

const DEFAULT_WAH: ModuleWahSettings = { enabled: false, rateHz: 1.5, depth: 70, resonance: 60, envelope: 0, mix: 100 };
const DEFAULT_PHASER: ModulePhaserSettings = { enabled: false, rateHz: 0.4, depth: 70, feedback: 50, mix: 50 };
const DEFAULT_AMP: ModuleAmpSettings = { enabled: false, drive: 35, tone: 50, levelDb: 0, mix: 100 };

export function readModuleWahSettings(value: unknown): ModuleWahSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    rateHz: numberInRange(source.rateHz, 0.05, 8, DEFAULT_WAH.rateHz),
    depth: numberInRange(source.depth, 0, 100, DEFAULT_WAH.depth),
    resonance: numberInRange(source.resonance, 0, 100, DEFAULT_WAH.resonance),
    envelope: numberInRange(source.envelope, 0, 100, DEFAULT_WAH.envelope),
    mix: numberInRange(source.mix, 0, 100, DEFAULT_WAH.mix),
  };
}

export function readModulePhaserSettings(value: unknown): ModulePhaserSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    rateHz: numberInRange(source.rateHz, 0.05, 8, DEFAULT_PHASER.rateHz),
    depth: numberInRange(source.depth, 0, 100, DEFAULT_PHASER.depth),
    feedback: numberInRange(source.feedback, 0, 90, DEFAULT_PHASER.feedback),
    mix: numberInRange(source.mix, 0, 100, DEFAULT_PHASER.mix),
  };
}

export function readModuleAmpSettings(value: unknown): ModuleAmpSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    drive: numberInRange(source.drive, 0, 100, DEFAULT_AMP.drive),
    tone: numberInRange(source.tone, 0, 100, DEFAULT_AMP.tone),
    levelDb: numberInRange(source.levelDb, -24, 12, DEFAULT_AMP.levelDb),
    mix: numberInRange(source.mix, 0, 100, DEFAULT_AMP.mix),
  };
}

export function createModuleWahMarkup(settings: Readonly<Record<string, unknown>>): string {
  const value = readModuleWahSettings(settings.wah);
  return createSimpleEffectMarkup('wah', [
    control('rateHz', 'Rate', 0.05, 8, 0.01, value.rateHz, formatModuleEffectValue('wah', 'rateHz', value.rateHz)),
    control('depth', 'Depth', 0, 100, 1, value.depth, `${Math.round(value.depth)}%`),
    control('resonance', 'Reso', 0, 100, 1, value.resonance, `${Math.round(value.resonance)}%`),
    control('envelope', 'Env', 0, 100, 1, value.envelope, `${Math.round(value.envelope)}%`),
    control('mix', 'Mix', 0, 100, 1, value.mix, `${Math.round(value.mix)}%`),
  ]);
}

export function createModulePhaserMarkup(settings: Readonly<Record<string, unknown>>): string {
  const value = readModulePhaserSettings(settings.phaser);
  return createSimpleEffectMarkup('phaser', [
    control('rateHz', 'Rate', 0.05, 8, 0.01, value.rateHz, formatModuleEffectValue('phaser', 'rateHz', value.rateHz)),
    control('depth', 'Depth', 0, 100, 1, value.depth, `${Math.round(value.depth)}%`),
    control('feedback', 'Feedback', 0, 90, 1, value.feedback, `${Math.round(value.feedback)}%`),
    control('mix', 'Mix', 0, 100, 1, value.mix, `${Math.round(value.mix)}%`),
  ]);
}

export function createModuleAmpMarkup(settings: Readonly<Record<string, unknown>>): string {
  const value = readModuleAmpSettings(settings.amp);
  return createSimpleEffectMarkup('amp', [
    control('drive', 'Drive', 0, 100, 1, value.drive, `${Math.round(value.drive)}%`),
    control('tone', 'Tone', 0, 100, 1, value.tone, `${Math.round(value.tone)}%`),
    control('levelDb', 'Level', -24, 12, 0.1, value.levelDb, formatModuleEffectValue('amp', 'levelDb', value.levelDb)),
    control('mix', 'Mix', 0, 100, 1, value.mix, `${Math.round(value.mix)}%`),
  ]);
}

function createSimpleEffectMarkup(kind: 'wah' | 'phaser' | 'amp', controls: readonly EffectControlDefinition[]): string {
  return `
    <section class="module-effect-editor module-${kind}-editor" data-module-effect-editor="${kind}">
      <div class="module-effect-controls module-effect-controls--${kind}">
        ${controls.map((item) => createEffectKnob(kind, item)).join('')}
      </div>
    </section>
  `;
}

export function readModuleLoFiSettings(value: unknown): ModuleLoFiSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    rateHz: numberInRange(source.rateHz, 0.05, 8, DEFAULT_LOFI.rateHz),
    amountSemitones: numberInRange(source.amountSemitones, 0, 1, DEFAULT_LOFI.amountSemitones),
    vinylEnabled: source.vinylEnabled !== false,
    noiseDb: numberInRange(source.noiseDb, -36, 0, DEFAULT_LOFI.noiseDb),
  };
}

export function createModuleLoFiMarkup(settings: Readonly<Record<string, unknown>>): string {
  const value = readModuleLoFiSettings(settings.lofi);
  const controls: EffectControlDefinition[] = [
    control('rateHz', 'Rate', 0.05, 8, 0.01, value.rateHz, `${value.rateHz.toFixed(2)} Hz`),
    control('amountSemitones', 'Amount', 0, 1, 0.01, value.amountSemitones, formatVibesAmount(value.amountSemitones)),
    control('noiseDb', 'Noise', -36, 0, 0.5, value.noiseDb, `${value.noiseDb.toFixed(1)} dB`),
  ];
  return `
    <section class="module-effect-editor module-lofi-editor" data-module-effect-editor="lofi">
      <div class="module-effect-controls module-effect-controls--lofi">
        ${controls.map((item) => item.key === 'noiseDb'
          ? `<div class="module-vibes-noise">${createEffectKnob('lofi', item)}<button type="button" data-module-vibes-vinyl
              class="module-vibes-vinyl${value.vinylEnabled ? ' is-selected' : ''}" aria-pressed="${value.vinylEnabled}">${value.vinylEnabled ? 'ON' : 'OFF'}</button></div>`
          : createEffectKnob('lofi', item)).join('')}
      </div>
    </section>
  `;
}

export function createModuleRotaryMarkup(
  settings: Readonly<Record<string, unknown>>,
  showCabinetToggle = false,
): string {
  const value = readModuleRotarySettings(settings.rotary);
  const controls = [
    control('slowHz', 'Slow', 0.2, 2, 0.01, value.slowHz, formatModuleEffectValue('rotary', 'slowHz', value.slowHz)),
    control('fastHz', 'Fast', 2, 10, 0.01, value.fastHz, formatModuleEffectValue('rotary', 'fastHz', value.fastHz)),
    control('rampSeconds', 'Acceleration', 0.1, 10, 0.01, value.rampSeconds, formatModuleEffectValue('rotary', 'rampSeconds', value.rampSeconds)),
    control('depth', 'Depth', 0, 100, 1, value.depth, `${Math.round(value.depth)}%`),
  ];
  return `
    <section class="module-effect-editor module-rotary-editor" data-module-effect-editor="rotary">
      <div class="module-rotary-speed" role="group" aria-label="Velocidade do Rotary">
        ${(['brake', 'slow', 'fast'] as const).map((speed) => `<button type="button" data-module-rotary-speed="${speed}" class="${value.speed === speed ? 'is-selected' : ''}" aria-pressed="${value.speed === speed}">${speed === 'brake' ? 'Brake' : speed === 'slow' ? 'Slow' : 'Fast'}</button>`).join('')}
        ${showCabinetToggle ? `<button type="button" data-module-rotary-cabinet
          class="module-rotary-cabinet${value.cabinetEnabled ? ' is-selected' : ''}"
          aria-pressed="${value.cabinetEnabled}">Gabinet</button>` : ''}
      </div>
      <div class="module-effect-controls module-effect-controls--rotary">
        ${controls.map((item) => createEffectKnob('rotary', item)).join('')}
      </div>
    </section>
  `;
}

export function createModuleEnvFilterMarkup(settings: Readonly<Record<string, unknown>>): string {
  const value = readModuleCutoffEnvelopeSettings(settings.cutoffEnvelope);
  const filterType = readCutoffFilterType(settings.cutoffFilterType);
  const controls = [
    control('attackMs', 'Attack', 0, 5_000, 1, value.attackMs, `${Math.round(value.attackMs)} ms`),
    control('decayMs', 'Decay', 0, 5_000, 1, value.decayMs, `${Math.round(value.decayMs)} ms`),
    control('sustain', 'Sustain', 0, 100, 1, value.sustain, `${Math.round(value.sustain)}%`),
    control('releaseMs', 'Release', 0, 5_000, 1, value.releaseMs, `${Math.round(value.releaseMs)} ms`),
    control('depthOctaves', 'Depth', 0, 8, 0.1, value.depthOctaves, `${value.depthOctaves.toFixed(1)} oct`),
  ];
  const filterTypeLabels: Record<CutoffFilterType, string> = {
    lowpass2: 'Lowpass 2', lowpass4: 'Lowpass 4', highpass2: 'Highpass 2', highpass4: 'Highpass 4',
  };
  return `
    <section class="module-effect-editor module-env-filter-editor" data-module-effect-editor="cutoffEnvelope">
      <div class="module-env-filter-type" role="group" aria-label="Tipo do filtro">
        ${CUTOFF_FILTER_TYPES.map((type) => `<button type="button" data-cutoff-filter-type="${type}" class="${filterType === type ? 'is-selected' : ''}" aria-pressed="${filterType === type}">${filterTypeLabels[type]}</button>`).join('')}
      </div>
      <div class="module-effect-controls module-effect-controls--cutoff-envelope">
        ${controls.map((item) => createEffectKnob('cutoffEnvelope', item)).join('')}
      </div>
    </section>
  `;
}

export function createModuleDelayMarkup(settings: Readonly<Record<string, unknown>>, bpm: number): string {
  const value = readModuleDelaySettings(settings.delay);
  // O knob é uma batida (1/4): o BPM com Sync, ou os ms escolhidos sem ele.
  const milliseconds = value.sync ? delayMillisecondsForBpm(bpm, '1/4') : value.milliseconds;
  const controls: EffectControlDefinition[] = [
    control('feedback', 'Feedback', 0, 95, 1, value.feedback, `${Math.round(value.feedback)}%`),
    control('mix', 'Mix', 0, 100, 1, value.mix, `${Math.round(value.mix)}%`),
    control('milliseconds', 'Delay', 1, 2_000, 1, milliseconds, value.sync ? `${Math.round(bpm)} BPM` : `${Math.round(milliseconds)} ms`),
  ];
  return `
    <div class="module-delay-page">
      <div class="module-delay-editor__divisions" role="group" aria-label="Divisão do delay">
        ${DELAY_DIVISIONS.map((division) => `
          <button type="button" data-module-delay-division="${division}" class="${division === value.division ? 'is-selected' : ''}" aria-pressed="${division === value.division}">${division}</button>
        `).join('')}
        <button type="button" data-module-delay-sync class="${value.sync ? 'is-selected' : ''}" aria-pressed="${value.sync}">Sync</button>
      </div>
      <section class="module-effect-editor module-delay-editor" data-module-effect-editor="delay">
        <div class="module-delay-editor__display">
          <button type="button" data-module-delay-tap${value.sync ? ' disabled' : ''}>Tap</button>
          <output data-module-delay-display>${value.sync ? `${Math.round(bpm)} BPM` : `${Math.round(milliseconds)} ms`}</output>
        </div>
        <div class="module-effect-controls module-effect-controls--delay">
          ${controls.map((item) => createEffectKnob('delay', item, item.key === 'milliseconds' && value.sync)).join('')}
        </div>
      </section>
    </div>
  `;
}

export function readModuleCompressorSettings(value: unknown): ModuleCompressorSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    thresholdDb: numberInRange(source.thresholdDb, -60, 0, DEFAULT_COMPRESSOR.thresholdDb),
    ratio: numberInRange(source.ratio, 1, 20, DEFAULT_COMPRESSOR.ratio),
    gainDb: numberInRange(source.gainDb, -24, 24, DEFAULT_COMPRESSOR.gainDb),
    attackMs: numberInRange(source.attackMs, MIN_COMPRESSOR_ATTACK_MS, 250, DEFAULT_COMPRESSOR.attackMs),
    releaseMs: numberInRange(source.releaseMs, 5, 3_000, DEFAULT_COMPRESSOR.releaseMs),
    mix: numberInRange(source.mix, 0, 100, DEFAULT_COMPRESSOR.mix),
  };
}

export function readModuleReverbSettings(value: unknown): ModuleReverbSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    decay: numberInRange(source.decay, 0.1, 20, DEFAULT_REVERB.decay),
    dampen: numberInRange(source.dampen, 0, 100, DEFAULT_REVERB.dampen),
    mod: numberInRange(source.mod, 0, 100, DEFAULT_REVERB.mod),
    lowCutHz: numberInRange(source.lowCutHz, 20, 1_000, DEFAULT_REVERB.lowCutHz),
    size: numberInRange(source.size, 0, 100, DEFAULT_REVERB.size),
    mix: numberInRange(source.mix, 0, 100, DEFAULT_REVERB.mix),
  };
}

export function readModuleDelaySettings(value: unknown): ModuleDelaySettings {
  const source = record(value);
  const division = typeof source.division === 'string' && (DELAY_DIVISIONS as readonly string[]).includes(source.division)
    ? source.division
    : DEFAULT_DELAY.division;
  return {
    enabled: source.enabled === true,
    feedback: numberInRange(source.feedback, 0, 95, DEFAULT_DELAY.feedback),
    mix: numberInRange(source.mix, 0, 100, DEFAULT_DELAY.mix),
    division,
    milliseconds: numberInRange(source.milliseconds, 1, 2_000, DEFAULT_DELAY.milliseconds),
    sync: source.sync === true,
  };
}

export function readModuleRotarySettings(value: unknown): ModuleRotarySettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    // Presets anteriores não possuem este campo e já usavam o IR sempre
    // ligado no Organ; por isso apenas false explícito desativa o gabinete.
    cabinetEnabled: source.cabinetEnabled !== false,
    modulationEnabled: source.modulationEnabled === true,
    speed: source.speed === 'brake' || source.speed === 'fast' ? source.speed : 'slow',
    slowHz: numberInRange(source.slowHz, 0.2, 2, DEFAULT_ROTARY.slowHz),
    fastHz: numberInRange(source.fastHz, 2, 10, DEFAULT_ROTARY.fastHz),
    rampSeconds: numberInRange(source.rampSeconds, 0.1, 10, DEFAULT_ROTARY.rampSeconds),
    depth: numberInRange(source.depth, 0, 100, DEFAULT_ROTARY.depth),
    // O Rotary não tem Mix: a caixa toca inteira, sempre em 100%.
    mix: 100,
  };
}

export function readModuleCutoffEnvelopeSettings(value: unknown): ModuleCutoffEnvelopeSettings {
  const source = record(value);
  return {
    enabled: source.enabled === true,
    attackMs: numberInRange(source.attackMs, 0, 15_000, DEFAULT_CUTOFF_ENVELOPE.attackMs),
    decayMs: numberInRange(source.decayMs, 0, 15_000, DEFAULT_CUTOFF_ENVELOPE.decayMs),
    sustain: numberInRange(source.sustain, 0, 100, DEFAULT_CUTOFF_ENVELOPE.sustain),
    releaseMs: numberInRange(source.releaseMs, 0, 15_000, DEFAULT_CUTOFF_ENVELOPE.releaseMs),
    depthOctaves: numberInRange(source.depthOctaves, 0, 8, DEFAULT_CUTOFF_ENVELOPE.depthOctaves),
  };
}

export function readCutoffFilterType(value: unknown): CutoffFilterType {
  return (CUTOFF_FILTER_TYPES as readonly string[]).includes(value as string)
    ? value as CutoffFilterType : 'lowpass2';
}

export function readModuleEffectSettings(kind: ModuleEffectKind, value: unknown) {
  if (kind === 'compressor') return readModuleCompressorSettings(value);
  if (kind === 'reverb') return readModuleReverbSettings(value);
  if (kind === 'rotary') return readModuleRotarySettings(value);
  if (kind === 'chorus') return readModuleChorusSettings(value);
  if (kind === 'wah') return readModuleWahSettings(value);
  if (kind === 'phaser') return readModulePhaserSettings(value);
  if (kind === 'amp') return readModuleAmpSettings(value);
  if (kind === 'lofi') return readModuleLoFiSettings(value);
  if (kind === 'cutoffEnvelope') return readModuleCutoffEnvelopeSettings(value);
  if (kind === 'vocoder') return readModuleVocoderSettings(value);
  return readModuleDelaySettings(value);
}

export function formatModuleEffectValue(kind: ModuleEffectKind, key: string, value: number, reverbSpace?: ReverbSpace): string {
  // Mesmos textos do Swift: "%.0f ms" e, a partir de 1 s, "%.1f s".
  const milliseconds = (amount: number): string => amount >= 1_000
    ? `${(amount / 1_000).toFixed(1)} s`
    : `${Math.round(amount)} ms`;
  if (kind === 'rotary') {
    // Swift: "%.2f Hz" e a aceleração em ms (a partir de 1 s, "%.1f s").
    if (key === 'slowHz' || key === 'fastHz') return `${value.toFixed(2)} Hz`;
    if (key === 'rampSeconds') return milliseconds(value * 1_000);
    return `${Math.round(value)}%`;
  }
  if (kind === 'compressor') {
    if (key === 'ratio') return `${value.toFixed(1)}:1`;
    if (key === 'thresholdDb' || key === 'gainDb') return `${value.toFixed(1)} dB`;
    if (key === 'mix') return `${Math.round(value)}%`;
    return milliseconds(value);
  }
  if (kind === 'chorus' || kind === 'wah' || kind === 'phaser') return key === 'rateHz' ? `${value.toFixed(2)} Hz` : `${Math.round(value)}%`;
  if (kind === 'amp') return key === 'levelDb' ? `${value.toFixed(1)} dB` : `${Math.round(value)}%`;
  if (kind === 'lofi') {
    if (key === 'rateHz') return `${value.toFixed(2)} Hz`;
    if (key === 'noiseDb') return `${value.toFixed(1)} dB`;
    return formatVibesAmount(value);
  }
  if (kind === 'reverb') {
    if (key === 'lowCutHz') return formatReverbLowCut(value);
    return key === 'decay' && reverbSpace ? formatReverbTime(value, reverbSpace) : `${Math.round(value)}%`;
  }
  if (kind === 'cutoffEnvelope') {
    if (key === 'depthOctaves') return `${value.toFixed(1)} oct`;
    if (key === 'sustain') return `${Math.round(value)}%`;
    return milliseconds(value);
  }
  if (kind === 'vocoder') return formatVocoderValue(key, value);
  return key === 'milliseconds' ? milliseconds(value) : `${Math.round(value)}%`;
}

// Igual ao BronzeProcessorParameter do Swift: Hz e ms com mínimo acima de zero
// andam em escala logarítmica no knob e no fader (o Delay também, de 1 a 2000 ms).
const LOG_EFFECT_CONTROLS = new Set([
  'compressor:attackMs', 'compressor:releaseMs', 'chorus:rateHz', 'wah:rateHz',
  'phaser:rateHz', 'lofi:rateHz', 'delay:milliseconds', 'reverb:lowCutHz',
  'rotary:slowHz', 'rotary:fastHz', 'rotary:rampSeconds',
  'vocoder:attack', 'vocoder:release',
]);

/** Posição (0–1) de um parâmetro de efeito ("tipo:chave"), em log quando o Swift usa log. */
export function effectControlProgress(control: string, value: number, minimum: number, maximum: number): number {
  return scaledProgress(value, minimum, maximum, LOG_EFFECT_CONTROLS.has(control));
}

/** Valor de um parâmetro de efeito ("tipo:chave") numa posição 0–1, em log quando o Swift usa log. */
export function effectRangeValue(control: string, range: readonly [number, number], progress: number): number {
  const position = Math.min(1, Math.max(0, progress));
  if (LOG_EFFECT_CONTROLS.has(control) && range[0] > 0) return range[0] * (range[1] / range[0]) ** position;
  return range[0] + (range[1] - range[0]) * position;
}

function scaledProgress(value: number, minimum: number, maximum: number, logarithmic: boolean): number {
  if (!(maximum > minimum) || !Number.isFinite(value)) return 0;
  const progress = logarithmic && minimum > 0
    ? Math.log(Math.max(minimum, value) / minimum) / Math.log(maximum / minimum)
    : (value - minimum) / (maximum - minimum);
  return Math.min(1, Math.max(0, progress));
}

/** Posição (0–1) do knob para o valor do range, respeitando data-scale="log". */
export function rangeInputProgress(input: HTMLInputElement, value = Number(input.value)): number {
  return scaledProgress(value, Number(input.min), Number(input.max), input.dataset.scale === 'log');
}

/** Valor do range para uma posição (0–1) do knob, respeitando data-scale="log". */
export function rangeInputValueAt(input: HTMLInputElement, progress: number): number {
  const minimum = Number(input.min);
  const maximum = Number(input.max);
  const position = Math.min(1, Math.max(0, progress));
  if (input.dataset.scale === 'log' && minimum > 0 && maximum > minimum) return minimum * (maximum / minimum) ** position;
  return minimum + position * (maximum - minimum);
}

export function createEffectKnob(kind: ModuleEffectKind, item: EffectControlDefinition, disabled = false): string {
  const logarithmic = LOG_EFFECT_CONTROLS.has(`${kind}:${item.key}`);
  const progress = scaledProgress(item.value, item.min, item.max, logarithmic);
  const angle = -135 + progress * 270;
  return `
    <label class="module-effect-knob" style="--knob-angle:${angle}deg;--knob-progress:${progress}">
      <span>${item.label}</span>
      <span class="module-effect-knob__face" aria-hidden="true"><i></i></span>
      <bronze-encoder aria-hidden="true"></bronze-encoder>
      <input type="range" min="${item.min}" max="${item.max}" step="${item.step}" value="${item.value}" data-module-effect-kind="${kind}" data-module-effect-control="${item.key}"${logarithmic ? ' data-scale="log"' : ''} aria-label="${item.label}" aria-valuetext="${item.formatted}"${disabled ? ' disabled' : ''}>
      <output data-module-effect-output="${item.key}">${item.formatted}</output>
    </label>
  `;
}

function createVerticalMeter(label: string): string {
  return `<div class="module-compressor-meter" data-compressor-meter="${label.toLowerCase()}"><span>${label}</span><i><b></b></i><small>−∞ dB</small></div>`;
}

function createPreviewKnob(label: string, progress: number): string {
  return `<span class="module-effect-preview-knob">${createParameterKnobMarkup(progress, '')}<small>${label}</small></span>`;
}

function control(key: string, label: string, min: number, max: number, step: number, value: number, formatted: string): EffectControlDefinition {
  return { key, label, min, max, step, value, formatted };
}

function record(value: unknown): Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value) ? value as Record<string, unknown> : {};
}

function numberInRange(value: unknown, min: number, max: number, fallback: number): number {
  const parsed = Number(value);
  return Number.isFinite(parsed) ? Math.min(max, Math.max(min, parsed)) : fallback;
}

// Amount em cents, como o Swift: "%.1f cents".
function formatVibesAmount(value: number): string {
  return `${(value * 100).toFixed(1)} cents`;
}

export function delayMillisecondsForBpm(bpm: number, division: string): number {
  const safeBpm = Math.min(300, Math.max(60, Number.isFinite(bpm) ? bpm : 120));
  const multiplier = division === '1/1' ? 4
    : division === '1/2' ? 2
      : division === '1/8' ? 0.5
        : division === '1/16' ? 0.25
          : division === '1/8 D' ? 0.75
            : division === '1/8 T' ? 1 / 3
              : 1;
  return Math.min(2_000, Math.max(1, Math.round((60_000 / safeBpm) * multiplier)));
}
