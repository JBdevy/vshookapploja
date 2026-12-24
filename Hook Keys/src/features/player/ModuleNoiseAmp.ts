import { readVelocityCurveSettings, velocityCurvePreset, type VelocityCurveSettings } from './VelocityCurveView';

// Pedal Noise, Release Noise e Amp: os mesmos campos e padrões do iPad
// (BronzeModulePerformance), para o preset valer igual nas duas plataformas.

export type ModuleNoiseKind = 'pedal' | 'release' | 'felt';

export const NOISE_DB_MIN = -40;
export const NOISE_DB_MAX = 12;
// Volume padrão de cada um: Pedal Noise -21 dB, Release Noise -33 dB e Felt -14 dB.
const NOISE_DB_DEFAULTS: Record<ModuleNoiseKind, number> = { pedal: -21, release: -33, felt: -14 };
export function noiseDbDefault(kind: ModuleNoiseKind): number {
  return NOISE_DB_DEFAULTS[kind];
}
// Amp: % do amplificador que segue o velocity. 0% = toda nota no mesmo volume
// (o antigo No Sens), 50% = linear (padrão), 100% = curva SF2.
export const AMP_DEFAULT_DEPTH = 50;

const NOISE_KEYS: Record<ModuleNoiseKind, { on: string; db: string; label: string }> = {
  pedal: { on: 'pedalNoise', db: 'pedalNoiseDb', label: 'Pedal Noise' },
  release: { on: 'releaseNoise', db: 'releaseNoiseDb', label: 'Release Noise' },
  // Felt: o feltro do martelo (amostra fixa do app), com o mesmo ON/OFF e knob de volume dos ruídos.
  felt: { on: 'felt', db: 'feltDb', label: 'Felt' },
};
// Re-pedaling: pedal pisado com a nota ainda caindo no release a prende de onde está. Vem ligado;
// só desligado fica salvo (`rePedaling: false`).
export function readRePedaling(settings: Readonly<Record<string, unknown>>): boolean {
  return settings.rePedaling !== false;
}

export function toggleRePedaling(settings: Record<string, unknown>): void {
  if (readRePedaling(settings)) settings.rePedaling = false;
  else delete settings.rePedaling;
}

export type ModuleNoiseAvailability = { pedal: boolean; release: boolean; felt: boolean };

export function isModuleNoiseKind(value: unknown): value is ModuleNoiseKind {
  return value === 'pedal' || value === 'release' || value === 'felt';
}

export function noiseLabel(kind: ModuleNoiseKind): string {
  return NOISE_KEYS[kind].label;
}

/** O volume de Pedal Noise, Release Noise e Felt pertence ao módulo: trocar de timbre não mexe nele.
 * O ON/OFF dos quatro (Re-Pedaling incluso) segue o resto do Settings: o timbre novo e o Reset voltam ao
 * padrão, que é ligado. Devolve só os volumes que o módulo já tem. */
export function moduleNoiseSettings(settings: Readonly<Record<string, unknown>>): Record<string, unknown> {
  const kept: Record<string, unknown> = {};
  for (const { db } of Object.values(NOISE_KEYS)) {
    if (db in settings) kept[db] = settings[db];
  }
  return kept;
}

export function readModuleNoise(settings: Readonly<Record<string, unknown>>, kind: ModuleNoiseKind): { on: boolean; db: number } {
  const keys = NOISE_KEYS[kind];
  const db = Number(settings[keys.db]);
  return {
    // Vem ligado (igual ao Re-Pedaling): só o desligado fica salvo (`false`).
    on: settings[keys.on] !== false,
    db: Number.isFinite(db) ? Math.round(Math.min(NOISE_DB_MAX, Math.max(NOISE_DB_MIN, db))) : noiseDbDefault(kind),
  };
}

export function toggleModuleNoise(settings: Record<string, unknown>, kind: ModuleNoiseKind): void {
  const key = NOISE_KEYS[kind].on;
  if (settings[key] !== false) settings[key] = false;
  else delete settings[key];
}

export function setModuleNoiseDb(settings: Record<string, unknown>, kind: ModuleNoiseKind, value: number): number {
  const db = Math.round(Math.min(NOISE_DB_MAX, Math.max(NOISE_DB_MIN, Number.isFinite(value) ? value : noiseDbDefault(kind))));
  if (db === noiseDbDefault(kind)) delete settings[NOISE_KEYS[kind].db];
  else settings[NOISE_KEYS[kind].db] = db;
  return db;
}

/** Mesma tecla de novo: só o módulo Organ usa o modo 1 (não soa nada enquanto o pedal de sustain ainda segura
 * a nota). Todos os timbres, inclusive os da categoria Organ da biblioteca, usam o modo 2: cada tecla é mono
 * sobre ela mesma, a voz anterior para e a nova soa. */
export const SAME_KEY_ORGAN_MODULE = 1;
export const SAME_KEY_MONO_ON_ITSELF = 2;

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

// Felt vale onde há Pedal/Release Noise e também na Premium > Especiales (igual a BronzeFelt no iPad).
export function feltAcceptsSound(categoryId: string, categoryName: string, section: string | null | undefined): boolean {
  if (noiseAcceptsSound(categoryId, categoryName, section)) return true;
  if (categoryId !== 'category-20' && categoryName.toLowerCase() !== 'premium') return false;
  return (section ?? '').toLowerCase() === 'especiales';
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
  available: ModuleNoiseAvailability,
): { pedal: boolean; pedalDb: number; release: boolean; releaseDb: number; felt: boolean; feltDb: number; rePedaling: boolean } {
  const pedal = readModuleNoise(settings, 'pedal');
  const release = readModuleNoise(settings, 'release');
  const felt = readModuleNoise(settings, 'felt');
  return {
    pedal: available.pedal && pedal.on, pedalDb: pedal.db,
    release: available.release && release.on, releaseDb: release.db,
    felt: available.felt && felt.on, feltDb: felt.db,
    rePedaling: readRePedaling(settings),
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
  available: ModuleNoiseAvailability,
): string {
  const rePedaling = readRePedaling(settings);
  return `<div class="module-noise-buttons" data-module-noise-buttons>
    <button type="button" class="module-noise-button ${rePedaling ? 'is-on' : 'is-off'}" data-module-repedal
        aria-pressed="${rePedaling}" aria-label="Re Pedaling ${rePedaling ? 'ligado' : 'desligado'}">
        <span>Re</span><span>Pedaling</span><strong>${rePedaling ? 'ON' : 'OFF'}</strong>
      </button>
    ${(['pedal', 'release', 'felt'] as const).map((kind) => {
      const noise = readModuleNoise(settings, kind);
      const on = available[kind] && noise.on;
      const [first, second = ''] = noiseLabel(kind).split(' ');
      return `<button type="button" class="module-noise-button ${on ? 'is-on' : 'is-off'}" data-module-noise="${kind}"
          aria-pressed="${on}"${available[kind] ? '' : ' disabled'}
          aria-label="${noiseLabel(kind)} ${on ? 'ligado' : 'desligado'}">
          <span>${first}</span>${second ? `<span>${second}</span>` : ''}<strong>${on ? 'ON' : 'OFF'}</strong>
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
