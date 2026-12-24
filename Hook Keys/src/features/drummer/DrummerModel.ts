// Bronze Drummer (Windows e macOS antigo): os mesmos tipos do BronzeDrummer.swift, com o mesmo JSON.
// Kits, kits salvos e presets ficam no mesmo formato que o Mac/iPad grava, então o backup
// (chave appleDrummer) vai e volta entre as plataformas sem conversão.
import packManifest from '../../../ios/App/App/BronzeDrummer/pack.json';
import factoryPresetFile from '../../../ios/App/App/BronzeDrummer/presets.json';

export type DrummerFamily = 'kick' | 'snare' | 'hihat' | 'tom' | 'floortom' | 'cymbal' | 'percussion';
export const DRUMMER_FAMILIES: readonly DrummerFamily[] = ['kick', 'snare', 'hihat', 'tom', 'floortom', 'cymbal', 'percussion'];
export const FAMILY_TITLES: Record<DrummerFamily, string> = {
  kick: 'Kick', snare: 'Snare', hihat: 'Hihat', tom: 'Tom', floortom: 'Surdo', cymbal: 'Cymbals', percussion: 'FX Percussion',
};
const IMAGE_COUNT = 15;

export type DrumSize = 'Tom 8' | 'Tom 10' | 'Tom 12' | 'Surdo 14' | 'Surdo 16' | 'Ride' | 'Crash' | 'China-Splash';
const DRUM_SIZES: readonly DrumSize[] = ['Tom 8', 'Tom 10', 'Tom 12', 'Surdo 14', 'Surdo 16', 'Ride', 'Crash', 'China-Splash'];
export function readDrumSize(raw: unknown): DrumSize | undefined {
  if (typeof raw !== 'string') return undefined;
  if ((DRUM_SIZES as readonly string[]).includes(raw)) return raw as DrumSize;
  // China e Splash (separados antes) viraram China-Splash; o Tom 13 saiu.
  return raw === 'China' || raw === 'Splash' ? 'China-Splash' : raw.startsWith('Surdo') ? 'Surdo 14' : 'Tom 12';
}
export function sizeFamily(size: DrumSize): DrummerFamily {
  return size.startsWith('Surdo') ? 'floortom' : size === 'Ride' || size === 'Crash' || size === 'China-Splash' ? 'cymbal' : 'tom';
}
export function sizeKey(size: DrumSize): number {
  return ({ 'Tom 8': 50, 'Tom 10': 48, 'Tom 12': 47, 'Surdo 14': 45, 'Surdo 16': 43 } as Record<string, number>)[size] ?? 49;
}
export function sizeTitle(size: DrumSize): string {
  return ({ 'Tom 8': 'Tom 1', 'Tom 10': 'Tom 2', 'Tom 12': 'Tom 3', 'Surdo 14': 'Tom 4', 'Surdo 16': 'Tom 5' } as Record<string, string>)[size] ?? size;
}
function sizeInches(size: DrumSize): number | null {
  return ({ 'Tom 8': 8, 'Tom 10': 10, 'Tom 12': 12, 'Surdo 14': 14, 'Surdo 16': 16 } as Record<string, number>)[size] ?? null;
}
function sizesOf(family: DrummerFamily): DrumSize[] { return DRUM_SIZES.filter((size) => sizeFamily(size) === family); }
function standardSize(family: DrummerFamily): DrumSize | undefined {
  return family === 'tom' ? 'Tom 8' : family === 'floortom' ? 'Surdo 14' : family === 'cymbal' ? 'Crash' : undefined;
}

// ---- Catálogo -----------------------------------------------------------------

export interface DrummerPiece { key: string; name: string; electronic: boolean; wave: boolean; acousticIndex: number; sideStick: boolean }
export interface PackFile { key: string; size: number }
export const PACK_PREFIX = '22-Bronze Drummer/';
export const PACK: { version: number; files: PackFile[] } = packManifest as { version: number; files: PackFile[] };
export const PACK_TOTAL_BYTES = PACK.files.reduce((sum, file) => sum + file.size, 0);
const RENAMED_KEYS: Record<string, string> = {
  '22-Bronze Drummer/Snare/Bronze Snare LD 14x5.sf2': '22-Bronze Drummer/Snare/Snare LD 14x5.sf2',
};

function inches(name: string): number[] | null {
  const tokens = name.split(' ').filter(Boolean);
  for (const token of [...tokens].reverse()) {
    const parts = token.split('x');
    if (parts.length === 2 && parts[0] !== '' && parts[1] !== '' && !Number.isNaN(Number(parts[0])) && !Number.isNaN(Number(parts[1]))) {
      return [Number(parts[0]), Number(parts[1])];
    }
  }
  const last = tokens[tokens.length - 1];
  if (last !== undefined && tokens.length > 1) {
    const head = last.split('_')[0] ?? '';
    const number = head === '' ? NaN : Number(head);
    if (!Number.isNaN(number) && number <= 40) return [number];
  }
  return null;
}

const collator = new Intl.Collator(undefined, { numeric: true, sensitivity: 'base' });
function sortPieces(pieces: DrummerPiece[]): DrummerPiece[] {
  return pieces.map((piece, offset) => ({ piece, offset })).sort((a, b) => {
    const left = a.piece, right = b.piece;
    if (left.electronic !== right.electronic) return left.electronic ? 1 : -1;
    if (left.electronic) return a.offset - b.offset;
    const ls = inches(left.name), rs = inches(right.name);
    if (JSON.stringify(ls) !== JSON.stringify(rs)) {
      if (!ls) return 1;
      if (!rs) return -1;
      for (let i = 0; i < Math.min(ls.length, rs.length); i++) if (ls[i] !== rs[i]) return ls[i]! - rs[i]!;
      return ls.length - rs.length;
    }
    const byName = collator.compare(left.name, right.name);
    return byName === 0 ? a.offset - b.offset : byName;
  }).map(({ piece }) => piece);
}

