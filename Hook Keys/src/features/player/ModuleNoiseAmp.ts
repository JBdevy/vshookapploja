import { readVelocityCurveSettings, velocityCurvePreset, type VelocityCurveSettings } from './VelocityCurveView';

// Pedal Noise, Release Noise e Amp: os mesmos campos e padrões do iPad
// (BronzeModulePerformance), para o preset valer igual nas duas plataformas.

export type ModuleNoiseKind = 'pedal' | 'release';

export const NOISE_DB_MIN = -40;
export const NOISE_DB_MAX = 12;
export const NOISE_DB_DEFAULT = -20;
// Amp: % do amplificador que segue o velocity. 0% = toda nota no mesmo volume
// (o antigo No Sens), 50% = linear (padrão), 100% = curva SF2.
export const AMP_DEFAULT_DEPTH = 50;

const NOISE_KEYS: Record<ModuleNoiseKind, { on: string; db: string; label: string }> = {
  pedal: { on: 'pedalNoise', db: 'pedalNoiseDb', label: 'Pedal Noise' },
  release: { on: 'releaseNoise', db: 'releaseNoiseDb', label: 'Release Noise' },
};

export function isModuleNoiseKind(value: unknown): value is ModuleNoiseKind {
  return value === 'pedal' || value === 'release';
}

export function noiseLabel(kind: ModuleNoiseKind): string {
  return NOISE_KEYS[kind].label;
}

export function readModuleNoise(settings: Readonly<Record<string, unknown>>, kind: ModuleNoiseKind): { on: boolean; db: number } {
  const keys = NOISE_KEYS[kind];
  const db = Number(settings[keys.db]);
  return {
    on: settings[keys.on] === true,
    db: Number.isFinite(db) ? Math.round(Math.min(NOISE_DB_MAX, Math.max(NOISE_DB_MIN, db))) : NOISE_DB_DEFAULT,
  };
}

export function toggleModuleNoise(settings: Record<string, unknown>, kind: ModuleNoiseKind): void {
  const key = NOISE_KEYS[kind].on;
  if (settings[key] === true) delete settings[key];
  else settings[key] = true;
}

export function setModuleNoiseDb(settings: Record<string, unknown>, kind: ModuleNoiseKind, value: number): number {
  const db = Math.round(Math.min(NOISE_DB_MAX, Math.max(NOISE_DB_MIN, Number.isFinite(value) ? value : NOISE_DB_DEFAULT)));
  if (db === NOISE_DB_DEFAULT) delete settings[NOISE_KEYS[kind].db];
  else settings[NOISE_KEYS[kind].db] = db;
  return db;
}

export function formatNoiseDb(db: number): string {
  return `${db > 0 ? '+' : ''}${db} dB`;
}

// Só pianos acústicos: categorias Grand Piano e Upright e as seções Grand
// Pianos e Upright da Premium (igual a BronzePedalNoise no iPad).
const NOISE_CATEGORY_IDS = new Set(['category-01', 'category-02']);
const NOISE_CATEGORY_NAMES = new Set(['grand piano', 'grand pianos', 'upright', 'upright piano', 'upright pianos']);
const NOISE_PREMIUM_SECTIONS = new Set(['grand pianos', 'grand piano', 'upright']);

export function noiseAcceptsSound(categoryId: string, categoryName: string, section: string | null | undefined): boolean {
  const name = categoryName.toLowerCase();
  if (NOISE_CATEGORY_IDS.has(categoryId) || NOISE_CATEGORY_NAMES.has(name)) return true;
  if (categoryId !== 'category-20' && name !== 'premium') return false;
  return NOISE_PREMIUM_SECTIONS.has((section ?? '').toLowerCase());
}

export function readAmpDepth(settings: Readonly<Record<string, unknown>>): number {
  const saved = Number(settings.noSensDepth);
  if (Number.isFinite(saved)) return Math.round(Math.min(100, Math.max(0, saved)));
  return settings.noVelocitySensitivity === true ? 0 : AMP_DEFAULT_DEPTH;
}

