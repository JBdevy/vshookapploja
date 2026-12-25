import './StudioWidgets';
import { ARPEGGIATOR_DIVISIONS, type PatternDivision } from './PatternModulesView';

export const TRANCE_GATE_RATE_MIN_MS = 20;
export const TRANCE_GATE_RATE_MAX_MS = 2000;

export interface TranceGateSettings {
  enabled: boolean;
  // Sync ligado: o passo anda pela divisão do andamento. Desligado: anda pelo
  // tempo em ms do knob, solto do BPM.
  sync: boolean;
  rateMs: number;
  division: PatternDivision;
  length: number;
  gate: number;
  depth: number;
  attackMs: number;
  releaseMs: number;
  swing: number;
  steps: boolean[];
}

export function readTranceGateSettings(value: unknown): TranceGateSettings {
  const source = value && typeof value === 'object' ? value as Record<string, unknown> : {};
  const bounded = (key: string, min: number, max: number, fallback: number) => {
    const value = source[key];
    return typeof value === 'number' && Number.isFinite(value) ? Math.min(max, Math.max(min, value)) : fallback;
  };
  const steps = Array.isArray(source.steps) ? source.steps : [];
  return {
    enabled: typeof source.enabled === 'boolean' ? source.enabled : true,
    sync: typeof source.sync === 'boolean' ? source.sync : true,
    rateMs: Math.round(bounded('rateMs', TRANCE_GATE_RATE_MIN_MS, TRANCE_GATE_RATE_MAX_MS, 125)),
    division: ARPEGGIATOR_DIVISIONS.includes(source.division as PatternDivision) ? source.division as PatternDivision : '1/16',
    length: Math.round(bounded('length', 1, 16, 16)),
    gate: bounded('gate', 5, 100, 50),
    depth: bounded('depth', 0, 100, 100),
    attackMs: bounded('attackMs', 0.1, 100, 3),
    releaseMs: bounded('releaseMs', 0.1, 100, 3),
    swing: bounded('swing', 0, 75, 0),
    steps: Array.from({ length: 16 }, (_, index) => typeof steps[index] === 'boolean' ? steps[index] : true),
  };
}

export function tranceGateBeatMultiplier(division: PatternDivision): number {
  return ({ '1/4': 1, '1/8': 0.5, '1/16': 0.25, '1/32': 0.125,
    '1/4 T': 2 / 3, '1/8 T': 1 / 3, '1/16 T': 1 / 6, '1/32 T': 1 / 12 })[division];
}

// Sem Sync o motor continua contando em batidas: o tempo em ms do knob vira o
// tanto de batida que ele vale no andamento de agora.
export function tranceGateStepBeats(settings: TranceGateSettings, bpm: number): number {
  if (settings.sync) return tranceGateBeatMultiplier(settings.division);
  const safeBpm = Number.isFinite(bpm) && bpm > 0 ? bpm : 120;
  return Math.max(0.001, settings.rateMs * safeBpm / 60_000);
}

export function createTranceGateMarkup(value: unknown, bpm = 120): string {
  const settings = readTranceGateSettings(value);
  const rateLabel = settings.sync
    ? `${Math.round(bpm)} BPM`
    : `${Math.round(settings.rateMs)} ms`;
  const options = (key: string, values: readonly (number | string)[], current: number | string) => values.map(value =>
    `<button type="button" data-trance-gate-${key}="${value}" class="${value === current ? 'is-selected' : ''}" aria-pressed="${value === current}">${value}</button>`).join('');
  // Mesma ordem e cores do Swift (BronzeNativePulseEditor): divisões | 4 8 16 Sync Rate,
  // 16 passos "01"…"16" e os cartões Gate, Depth, Attack, Release e Swing.
  return `<section class="pattern-editor trance-gate-editor" data-trance-gate-editor>
    <div class="pattern-editor__toolbar">
      <div class="pattern-option-group pattern-option-group--division" role="group" aria-label="Divisão do Pulse">${options('division', ARPEGGIATOR_DIVISIONS, settings.division)}</div>
      <div class="trance-gate-right">
        <div class="pattern-option-group pattern-option-group--length" role="group" aria-label="Quantidade de passos">${options('length', [4, 8, 16], settings.length)}</div>
        <div class="trance-gate-rate">
          <button type="button" data-trance-gate-sync
            class="${settings.sync ? 'is-selected' : ''}" aria-pressed="${settings.sync}">Sync</button>
          ${tranceGateCard('rateMs', 'Rate', TRANCE_GATE_RATE_MIN_MS, TRANCE_GATE_RATE_MAX_MS, 1, settings.rateMs, rateLabel, '#31d158', settings.sync)}
        </div>
      </div>
    </div>
    <div class="trance-gate-steps" role="group" aria-label="Passos do Pulse">${settings.steps.map((enabled, index) =>
      `<button type="button" class="trance-gate-step ${enabled ? 'is-enabled' : 'is-disabled'}${index >= settings.length ? ' is-outside' : ''}" data-trance-gate-step="${index}" aria-label="Passo ${index + 1}" aria-pressed="${enabled}" ${index >= settings.length ? 'disabled' : ''}><span>${String(index + 1).padStart(2, '0')}</span><strong>${enabled ? 'ON' : 'OFF'}</strong><i></i></button>`).join('')}</div>
    <div class="pattern-knob-grid">${([
      ['gate', 'Gate', 5, 100, 1, '#ff9230'], ['depth', 'Depth', 0, 100, 1, '#31d158'],
      ['attackMs', 'Attack', 0.1, 100, 0.1, '#3cd3fe'], ['releaseMs', 'Release', 0.1, 100, 0.1, '#ff375f'],
      ['swing', 'Swing', 0, 75, 1, '#db33f2'],
    ] as const).map(([key, label, min, max, step, tint]) =>
      tranceGateCard(key, label, min, max, step, settings[key], formatTranceGateValue(key, settings[key]), tint, false)).join('')}</div>
  </section>`;
}

/** Texto do valor como no Swift: "%.0f%%" e "%.0f ms". */
export function formatTranceGateValue(parameter: string, value: number): string {
  return parameter.endsWith('Ms') ? `${Math.round(value)} ms` : `${Math.round(value)}%`;
}

// Attack e Release andam em log de 0.1 a 100 ms, como o BronzeProcessorParameter do Swift.
function tranceGateCard(
  key: string, label: string, min: number, max: number, step: number, value: number,
  formatted: string, tint: string, disabled: boolean,
): string {
  const logarithmic = key === 'attackMs' || key === 'releaseMs';
  const raw = logarithmic ? Math.log(value / min) / Math.log(max / min) : (value - min) / (max - min);
  const progress = Math.min(1, Math.max(0, Number.isFinite(raw) ? raw : 0));
  return `<label class="pattern-knob module-effect-knob${disabled ? ' is-locked' : ''}" style="--studio-tint:${tint};--knob-angle:${-135 + progress * 270}deg;--knob-progress:${progress}">
      <span>${label}</span>
      <bronze-encoder aria-hidden="true"></bronze-encoder>
      <input type="range" min="${min}" max="${max}" step="${step}" value="${value}" data-trance-gate-parameter="${key}"${logarithmic ? ' data-scale="log"' : ''} aria-label="${label}" aria-valuetext="${formatted}"${disabled ? ' disabled' : ''}>
      <output>${formatted}</output>
    </label>`;
}