const FOLDERS: Map<string, DrummerPiece[]> = (() => {
  const grouped = new Map<string, string[]>();
  for (const file of PACK.files) {
    if (!file.key.startsWith(PACK_PREFIX)) continue;
    const rest = file.key.slice(PACK_PREFIX.length);
    const slash = rest.indexOf('/');
    if (slash <= 0) continue;
    const folder = rest.slice(0, slash);
    grouped.set(folder, [...(grouped.get(folder) ?? []), file.key]);
  }
  const folders = new Map<string, DrummerPiece[]>();
  for (const [folder, keys] of grouped) {
    let acoustic = 0;
    const pieces = keys.map((key) => {
      const file = key.slice(key.lastIndexOf('/') + 1);
      const name = file.replace(/\.[^.]+$/, '');
      const electronic = name.startsWith('Bronze ') || (folder === 'Toms' && ['808', 'LD', 'SDV'].includes(name))
        || (folder === 'Snare' && name === 'Snare LD');
      const sideStick = name.toLowerCase().replace(/ /g, '').includes('sidestick');
      const piece = { key, name, electronic, wave: file.toLowerCase().endsWith('.wav'), acousticIndex: acoustic, sideStick };
      if (!electronic && !sideStick) acoustic += 1;
      return piece;
    });
    folders.set(folder, sortPieces(pieces));
  }
  return folders;
})();

function folderOf(family: DrummerFamily, size: DrumSize | undefined): string {
  switch (family) {
    case 'kick': return 'Kick';
    case 'snare': return 'Snare';
    case 'hihat': return 'Hihat';
    case 'tom': case 'floortom': return 'Toms';
    case 'percussion': return 'FX- Percussion';
    case 'cymbal': return size === 'Ride' ? 'Ride' : size === 'China-Splash' ? 'China-Splash' : 'Crash';
  }
}
export function catalogPieces(family: DrummerFamily, size?: DrumSize): DrummerPiece[] {
  return FOLDERS.get(folderOf(family, size)) ?? [];
}

export function pieceImage(piece: DrummerPiece, family: DrummerFamily): string {
  if (family === 'percussion') {
    const name = piece.name.toLowerCase();
    const own: [string, string][] = [['claves', 'fx-claves'], ['cowbell', 'fx-cowbell'], ['djemb', 'fx-djembe'],
      ['jamblock', 'fx-jamblock'], ['tamb', 'fx-tamb'], ['bongo', 'fx-bongo'], ['conga', 'fx-conga'],
      ['carilh', 'fx-carrilhao'], ['carrilh', 'fx-carrilhao'], ['timbale', 'fx-timbale'], ['timbal', 'fx-timbau'],
      ['timbau', 'fx-timbau'], ['clap', 'fx-clap'], ['bacurinha', 'fx-bacurinha']];
    return own.find(([prefix]) => name.startsWith(prefix))?.[1] ?? 'fx-pad';
  }
  if (family === 'snare' && piece.sideStick) return 'snare-sidestick';
  if (piece.electronic) {
    return family === 'kick' ? 'kick-electronic' : family === 'snare' ? 'snare-electronic'
      : family === 'tom' || family === 'floortom' ? 'tom-electronic' : 'cymbal-electronic';
  }
  return `${family}-${String((piece.acousticIndex % IMAGE_COUNT) + 1).padStart(2, '0')}`;
}

// ---- Canais -------------------------------------------------------------------

export type DrummerCategory = 'Kick' | 'Snare 1' | 'Hihat' | 'Tom 1' | 'Tom 2' | 'Tom 3' | 'Surdo 1' | 'Surdo 2'
  | 'Extra 1' | 'Extra 2' | 'Extra 3' | 'FX 2' | 'FX 3' | 'HiHat Pedal';
export const CATEGORIES: readonly DrummerCategory[] = ['Kick', 'Snare 1', 'Hihat', 'Tom 1', 'Tom 2', 'Tom 3', 'Surdo 1', 'Surdo 2',
  'Extra 1', 'Extra 2', 'Extra 3', 'FX 2', 'FX 3'];
const RENAMED_CATEGORIES: Record<string, DrummerCategory> = {
  'Tom 4': 'Surdo 1', Surdo: 'Surdo 1', Extra: 'FX 2', FX: 'FX 3', 'Snare 2': 'FX 2', 'Cymbal 3': 'FX 3',
  'Cymbal 1': 'Extra 1', 'Cymbal 2': 'Extra 2', 'FX 1': 'Extra 3',
};
export function readCategory(raw: unknown): DrummerCategory | undefined {
  if (typeof raw !== 'string') return undefined;
  if (RENAMED_CATEGORIES[raw]) return RENAMED_CATEGORIES[raw];
  return [...CATEGORIES, 'HiHat Pedal'].includes(raw as DrummerCategory) ? raw as DrummerCategory : undefined;
}
export function categoryTitle(category: DrummerCategory): string {
  return ({ 'FX 2': 'FX 1', 'FX 3': 'FX 2', 'Surdo 1': 'Tom 4', 'Surdo 2': 'Tom 5' } as Record<string, string>)[category] ?? category;
}
function isExtra(category: DrummerCategory): boolean {
  return ['Extra 1', 'Extra 2', 'Extra 3', 'FX 2', 'FX 3'].includes(category);
}
function categoryFamily(category: DrummerCategory): DrummerFamily | undefined {
  switch (category) {
    case 'Kick': return 'kick';
    case 'Snare 1': return 'snare';
    case 'Hihat': case 'HiHat Pedal': return 'hihat';
    case 'Tom 1': case 'Tom 2': case 'Tom 3': return 'tom';
    case 'Surdo 1': case 'Surdo 2': return 'floortom';
    default: return undefined;
  }
}
function allowedFamilies(category: DrummerCategory): DrummerFamily[] {
  if (isExtra(category)) return [...DRUMMER_FAMILIES];
  const family = categoryFamily(category);
  return family ? [family] : [];
}
export interface PieceType { family: DrummerFamily; size?: DrumSize; id: string; title: string }
export function pieceTypes(category: DrummerCategory): PieceType[] {
  return allowedFamilies(category).flatMap((family): PieceType[] => {
    const sizes = sizesOf(family);
    return sizes.length === 0 ? [{ family, id: family, title: FAMILY_TITLES[family] }]
      : sizes.map((size) => ({ family, size, id: size, title: sizeTitle(size) }));
  });
}
function extraDefaultFamily(category: DrummerCategory): DrummerFamily {
  return category === 'FX 2' || category === 'FX 3' ? 'percussion' : 'cymbal';
}
function defaultSize(category: DrummerCategory): DrumSize | undefined {
  return ({ 'Tom 1': 'Tom 8', 'Tom 2': 'Tom 10', 'Tom 3': 'Tom 12', 'Surdo 1': 'Surdo 14', 'Surdo 2': 'Surdo 16',
    'Extra 1': 'Crash', 'Extra 2': 'Ride', 'Extra 3': 'China-Splash' } as Record<string, DrumSize>)[category];
}
function defaultPiece(category: DrummerCategory): number { return category === 'FX 3' ? 1 : 0; }