export function setAmpDepth(settings: Record<string, unknown>, value: number): number {
  const depth = Math.round(Math.min(100, Math.max(0, Number.isFinite(value) ? value : AMP_DEFAULT_DEPTH)));
  settings.noVelocitySensitivity = depth === 0;
  if (depth === 0 || depth === AMP_DEFAULT_DEPTH) delete settings.noSensDepth;
  else settings.noSensDepth = depth;
  return depth;
}

// A curva do amplificador começa em Middle (linear, não muda nada).
export function readAmpCurve(value: unknown): VelocityCurveSettings {
  return value && typeof value === 'object' && !Array.isArray(value)
    ? readVelocityCurveSettings(value)
    : velocityCurvePreset('middle');
}

// O que vai ao motor: fora dos pianos o Noise fica desligado, mesmo salvo ligado.
export function moduleNoiseEngineConfig(
  settings: Readonly<Record<string, unknown>>,
  available: { pedal: boolean; release: boolean },
): { pedal: boolean; pedalDb: number; release: boolean; releaseDb: number } {
  const pedal = readModuleNoise(settings, 'pedal');
  const release = readModuleNoise(settings, 'release');
  return {
    pedal: available.pedal && pedal.on, pedalDb: pedal.db,
    release: available.release && release.on, releaseDb: release.db,
  };
}

function noiseKnobMarkup(kind: ModuleNoiseKind, db: number): string {
  const progress = (db - NOISE_DB_MIN) / (NOISE_DB_MAX - NOISE_DB_MIN);
  return `
    <label class="module-effect-knob module-noise-volume-control"
      data-module-noise-volume-control="${kind}"
      style="--knob-accent:#3fd07a;--knob-angle:${-135 + progress * 270}deg;--knob-progress:${progress}"
      hidden>
      <span>${noiseLabel(kind)}</span>
      <input type="range" min="${NOISE_DB_MIN}" max="${NOISE_DB_MAX}" step="1" value="${db}"
        data-module-noise-volume="${kind}" aria-label="Volume do ${noiseLabel(kind)}"
        aria-valuetext="${formatNoiseDb(db)}">
      <output>${formatNoiseDb(db)}</output>
    </label>
  `;
}

// Toque liga/desliga; segurar abre o volume. Fora dos pianos fica apagado.
export function createModuleNoiseButtonsMarkup(
  settings: Readonly<Record<string, unknown>>,
  available: { pedal: boolean; release: boolean },
): string {
  return `<div class="module-noise-buttons" data-module-noise-buttons>
    ${(['pedal', 'release'] as const).map((kind) => {
      const noise = readModuleNoise(settings, kind);
      const on = available[kind] && noise.on;
      const [first, second] = noiseLabel(kind).split(' ');
      return `<button type="button" class="module-noise-button ${on ? 'is-on' : 'is-off'}" data-module-noise="${kind}"
          aria-pressed="${on}"${available[kind] ? '' : ' disabled'}
          aria-label="${noiseLabel(kind)} ${on ? 'ligado' : 'desligado'}">
          <span>${first}</span><span>${second}</span><strong>${on ? 'ON' : 'OFF'}</strong>
        </button>${noiseKnobMarkup(kind, noise.db)}`;
    }).join('')}
  </div>`;
}

export function createAmpDepthMarkup(depth: number): string {
  return `<div class="amp-depth-control">
    <span>Amplificador</span>
    <input type="range" min="0" max="100" step="1" value="${depth}" data-amp-depth aria-label="Amplificador">
    <output data-amp-depth-output>${depth}%</output>
    <p data-amp-depth-help>${depth === 0 ? 'Volume igual em qualquer toque' : 'Volume segue o velocity'}</p>
  </div>`;
}
