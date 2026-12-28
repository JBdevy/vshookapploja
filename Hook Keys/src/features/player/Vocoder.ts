import type { FixedSoundDefinition, SoundCatalogCategory } from '../sound-library/SoundCatalog';

/**
 * Vocoder de um módulo, com os mesmos campos e unidades do Swift (BronzeVocoder): fica em
 * `settings.vocoder` e vai no preset, nos favoritos e no backup.
 */
export interface ModuleVocoderSettings {
  bands: 16 | 32;
  /** 0 Saw, 1 Pulse, 2 preset do Bronze Synth, 3 timbre da biblioteca, 4 em diante os timbres prontos. */
  carrier: number;
  synthPreset: number;
  synth?: Record<string, unknown>;
  voice: number;
  formant: number;
  attack: number;
  release: number;
  consonants: number;
  mix: number;
  gate: number;
  ensemble: number;
  isolate: boolean;
}

export type VocoderParameter = 'voice' | 'gate' | 'formant' | 'attack' | 'release' | 'consonants' | 'mix' | 'ensemble';

export const VOCODER_NAME = 'Vocoder';
export const VOCODER_COLOR = '#d62f2f';
export const VOCODER_SYNTH_CARRIER = 2;
export const VOCODER_LIBRARY_CARRIER = 3;
export const VOCODER_CLASSIC_CARRIER = 4;
export const VOCODER_GATE_OFF = -80;
const LAST_CARRIER = 13;

export interface VocoderParameterDefinition {
  key: VocoderParameter;
  label: string;
  min: number;
  max: number;
  initial: number;
  step: number;
}

/** A ordem é a da tela (a mesma do iPad). */
export const VOCODER_PARAMETERS: readonly VocoderParameterDefinition[] = [
  { key: 'voice', label: 'Voz', min: -24, max: 24, initial: 0, step: 0.1 },
  { key: 'gate', label: 'Gate', min: VOCODER_GATE_OFF, max: 0, initial: -52, step: 0.5 },
  { key: 'formant', label: 'Formant', min: -12, max: 12, initial: 0, step: 0.1 },
  { key: 'attack', label: 'Attack', min: 1, max: 100, initial: 4, step: 0.1 },
  { key: 'release', label: 'Release', min: 5, max: 1_000, initial: 28, step: 0.1 },
  { key: 'consonants', label: 'Consoantes', min: 0, max: 1, initial: 0.5, step: 0.001 },
  { key: 'mix', label: 'Mix', min: 0, max: 1, initial: 1, step: 0.001 },
  { key: 'ensemble', label: 'Ensemble', min: 0, max: 1, initial: 0.6, step: 0.001 },
];

export const VOCODER_EFFECT_RANGES: Readonly<Record<string, readonly [number, number]>> = Object.fromEntries(
  VOCODER_PARAMETERS.map(({ key, min, max }) => [`vocoder:${key}`, [min, max] as const]),
);

export interface VocoderTimbre {
  name: string;
  carrier: number;
  bands: 16 | 32;
  formant: number;
  attack: number;
  release: number;
  consonants: number;
  ensemble: number;
}

const timbre = (name: string, carrier: number, bands: 16 | 32, formant: number, attack: number, release: number,
  consonants: number, ensemble: number): VocoderTimbre => ({ name, carrier, bands, formant, attack, release, consonants, ensemble });

export const VOCODER_TIMBRES: readonly VocoderTimbre[] = [
  timbre('Clássico', 4, 32, 0, 4, 28, 0.5, 0.6),
  timbre('Coral', 5, 32, 0, 12, 70, 0.3, 0.9),
  timbre('Cordas', 6, 32, 0, 8, 90, 0.35, 1),
  timbre('Eletro', 7, 16, 0, 2, 22, 0.6, 0.15),
  timbre('Talk Box', 8, 32, 0, 2, 18, 0.4, 0),
  timbre('Robô', 9, 16, 0, 1, 12, 0.5, 0),
  timbre('Grave', 10, 32, -4, 4, 35, 0.5, 0.4),
  timbre('Cristal', 11, 32, 3, 4, 60, 0.6, 0.7),
  timbre('Sussurro', 12, 32, 0, 3, 30, 0.8, 0.5),
  timbre('Vintage', 13, 16, 0, 6, 40, 0.5, 0.5),
  timbre('Saw', 0, 32, 0, 4, 28, 0.5, 0),
  timbre('Pulse', 1, 32, 0, 4, 28, 0.5, 0),
];

function isRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

export function hasVocoder(settings: Readonly<Record<string, unknown>> | null | undefined): boolean {
  return isRecord(settings?.vocoder);
}

export function readModuleVocoderSettings(value: unknown): ModuleVocoderSettings {
  const source = isRecord(value) ? value : {};
  const read = (key: VocoderParameter): number => {
    const { min, max, initial } = VOCODER_PARAMETERS.find((item) => item.key === key)!;
    const saved = source[key];
    return typeof saved === 'number' && Number.isFinite(saved) ? Math.min(max, Math.max(min, saved)) : initial;
  };
  const synth = isRecord(source.synth) && Array.isArray(source.synth.catPatch) ? source.synth : undefined;
  const saved = typeof source.carrier === 'number' && Number.isInteger(source.carrier)
    && source.carrier >= 0 && source.carrier <= LAST_CARRIER ? source.carrier : VOCODER_CLASSIC_CARRIER;
  return {
    bands: typeof source.bands === 'number' && source.bands <= 16 ? 16 : 32,
    carrier: saved === VOCODER_SYNTH_CARRIER && !synth ? VOCODER_CLASSIC_CARRIER : saved,
    synthPreset: typeof source.synthPreset === 'number' && Number.isFinite(source.synthPreset)
      ? Math.max(0, Math.round(source.synthPreset)) : 0,
    ...(synth ? { synth } : {}),
    voice: read('voice'),
    formant: read('formant'),
    attack: read('attack'),
    release: read('release'),
    consonants: read('consonants'),
    mix: read('mix'),
    gate: read('gate'),
    ensemble: read('ensemble'),
    isolate: source.isolate === true,
  };
}

/** Timbre pronto: troca a onda e os knobs que fazem o som dele. Voz, Gate, Mix e Isolador ficam como estão. */
export function applyVocoderTimbre(settings: ModuleVocoderSettings, item: VocoderTimbre): void {
  const { name: _name, ...sound } = item;
  Object.assign(settings, sound);
}

/** Reset da página: volta ao início, mas quem usa um timbre da biblioteca continua com ele. */
export function resetVocoder(settings: ModuleVocoderSettings): ModuleVocoderSettings {
  const initial = readModuleVocoderSettings({});
  if (settings.carrier === VOCODER_LIBRARY_CARRIER) initial.carrier = VOCODER_LIBRARY_CARRIER;
  return initial;
}

export function formatVocoderValue(key: string, value: number): string {
  if (key === 'gate' && value <= VOCODER_GATE_OFF) return 'OFF';
  if (key === 'voice' || key === 'gate') return `${value.toFixed(1)} dB`;
  if (key === 'formant') return `${value < 0 ? '' : '+'}${value.toFixed(1)} st`;
  if (key === 'attack' || key === 'release') {
    return value >= 1_000 ? `${(value / 1_000).toFixed(1)} s` : `${Math.round(value)} ms`;
  }
  return `${Math.round(value * 100)}%`;
}

export interface VocoderLibrarySection {
  id: string;
  name: string;
  color: string;
  sounds: readonly FixedSoundDefinition[];
}

/** Timbres da biblioteca que servem para o Vocoder: só Synth, Synth Pad e Lead. */
export function vocoderLibrarySections(categories: readonly SoundCatalogCategory[]): VocoderLibrarySection[] {
  return ['synth', 'synth pad', 'lead'].flatMap((name) => {
    const found = categories.filter((category) => category.name.trim().toLowerCase() === name);
    const first = found[0];
    return first ? [{ id: first.id, name: first.name, color: first.color, sounds: found.flatMap(({ sounds }) => sounds) }] : [];
  });
}

export function vocoderAcceptsSound(categories: readonly SoundCatalogCategory[], soundId: string | null | undefined): boolean {
  return Boolean(soundId) && vocoderLibrarySections(categories).some(({ sounds }) => sounds.some(({ id }) => id === soundId));
}

/** Pico das bandas em altura de barra: -48 dB embaixo, 0 dB em cima. */
export function vocoderBarHeight(level: number): number {
  return level > 0 ? Math.max(0, Math.min(1, 1 + (20 * Math.log10(level)) / 48)) : 0;
}