export type Articulation = 'normal' | 'hihatOpen' | 'hihatSemiOpen' | 'hihatClosed';
export const HIHAT_KEYS: Record<Exclude<Articulation, 'normal'>, number> = { hihatClosed: 42, hihatSemiOpen: 44, hihatOpen: 46 };
export function articulationTitle(articulation?: Articulation): string | null {
  return articulation === 'hihatClosed' ? 'Close' : articulation === 'hihatSemiOpen' ? 'Semi-open' : articulation === 'hihatOpen' ? 'Open' : null;
}

export interface DrummerEnvelope {
  enabled: boolean; attackMs: number; decayMs: number; sustainDb: number; sustainTimeMs: number; releaseMs: number; pitch?: number;
}
export const ENVELOPE_RANGES = {
  attackMs: [0, 1000], decayMs: [1, 5000], sustainTimeMs: [0, 5000], releaseMs: [1, 10000],
} as const;
export function defaultEnvelope(): DrummerEnvelope {
  return { enabled: true, attackMs: 0, decayMs: 320, sustainDb: -5, sustainTimeMs: 30, releaseMs: 2000 };
}
export function factoryEnvelope(): DrummerEnvelope {
  return { enabled: true, attackMs: 0, decayMs: 34, sustainDb: 0, sustainTimeMs: 52, releaseMs: 645, pitch: 0 };
}
export function pitchText(value: number): string {
  return Math.abs(value) < 0.05 ? '0.0 st' : `${value > 0 ? '+' : ''}${value.toFixed(1)} st`;
}
function timeText(ms: number): string {
  return ms >= 1000 ? `${(ms / 1000).toFixed(2)} s` : ms < 10 ? `${ms.toFixed(1)} ms` : `${ms.toFixed(0)} ms`;
}
export function envelopeText(envelope: DrummerEnvelope, parameter: 'attack' | 'decay' | 'sustainLevel' | 'sustainTime' | 'release'): string {
  switch (parameter) {
    case 'attack': return timeText(envelope.attackMs);
    case 'decay': return timeText(envelope.decayMs);
    case 'sustainLevel': return envelope.sustainDb <= -59.5 ? '−∞ dB' : `${envelope.sustainDb.toFixed(2)} dB`;
    case 'sustainTime': return timeText(envelope.sustainTimeMs);
    case 'release': return timeText(envelope.releaseMs);
  }
}

export const VELOCITY_MODES = ['Soft', 'Middle', 'Hard', 'Fixed', 'User'];
const VELOCITY_PRESETS = [[0, 16, 44, 84, 127], [0, 32, 64, 96, 127], [0, 52, 84, 108, 127]];
export const VELOCITY_GRID = [0, 32, 64, 96, 127];
export interface DrummerVelocity { mode: number; userCurve: number[]; userInputs: number[]; fixed: number; ceiling: number; inverted?: boolean }
export function defaultVelocity(): DrummerVelocity {
  return { mode: 1, userCurve: [0, 32, 64, 96, 127], userInputs: [...VELOCITY_GRID], fixed: 100, ceiling: 127 };
}
export function velocityPoints(velocity: DrummerVelocity): number[] {
  return velocity.mode < 3 ? VELOCITY_PRESETS[velocity.mode]! : velocity.mode === 3 ? Array(5).fill(velocity.fixed) : velocity.userCurve;
}
export function velocityInputs(velocity: DrummerVelocity): number[] {
  return velocity.mode === 4 ? velocity.userInputs : VELOCITY_GRID;
}
/** Velocity que chega do controlador → velocity que toca a peça. */
export function applyVelocity(velocity: DrummerVelocity, incoming: number): number {
  const value = Math.min(127, Math.max(1, incoming));
  const y = velocityPoints(velocity), x = velocityInputs(velocity);
  let result = y[4]!;
  if (velocity.mode === 3) result = velocity.fixed;
  else {
    for (let i = 0; i < 4; i++) {
      if (value <= x[i + 1]!) {
        const span = Math.max(1, x[i + 1]! - x[i]!);
        result = y[i]! + (y[i + 1]! - y[i]!) * Math.max(0, value - x[i]!) / span;
        break;
      }
    }
  }
  // Swift arredonda .5 para longe do zero; aqui os valores são sempre positivos.
  return Math.min(velocity.ceiling, Math.max(1, Math.round(result)));
}

export interface DrummerMapping {
  id: string; kind: 'note' | 'cc'; number: number; channel: number; velocity: DrummerVelocity; articulation?: Articulation;
}
export const MAPPING_LIMIT = 3;
export function newUUID(): string { return crypto.randomUUID().toUpperCase(); }
export function noteName(note: number): string {
  return ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'][note % 12]! + String(Math.floor(note / 12) - 2);
}
export function mappingTitle(map: DrummerMapping): string {
  const base = map.kind === 'note' ? `Note ${map.number} · ${noteName(map.number)}` : `CC ${map.number}`;
  const extra = articulationTitle(map.articulation);
  return extra ? `${base} · ${extra}` : base;
}
export function mappingChannelText(map: DrummerMapping): string { return map.channel === 0 ? 'Todos os canais' : `Canal ${map.channel}`; }
export function sameSource(a: DrummerMapping, b: DrummerMapping): boolean {
  return a.kind === b.kind && a.number === b.number && a.channel === b.channel;
}

// Efeitos: o mesmo JSON do BronzeNativeSession.swift.
export interface EqBand { type: number; frequency: number; gain: number; quality: number; cutStages: number }
export interface Equalizer { enabled: boolean; bands: EqBand[] }
export interface Processor { enabled: boolean; values: number[]; vinylEnabled: boolean }
export interface Reverb { enabled: boolean; impulse: number; mixes: number[]; decays: number[]; lowCutHz?: number; modulation?: number }
export interface Delay { enabled: boolean; sync: boolean; division: number; milliseconds: number; feedback: number; mix: number }
export const REVERB_NAMES = ['Room 1', 'Room 2', 'Hall 1', 'Hall 2', 'Shimmer'];
export const DELAY_DIVISIONS = ['1/1', '1/2', '1/4', '1/8', '1/16', '1/8 D', '1/8 T'];
export const DELAY_MULTIPLIERS = [4, 2, 1, 0.5, 0.25, 0.75, 1 / 3];
export const COMPRESSOR_PARAMETERS = [
  { name: 'Threshold', min: -60, max: 0, initial: -18, unit: 'decibels' },
  { name: 'Ratio', min: 1, max: 20, initial: 4, unit: 'ratio' },
  { name: 'Attack', min: 1, max: 250, initial: 10, unit: 'milliseconds' },
  { name: 'Release', min: 5, max: 3000, initial: 160, unit: 'milliseconds' },
  { name: 'Gain', min: -24, max: 24, initial: 0, unit: 'decibels' },
  { name: 'Mix', min: 0, max: 1, initial: 1, unit: 'percent' },
] as const;
export function defaultEqualizer(): Equalizer {
  const band = (frequency: number, type = 2): EqBand => ({ type, frequency, gain: 0, quality: 0.7071, cutStages: 1 });
  return { enabled: false, bands: [band(80, 1), band(250), band(1000), band(4000), band(12000, 3)] };
}
export function kitEqualizer(): Equalizer {
  const equalizer = defaultEqualizer();
  equalizer.enabled = true;
  equalizer.bands[0]!.cutStages = 2;
  equalizer.bands[4]!.cutStages = 2;
  return equalizer;
}
export function defaultCompressor(): Processor {
  return { enabled: false, values: COMPRESSOR_PARAMETERS.map((parameter) => parameter.initial), vinylEnabled: true };
}
export function defaultReverb(): Reverb { return { enabled: false, impulse: 0, mixes: Array(5).fill(0.2), decays: Array(5).fill(1) }; }
export function defaultDelay(): Delay { return { enabled: false, sync: false, division: 2, milliseconds: 500, feedback: 0.35, mix: 0.25 }; }

// Fader: 1 = 0 dB, como o BronzeModuleGain do Swift.
export function faderDecibels(value: number): number { return value <= 0 ? -90 : 36 * value - 36; }
export function faderValue(decibels: number): number { return Math.min(1, Math.max(0, (decibels + 36) / 36)); }

export interface DrummerChannel {
  name: string;
  category?: DrummerCategory;
  extraFamily?: DrummerFamily;
  size?: DrumSize;
  piece: number;
  pieceKey?: string;
  volume: number;
  pan?: number;
  enabled: boolean;
  envelope: DrummerEnvelope;
  presetNames?: Record<string, string>;
  mappings?: DrummerMapping[];
  equalizer: Equalizer;
  compressor: Processor;
  reverb: Reverb;
  delay: Delay;
}

export function newChannel(name: string, category: DrummerCategory | undefined, piece = 0, volume = faderValue(-6)): DrummerChannel {
  return {
    name, ...(category && { category }), piece, volume, enabled: true, envelope: defaultEnvelope(),
    equalizer: defaultEqualizer(), compressor: defaultCompressor(), reverb: defaultReverb(), delay: defaultDelay(),
  };
}

export function channelFamily(channel: DrummerChannel): DrummerFamily | undefined {
  const category = channel.category;
  if (!category) return undefined;
  const allowed = allowedFamilies(category);
  if (allowed.length <= 1) return categoryFamily(category);
  if (channel.extraFamily && allowed.includes(channel.extraFamily)) return channel.extraFamily;
  return extraDefaultFamily(category);
}
export function isMonophonic(channel: DrummerChannel): boolean {
  const family = channelFamily(channel);
  return family === 'kick' || family === 'snare' || family === 'tom' || family === 'floortom';
}
/** Batidas da mesma peça no motor: 2 mono (Kick, Snare, Toms), 1 quatro vozes por nota (FX Percussion), 0 livre (pratos e hihat). */
export function strikeMode(channel: DrummerChannel): 0 | 1 | 2 {
  if (isMonophonic(channel)) return 2;
  return channelFamily(channel) === 'percussion' ? 1 : 0;
}
export function channelDrumSize(channel: DrummerChannel): DrumSize | undefined {
  const family = channelFamily(channel);
  if (!family || sizesOf(family).length === 0) return undefined;
  let chosen: DrumSize | undefined;
  if (channel.size && sizeFamily(channel.size) === family) chosen = channel.size;
  else {
    const standard = channel.category ? defaultSize(channel.category) : undefined;
    chosen = standard && sizeFamily(standard) === family ? standard : standardSize(family);
  }
  if (!chosen) return undefined;
  // Toms eletrônicos (808, LD, SDV) só têm um surdo: o tom 4, que aparece como Surdo 14.
  if (chosen === 'Surdo 16' && family === 'floortom') {
    const toms = catalogPieces('tom');
    if (toms[channel.piece]?.electronic) return 'Surdo 14';
  }
  return chosen;
}
export function channelPieces(channel: DrummerChannel): DrummerPiece[] {
  const family = channelFamily(channel);
  if (!family) return [];
  return catalogPieces(family, family === 'cymbal' ? channelDrumSize(channel) : undefined);
}
export function channelPiece(channel: DrummerChannel): DrummerPiece | undefined {
  const list = channelPieces(channel);
  return list.length === 0 ? undefined : list[Math.min(Math.max(0, channel.piece), list.length - 1)];
}
/** Depois de mudar peça, tipo ou medida: a chave da peça acompanha (como o didSet do Swift). */
export function refreshPieceKey(channel: DrummerChannel): void {
  const key = channelPiece(channel)?.key;
  if (key) channel.pieceKey = key; else delete channel.pieceKey;
}
export function channelPieceTitle(channel: DrummerChannel, index: number): string {
  const list = channelPieces(channel);
  if (!channelFamily(channel) || !list[index]) return channel.name;
  const size = channelDrumSize(channel);
  return size && sizeInches(size) !== null ? `${sizeTitle(size)} ${list[index]!.name}` : list[index]!.name;
}
export function channelPieceImage(channel: DrummerChannel, index: number): string | null {
  const list = channelPieces(channel);
  const family = channelFamily(channel);
  return family && list[index] ? pieceImage(list[index]!, family) : null;
}
export function channelPieceType(channel: DrummerChannel): PieceType | undefined {
  const family = channelFamily(channel);
  if (!family) return undefined;
  const size = channelDrumSize(channel);
  return { family, ...(size && { size }), id: size ?? family, title: size ? sizeTitle(size) : FAMILY_TITLES[family] };
}

export interface DrummerSample { soundFont: string; key: number | null; wave: boolean }
export function channelSample(channel: DrummerChannel, articulation: Articulation = 'normal'): DrummerSample | null {
  const family = channelFamily(channel);
  const piece = channelPiece(channel);
  if (!family || !piece) return null;
  if (piece.wave) return { soundFont: piece.key, key: null, wave: true };
  const size = channelDrumSize(channel);
  if (size) return { soundFont: piece.key, key: sizeKey(size), wave: false };
  switch (family) {
    case 'hihat': return { soundFont: piece.key, key: articulation === 'normal' ? HIHAT_KEYS.hihatClosed : HIHAT_KEYS[articulation], wave: false };
    case 'cymbal': return { soundFont: piece.key, key: 49, wave: false };
    case 'kick': return { soundFont: piece.key, key: 36, wave: false };
    case 'snare': return { soundFont: piece.key, key: piece.sideStick ? 37 : 40, wave: false };
    case 'percussion': return { soundFont: piece.key, key: 54, wave: false };
    default: return { soundFont: piece.key, key: null, wave: false };
  }
}

// ---- Kit ----------------------------------------------------------------------

export const CHANNEL_COUNT = 13;
export const MASTER_INDEX = 13;
export const HIHAT_PEDAL_INDEX = 14;
export const HIHAT_INDEX = 2;
export const MAPPABLE_INDICES = [...Array(CHANNEL_COUNT).keys(), HIHAT_PEDAL_INDEX];
export const KIT_PHOTOS = Array.from({ length: 21 }, (_, index) => `kit-${String(index + 1).padStart(2, '0')}`);

export interface DrummerKit {
  presetName: string;
  ampDepth?: number;
  image?: string;
  channels: DrummerChannel[];
  master: DrummerChannel;
  hihatPedal?: DrummerChannel;
  mapPresetName?: string;
}

export function kitVelocityDepth(kit: DrummerKit): number { return Math.min(100, Math.max(0, kit.ampDepth ?? 100)); }
export function kitPhoto(kit: DrummerKit): string { return kit.image ?? 'kit'; }
export function randomPhoto(excluding?: string): string {
  const choices = KIT_PHOTOS.filter((photo) => photo !== excluding);
  return choices[Math.floor(Math.random() * choices.length)] ?? KIT_PHOTOS[0]!;
}
/** Foto fixa pelo nome (FNV-1a de 32 bits sobre UTF-8), igual em todo aparelho. */
export function photoForName(name: string): string {
  let hash = 2_166_136_261;
  for (const byte of new TextEncoder().encode(name)) hash = Math.imul(hash ^ byte, 16_777_619) >>> 0;
  return KIT_PHOTOS[hash % KIT_PHOTOS.length]!;
}

export function kitChannel(kit: DrummerKit, index: number): DrummerChannel {
  if (index === MASTER_INDEX) return kit.master;
  if (index === HIHAT_PEDAL_INDEX) return kit.hihatPedal ?? (kit.hihatPedal = newChannel('HiHat Pedal', 'HiHat Pedal'));
  return kit.channels[index]!;
}
export function setKitChannel(kit: DrummerKit, index: number, channel: DrummerChannel): void {
  if (index === MASTER_INDEX) kit.master = channel;
  else if (index === HIHAT_PEDAL_INDEX) kit.hihatPedal = channel;
  else kit.channels[index] = channel;
}
export function mapKey(index: number): string {
  return index === HIHAT_PEDAL_INDEX ? 'HiHat Pedal' : CATEGORIES[index] ?? String(index);
}
export function kitMappings(kit: DrummerKit): Record<string, DrummerMapping[]> {
  const map: Record<string, DrummerMapping[]> = {};
  for (const index of MAPPABLE_INDICES) {
    const list = kitChannel(kit, index).mappings;
    if (list && list.length > 0) map[mapKey(index)] = list;
  }
  return map;
}
export function setKitMappings(kit: DrummerKit, value: Record<string, DrummerMapping[]>): void {
  const map = { ...value };
  // Presets de mapa salvos com os nomes antigos dos canais caem no canal novo.
  for (const [old, category] of Object.entries(RENAMED_CATEGORIES)) {
    if (!map[category] && map[old]) map[category] = map[old]!;
  }
  for (const index of MAPPABLE_INDICES) {
    const list = map[mapKey(index)];
    const channel = kitChannel(kit, index);
    if (list) channel.mappings = clone(list.slice(0, MAPPING_LIMIT)); else delete channel.mappings;
  }
}

export function newKit(): DrummerKit {
  const channels = CATEGORIES.map((category) => {
    const channel = newChannel(categoryTitle(category), category, defaultPiece(category));
    channel.envelope = factoryEnvelope();
    channel.envelope.enabled = category === 'Kick';
    channel.presetNames = { envelope: DEFAULT_ENVELOPE_NAME };
    channel.equalizer = kitEqualizer();
    return channel;
  });
  const master = newChannel('Master', undefined, 0, 1);
  master.equalizer = kitEqualizer();
  return { presetName: 'Default Kit', channels, master };
}

export function clone<T>(value: T): T { return JSON.parse(JSON.stringify(value)) as T; }

// ---- Leitura tolerante (JSON do Swift ou do web) -----------------------------

type Json = Record<string, unknown>;
const isRecord = (value: unknown): value is Json => value !== null && typeof value === 'object' && !Array.isArray(value);
const num = (value: unknown, fallback: number) => (typeof value === 'number' && Number.isFinite(value) ? value : fallback);
const bool = (value: unknown, fallback: boolean) => (typeof value === 'boolean' ? value : fallback);
const numbers = (value: unknown, fallback: number[]) => (Array.isArray(value) && value.length === fallback.length
  && value.every((item) => typeof item === 'number' && Number.isFinite(item)) ? value as number[] : [...fallback]);

function readEnvelope(value: unknown): DrummerEnvelope {
  const fallback = defaultEnvelope();
  if (!isRecord(value)) return fallback;
  const envelope: DrummerEnvelope = {
    enabled: bool(value.enabled, fallback.enabled), attackMs: num(value.attackMs, fallback.attackMs),
    decayMs: num(value.decayMs, fallback.decayMs), sustainDb: num(value.sustainDb, fallback.sustainDb),
    sustainTimeMs: num(value.sustainTimeMs, fallback.sustainTimeMs), releaseMs: num(value.releaseMs, fallback.releaseMs),
  };
  if (typeof value.pitch === 'number') envelope.pitch = Math.min(12, Math.max(-12, value.pitch));
  return envelope;
}
function readVelocity(value: unknown): DrummerVelocity {
  const fallback = defaultVelocity();
  if (!isRecord(value)) return fallback;
  const velocity: DrummerVelocity = {
    mode: Math.min(4, Math.max(0, Math.round(num(value.mode, 1)))), userCurve: numbers(value.userCurve, fallback.userCurve),
    userInputs: numbers(value.userInputs, fallback.userInputs), fixed: Math.round(num(value.fixed, 100)),
    ceiling: Math.min(127, Math.max(1, Math.round(num(value.ceiling, 127)))),
  };
  if (value.inverted === true) velocity.inverted = true;
  return velocity;
}
function readMapping(value: unknown): DrummerMapping | null {
  if (!isRecord(value) || (value.kind !== 'note' && value.kind !== 'cc')) return null;
  const map: DrummerMapping = {
    id: typeof value.id === 'string' ? value.id : newUUID(), kind: value.kind,
    number: Math.min(127, Math.max(0, Math.round(num(value.number, 0)))),
    channel: Math.min(16, Math.max(0, Math.round(num(value.channel, 0)))), velocity: readVelocity(value.velocity),
  };
  if (value.articulation === 'hihatClosed' || value.articulation === 'hihatSemiOpen' || value.articulation === 'hihatOpen'
    || value.articulation === 'normal') map.articulation = value.articulation;
  return map;
}
export function readMappings(value: unknown): DrummerMapping[] | undefined {
  return Array.isArray(value) ? value.map(readMapping).filter((map): map is DrummerMapping => map !== null) : undefined;
}
function readEqualizer(value: unknown): Equalizer {
  const fallback = defaultEqualizer();
  if (!isRecord(value) || !Array.isArray(value.bands) || value.bands.length !== 5) return fallback;
  return {
    enabled: bool(value.enabled, false),
    bands: value.bands.map((band, index) => {
      const base = fallback.bands[index]!;
      if (!isRecord(band)) return base;
      return {
        type: Math.min(4, Math.max(0, Math.round(num(band.type, base.type)))),
        frequency: Math.min(20000, Math.max(20, num(band.frequency, base.frequency))),
        gain: Math.min(24, Math.max(-24, num(band.gain, base.gain))),
        quality: Math.min(12, Math.max(0.1, num(band.quality, base.quality))),
        cutStages: Math.min(8, Math.max(1, Math.round(num(band.cutStages, base.cutStages)))),
      };
    }),
  };
}
function readCompressor(value: unknown): Processor {
  const fallback = defaultCompressor();
  if (!isRecord(value)) return fallback;
  const values = numbers(value.values, fallback.values).map((item, index) => {
    const parameter = COMPRESSOR_PARAMETERS[index]!;
    return Math.min(parameter.max, Math.max(parameter.min, item));
  });
  return { enabled: bool(value.enabled, false), values, vinylEnabled: bool(value.vinylEnabled, true) };
}
function readReverb(value: unknown): Reverb {
  const fallback = defaultReverb();
  if (!isRecord(value)) return fallback;
  // Antes do Shimmer eram quatro ambientes.
  const pad = (list: unknown, initial: number) => (Array.isArray(list) && list.length === 4 ? [...list, initial] : list);
  const reverb: Reverb = {
    enabled: bool(value.enabled, false), impulse: Math.min(4, Math.max(0, Math.round(num(value.impulse, 0)))),
    mixes: numbers(pad(value.mixes, 0.5), fallback.mixes), decays: numbers(pad(value.decays, 1), fallback.decays),
  };
  if (typeof value.lowCutHz === 'number') reverb.lowCutHz = value.lowCutHz;
  if (typeof value.modulation === 'number') reverb.modulation = value.modulation;
  return reverb;
}
function readDelay(value: unknown): Delay {
  const fallback = defaultDelay();
  if (!isRecord(value)) return fallback;
  return {
    enabled: bool(value.enabled, false), sync: bool(value.sync, false),
    division: Math.min(6, Math.max(0, Math.round(num(value.division, 2)))),
    milliseconds: Math.min(2000, Math.max(1, num(value.milliseconds, 500))),
    feedback: Math.min(0.95, Math.max(0, num(value.feedback, 0.35))), mix: Math.min(1, Math.max(0, num(value.mix, 0.25))),
  };
}
function readChannel(value: unknown): DrummerChannel | null {
  if (!isRecord(value) || typeof value.name !== 'string') return null;
  const category = readCategory(value.category);
  const channel = newChannel(value.name, category, Math.max(0, Math.round(num(value.piece, 0))), num(value.volume, faderValue(-6)));
  channel.volume = Math.min(1, Math.max(0, channel.volume));
  if (typeof value.extraFamily === 'string' && (DRUMMER_FAMILIES as readonly string[]).includes(value.extraFamily)) {
    channel.extraFamily = value.extraFamily as DrummerFamily;
  }
  const size = readDrumSize(value.size);
  if (size) channel.size = size;
  if (typeof value.pieceKey === 'string') channel.pieceKey = value.pieceKey;
  if (typeof value.pan === 'number') channel.pan = Math.min(1, Math.max(-1, value.pan));
  channel.enabled = bool(value.enabled, true);
  channel.envelope = readEnvelope(value.envelope);
  if (isRecord(value.presetNames)) {
    channel.presetNames = Object.fromEntries(Object.entries(value.presetNames).filter(([, name]) => typeof name === 'string')) as Record<string, string>;
  }
  const mappings = readMappings(value.mappings);
  if (mappings) channel.mappings = mappings;
  channel.equalizer = readEqualizer(value.equalizer);
  channel.compressor = readCompressor(value.compressor);
  channel.reverb = readReverb(value.reverb);
  channel.delay = readDelay(value.delay);
  return channel;
}
export function readKit(value: unknown): DrummerKit | null {
  if (!isRecord(value) || !Array.isArray(value.channels)) return null;
  const channels = value.channels.map(readChannel);
  if (channels.some((channel) => channel === null)) return null;
  const master = readChannel(value.master) ?? newChannel('Master', undefined, 0, 1);
  delete master.category;
  const kit: DrummerKit = { presetName: typeof value.presetName === 'string' ? value.presetName : 'Default Kit', channels: channels as DrummerChannel[], master };
  if (typeof value.ampDepth === 'number') kit.ampDepth = Math.round(value.ampDepth);
  if (typeof value.image === 'string') kit.image = value.image;
  const pedal = readChannel(value.hihatPedal);
  if (pedal) kit.hihatPedal = pedal;
  if (typeof value.mapPresetName === 'string') kit.mapPresetName = value.mapPresetName;
  return migrateKit(kit);
}

/** Canal e nome de cada posição do mixer: kits salvos com 12 canais abrem certos; o GM segue o padrão atual. */
export function migrateKit(source: DrummerKit): DrummerKit {
  const kit = clone(source);
  const fresh = (category: DrummerCategory) => newChannel(categoryTitle(category), category, defaultPiece(category));
  if (kit.channels.length === 12) {
    let old = kit.channels;
    if (old[3]!.category === 'Hihat') old = [old[0]!, old[1]!, ...old.slice(3, 11), old[2]!, old[11]!];
    if (old[7]!.category === 'Surdo 2') {
      kit.channels = [...old.slice(0, 10), fresh('Extra 3'), old[10]!, old[11]!];
    } else {
      let surdo2 = fresh('Surdo 2'), fx1 = old[9]!;
      if (!old[9]!.extraFamily || old[9]!.extraFamily === 'floortom') {
        surdo2 = old[9]!; delete surdo2.extraFamily; delete surdo2.size;
        fx1 = fresh('Extra 3');
      }
      kit.channels = [...old.slice(0, 7), surdo2, old[7]!, old[8]!, fx1, old[10]!, old[11]!];
    }
  }
  kit.channels.forEach((channel, index) => { if (CATEGORIES[index]) channel.category = CATEGORIES[index]; });
  if (kit.mapPresetName === GM_MAP_NAME) {
    const saved = Object.values(kitMappings(kit)).flat();
    const next: Record<string, DrummerMapping[]> = {};
    for (const [name, list] of Object.entries(GM_MAP)) {
      next[name] = list.map((gm) => {
        const map = clone(gm);
        const mine = saved.find((item) => sameSource(item, gm) && item.articulation === gm.articulation);
        if (mine) map.velocity = clone(mine.velocity);
        return map;
      });
    }
    setKitMappings(kit, next);
  }
  for (const channel of kit.channels) {
    if (channel.pieceKey && RENAMED_KEYS[channel.pieceKey]) channel.pieceKey = RENAMED_KEYS[channel.pieceKey];
    const position = channel.pieceKey ? channelPieces(channel).findIndex((piece) => piece.key === channel.pieceKey) : -1;
    if (position >= 0) channel.piece = position;
  }
  for (const channel of kit.channels) if (channel.category) channel.name = categoryTitle(channel.category);
  if (kit.hihatPedal?.category) kit.hihatPedal.name = categoryTitle(kit.hihatPedal.category);
  return kit;
}

// ---- Presets ------------------------------------------------------------------

export type PresetKind = 'envelope' | 'equalizer' | 'compressor' | 'reverb' | 'delay' | 'kit' | 'map';
export const PRESET_KIND_TITLES: Record<PresetKind, string> = {
  kit: 'Kit', map: 'Map', envelope: 'Envelope', equalizer: 'EQ', compressor: 'Compressor', reverb: 'Reverb', delay: 'Delay',
};
export interface ParameterPreset {
  id: string; kind: PresetKind; name: string;
  envelope?: DrummerEnvelope; equalizer?: Equalizer; compressor?: Processor; reverb?: Reverb; delay?: Delay;
  kit?: DrummerKit; map?: Record<string, DrummerMapping[]>;
}
export const DEFAULT_ENVELOPE_NAME = 'Default';
export const GM_MAP_NAME = 'GM';
export const EMPTY_MAP_NAME = 'Empty';
export const FIRST_OPEN_KIT_NAME = 'Bronze Kit';

/** Padrão GM (60 = C3), em qualquer canal MIDI. */
export const GM_MAP: Record<string, DrummerMapping[]> = (() => {
  // IDs fixos: o GM é sempre o mesmo e o kit compara pela nota, não pelo id.
  let serial = 0;
  const note = (number: number, ceiling = 127, articulation?: Articulation): DrummerMapping => {
    serial += 1;
    const velocity = defaultVelocity();
    velocity.ceiling = ceiling;
    return { id: `00000000-0000-4000-8000-${String(serial).padStart(12, '0')}`, kind: 'note', number, channel: 0, velocity, ...(articulation && { articulation }) };
  };
  return {
    Kick: [note(36), note(35)],
    'Snare 1': [note(40), note(38, 40), note(41)],
    Hihat: [note(42, 127, 'hihatClosed'), note(44, 127, 'hihatSemiOpen'), note(46, 127, 'hihatOpen')],
    'Extra 3': [note(37)], 'FX 2': [note(39)],
    'Tom 1': [note(50)], 'Tom 2': [note(48)], 'Tom 3': [note(47)],
    'Surdo 1': [note(45)], 'Surdo 2': [note(43)],
    'Extra 1': [note(49)], 'Extra 2': [note(51)],
  };
})();

const BUILT_IN_GM: ParameterPreset = { id: '00000000-0000-4000-8000-0000000000A1', kind: 'map', name: GM_MAP_NAME, map: GM_MAP };
const BUILT_IN_EMPTY: ParameterPreset = { id: '00000000-0000-4000-8000-0000000000A2', kind: 'map', name: EMPTY_MAP_NAME, map: {} };
const BUILT_IN_ENVELOPE: ParameterPreset = { id: '00000000-0000-4000-8000-0000000000A3', kind: 'envelope', name: DEFAULT_ENVELOPE_NAME, envelope: factoryEnvelope() };

export const FACTORY_KITS: ParameterPreset[] = (factoryPresetFile as { name: string; kit: unknown }[]).flatMap((entry, index) => {
  const kit = readKit(entry.kit);
  if (!kit || kit.channels.length !== CHANNEL_COUNT) return [];
  if (!kit.image) kit.image = photoForName(entry.name);
  return [{ id: `00000000-0000-4000-8000-0000000001${String(index).padStart(2, '0')}`, kind: 'kit' as const, name: entry.name, kit }];
});
export const BRONZE_MAPS: ParameterPreset[] = [BUILT_IN_GM];

export function isBuiltIn(preset: ParameterPreset): boolean {
  return [BUILT_IN_GM.id, BUILT_IN_EMPTY.id, BUILT_IN_ENVELOPE.id].includes(preset.id);
}
export function builtIns(kind: PresetKind): ParameterPreset[] {
  return kind === 'map' ? [BUILT_IN_EMPTY] : kind === 'envelope' ? [BUILT_IN_ENVELOPE] : [];
}
export function isReservedName(name: string, kind: PresetKind): boolean {
  const trimmed = name.trim().toLowerCase();
  const fixed = kind === 'map' ? [BUILT_IN_GM, BUILT_IN_EMPTY] : kind === 'kit' ? FACTORY_KITS : builtIns(kind);
  return fixed.some((preset) => preset.name.toLowerCase() === trimmed);
}
export function defaultPresetName(kind: PresetKind): string { return `Preset - ${PRESET_KIND_TITLES[kind]} 001`; }
export function firstOpenKit(): DrummerKit {
  return clone((FACTORY_KITS.find((preset) => preset.name === FIRST_OPEN_KIT_NAME) ?? FACTORY_KITS[0])?.kit ?? newKit());
}

// ---- Armazenamento (mesmas chaves do UserDefaults do Mac) ---------------------

export const STORAGE_KEYS = { kits: 'bronze.drummerKits', savedKits: 'bronze.drummerSavedKits', parameterPresets: 'bronze.drummerParameterPresets' } as const;
const TIMBRE_MODULES = new Set([0, 1, 2, 3, 4, 5, 8, 9]);

export function readKitTable(text: string | null): Map<number, DrummerKit> {
  const kits = new Map<number, DrummerKit>();
  if (!text) return kits;
  try {
    const value = JSON.parse(text) as unknown;
    if (!isRecord(value)) return kits;
    for (const [key, entry] of Object.entries(value)) {
      const module = Number(key);
      const kit = readKit(entry);
      if (Number.isInteger(module) && TIMBRE_MODULES.has(module) && kit && kit.channels.length === CHANNEL_COUNT) kits.set(module, kit);
    }
  } catch { /* arquivo inválido: começa vazio */ }
  return kits;
}
export function writeKitTable(kits: Map<number, DrummerKit>): string | null {
  if (kits.size === 0) return null;
  return JSON.stringify(Object.fromEntries([...kits].map(([module, kit]) => [String(module), kit])));
}
export function readPresetList(text: string | null): ParameterPreset[] {
  if (!text) return [];
  try {
    const value = JSON.parse(text) as unknown;
    if (!Array.isArray(value)) return [];
    const kinds: PresetKind[] = ['envelope', 'equalizer', 'compressor', 'reverb', 'delay', 'kit', 'map'];
    return value.flatMap((entry): ParameterPreset[] => {
      if (!isRecord(entry) || typeof entry.name !== 'string' || !kinds.includes(entry.kind as PresetKind)) return [];
      const preset: ParameterPreset = { id: typeof entry.id === 'string' ? entry.id : newUUID(), kind: entry.kind as PresetKind, name: entry.name };
      if (entry.envelope !== undefined) preset.envelope = readEnvelope(entry.envelope);
      if (entry.equalizer !== undefined) preset.equalizer = readEqualizer(entry.equalizer);
      if (entry.compressor !== undefined) preset.compressor = readCompressor(entry.compressor);
      if (entry.reverb !== undefined) preset.reverb = readReverb(entry.reverb);
      if (entry.delay !== undefined) preset.delay = readDelay(entry.delay);
      if (entry.kit !== undefined) { const kit = readKit(entry.kit); if (kit) preset.kit = kit; }
      if (isRecord(entry.map)) {
        preset.map = Object.fromEntries(Object.entries(entry.map).map(([name, list]) => [name, readMappings(list) ?? []]));
      }
      return [preset];
    }).filter((preset) => !(preset.kind === 'kit' && FACTORY_KITS.some((factory) => factory.name.toLowerCase() === preset.name.toLowerCase())));
  } catch { return []; }
}

// Backup: base64 do JSON (UTF-8), como o Data do UserDefaults que o Mac grava.
export function toBase64(text: string): string {
  const bytes = new TextEncoder().encode(text);
  let binary = '';
  for (let i = 0; i < bytes.length; i += 0x8000) binary += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(binary);
}
export function fromBase64(text: string): string | null {
  try {
    return new TextDecoder().decode(Uint8Array.from(atob(text), (char) => char.charCodeAt(0)));
  } catch { return null; }
}
