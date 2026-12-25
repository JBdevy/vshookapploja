import { BlobReader, BlobWriter, TextReader, TextWriter, ZipReader, ZipWriter, type FileEntry } from '@zip.js/zip.js';
import type { EffectAudioStore } from '../effects/EffectAudioStore';
import type { EffectBankId } from '../player/PadsEffectsView';
import type { SoundLibraryStore } from '../sound-library/SoundLibraryStore';
import type { PortablePlaylists, TrackLibraryStore } from '../tracks/TrackLibraryStore';

export const portableBackupName = 'Bronze Keys.zip';

type Fields = Record<string, unknown>;
type Slot = Fields & { modules: Fields[] };
type Bank = Fields & { presets: Slot[] };
type State = Fields & { banks: Record<string, Bank>; playlistLibrary?: PortablePlaylists };
type Asset = { path: string; name: string };
const maxManifest = 32 * 1024 * 1024;
const invalid = () => new Error('Arquivo de backup inválido.');
const record = (v: unknown): v is Fields => !!v && typeof v === 'object' && !Array.isArray(v);

function validatePlaylists(value: unknown): asserts value is PortablePlaylists {
  if (!record(value) || !Array.isArray(value.tracks) || !Array.isArray(value.playlists)
    || !Array.isArray(value.blocks) || !record(value.layouts) || value.tracks.length > 10000
    || value.playlists.length > 256 || value.blocks.length > 2000) throw invalid();
  const ids = new Set(['all']);
  for (const row of [...value.tracks, ...value.playlists, ...value.blocks]) {
    if (!record(row) || typeof row.id !== 'string' || !/^[a-zA-Z0-9_-]{1,120}$/.test(row.id)
      || ids.has(row.id) || typeof row.name !== 'string' || !row.name.trim() || row.name.length > 240) throw invalid();
    ids.add(row.id);
  }
  const allTracks = new Set<string>();
  const scopes = new Map<string, Set<string>>([['all', allTracks]]);
  for (const row of value.tracks) {
    if (typeof row.fileName !== 'string' || !validName(row.fileName, 'track:')) throw invalid();
    allTracks.add(row.id);
  }
  for (const row of value.playlists) {
    if (!['normal', 'loop'].includes(row.kind) || !Array.isArray(row.trackIds) || row.trackIds.length > 2000
      || row.trackIds.some((id: string) => !allTracks.has(id))) throw invalid();
    scopes.set(row.id, new Set(row.trackIds));
  }
  for (const row of value.blocks) {
    const scope = scopes.get(row.scopeId);
    if (!scope || !Number.isSafeInteger(row.sequence)) throw invalid();
    scope.add(row.id);
  }
  for (const [id, order] of Object.entries(value.layouts)) {
    const scope = scopes.get(id);
    if (!scope || !Array.isArray(order) || order.length > 10000 || order.some(key => !scope.has(key)) || new Set(order).size !== order.length) throw invalid();
  }
}

// O desktop (Windows/macOS antigo, Tauri) tem os 10 módulos do Mac e lê tudo.
function tenModuleRuntime(): boolean {
  return typeof window !== 'undefined'
    && Boolean((window as unknown as { __TAURI_INTERNALS__?: unknown }).__TAURI_INTERNALS__);
}

// Backup do Mac (10 módulos): o mobile lê só os módulos 1-4, o Organ e o
// Synth. Os módulos 5-8 do Mac (posições 4, 5, 8 e 9) ficam sem timbre aqui.
export { tenModuleRuntime };
export function mobileModules<T extends Record<string, unknown>>(modules: T[]): T[] {
  if (modules.length !== 10 || tenModuleRuntime()) return modules;
  return modules.slice(0, 8).map((module, index) => {
    if (index !== 4 && index !== 5) return module;
    const { timbreId: _timbre, timbreName: _name, ...rest } = module;
    return rest as T;
  });
}

function validateState(value: unknown): State {
  if (!record(value) || !record(value.banks) || !Object.keys(value.banks).length) throw invalid();
  for (const [id, bank] of Object.entries(value.banks)) {
    if (!/^[A-F]$/.test(id) || !record(bank) || !Array.isArray(bank.presets) || bank.presets.length !== 16) throw invalid();
    for (const slot of bank.presets) {
      if (!record(slot) || !Array.isArray(slot.modules) || ![0, 8, 10].includes(slot.modules.length)
        || !slot.modules.every(record)) throw invalid();
      slot.modules = mobileModules(slot.modules as Record<string, unknown>[]);
    }
    if (Array.isArray(bank.masterVolumes) && bank.masterVolumes.length === 10 && !tenModuleRuntime()) bank.masterVolumes = bank.masterVolumes.slice(0, 8);
  }
  if (value.effectPads !== undefined) {
    if (!record(value.effectPads)) throw invalid();
    for (const [id, pads] of Object.entries(value.effectPads)) {
      if (!/^[1-8]$/.test(id) || !Array.isArray(pads) || pads.length !== 12 || !pads.every(record)) throw invalid();
    }
  }
  if (value.playlistLibrary !== undefined) validatePlaylists(value.playlistLibrary);
  // Favorites: listas de registros; os presets favoritos seguem o mesmo formato dos presets dos bancos.
  for (const key of ['moduleFavorites', 'presetFavorites'] as const) {
    if (value[key] === undefined) continue;
    if (!Array.isArray(value[key]) || (value[key] as unknown[]).length > 512 || !(value[key] as unknown[]).every(record)) throw invalid();
  }
  for (const favorite of (value.presetFavorites as Fields[] | undefined) ?? []) {
    if (!Array.isArray(favorite.modules) || ![8, 10].includes(favorite.modules.length) || !favorite.modules.every(record)) throw invalid();
    favorite.modules = mobileModules(favorite.modules as Record<string, unknown>[]);
  }
  if (value.appleDrummer !== undefined && !record(value.appleDrummer)) throw invalid();
  if (value.libraryLayout !== undefined && value.libraryLayout !== 'split' && value.libraryLayout !== 'bands') throw invalid();
  // CAM: qualidade e filtro; valor desconhecido é ignorado na hora de restaurar.
  for (const key of ['cameraQuality', 'cameraFilter'] as const) {
    if (value[key] !== undefined && typeof value[key] !== 'string') throw invalid();
  }
  if (value.cameraMic !== undefined && typeof value.cameraMic !== 'boolean') throw invalid();
  if (value.cameraMicInput !== undefined && value.cameraMicInput !== 'device' && value.cameraMicInput !== 'external') throw invalid();
  if (value.cameraLayout !== undefined && (value.cameraLayout === null || typeof value.cameraLayout !== 'object' || Array.isArray(value.cameraLayout))) throw invalid();
  return value as State;
}

function slotSounds(slot: Slot): string[] {
  return slot.modules.flatMap(m => typeof m.timbreId === 'string' && /^(fixed|user):.+/.test(m.timbreId) ? [m.timbreId] : []);
}
function favoriteSlots(state: Fields): { modules: Slot[]; presets: Slot[] } {
  const modules = (Array.isArray(state.moduleFavorites) ? state.moduleFavorites : []).filter(record)
    .map(favorite => ({ modules: record(favorite.module) ? [favorite.module] : [] }) as Slot);
  const presets = (Array.isArray(state.presetFavorites) ? state.presetFavorites : []).filter(record)
    .map(favorite => ({ ...favorite, modules: Array.isArray(favorite.modules) ? favorite.modules.filter(record) : [] }) as Slot);
  return { modules, presets };
}
export function backupSoundIDs(state: State): Set<string> {
  const favorites = favoriteSlots(state);
  return new Set([
    ...Object.values(state.banks).flatMap(bank => bank.presets.flatMap(slotSounds)),
    // Os timbres dos favoritos também vão (SF2 do User no ZIP) e voltam com o backup.
    ...favorites.modules.flatMap(slotSounds), ...favorites.presets.flatMap(slotSounds),
  ]);
}

export function restoreAvailablePresets(incoming: State, previous: unknown, installed: Set<string>): { state: State; skipped: string[] } {
  const current = selectPortableState(previous);
  const banks = { ...current.banks };
  const skipped: string[] = [];
  for (const [id, bank] of Object.entries(incoming.banks)) {
    const presets = bank.presets.map((slot, index) => {
      if (slotSounds(slot).every(key => installed.has(key))) return slot;
      skipped.push(`${String(bank.name ?? id)} · ${index + 1} · ${String(slot.name ?? '')}`);
      return current.banks[id]?.presets[index] ?? { name: 'Empty', modules: [] };
    });
    banks[id] = { ...bank, presets };
  }
  // Favorito sem o timbre no aparelho fica de fora; sem a lista no backup, ficam os do aparelho.
  const keep = (slot: Slot) => slotSounds(slot).every(key => installed.has(key));
  const favorites: Fields = {};
  if (Array.isArray(incoming.moduleFavorites)) {
    favorites.moduleFavorites = (incoming.moduleFavorites as unknown[]).filter(record)
      .filter(favorite => keep({ modules: record(favorite.module) ? [favorite.module] : [] } as Slot));
  }
  if (Array.isArray(incoming.presetFavorites)) {
    favorites.presetFavorites = (incoming.presetFavorites as unknown[]).filter(record)
      .filter(favorite => keep({ modules: Array.isArray(favorite.modules) ? favorite.modules.filter(record) : [] } as Slot));
  }
  return { state: { ...(record(previous) ? previous : {}), ...incoming, ...favorites, banks }, skipped };
}

export function selectPortableState(value: unknown): State {
  if (!record(value) || !record(value.banks)) throw invalid();
  const core: Fields = { version: 1, banks: Object.fromEntries(Object.entries(value.banks).filter(([, bank]) => bank != null)) };
  for (const key of [
    'activeBank', 'activeEffectBank', 'effectBankNames', 'effectPads', 'organModuleSettings',
    'ccMappings', 'ccMappingOptions', 'ccMappingSources', 'compatibilityMode', 'presetCompatibilityMode', 'moduleView',
    'globalOctaveShift', 'globalTransposeSemitones', 'moduleOutputMono', 'globalVelocityCurve', 'outputLevels', 'outputEnabled',
    'activePadBank', 'padLowCutHz', 'padHighCutHz', 'padBankSelections', 'loopClickEnabled', 'metronome',
    'seamlessPresetSwitching', 'bottomView', 'keyboardMidiSlot', 'keyboardStyle',
    'velocityCurveDefault', 'fixedModuleVelocityDefault', 'filterVelocityDefault', 'moduleGlideDefault',
    'modulationRateDefault', 'organTranceGateDefault', 'organModulationDefault', 'moduleReverbDefault',
    'playlistLibrary', 'tracksActivePlaylistId', 'tracksSelectedId', 'tracksAutoEnabled', 'tracksLoopEnabled', 'appleSettings', 'appleMidi',
    'moduleFavorites', 'presetFavorites', 'appleDrummer', 'libraryLayout', 'cameraQuality', 'cameraFilter', 'cameraMic', 'cameraMicInput', 'cameraLayout',
  ]) {
    if (value[key] !== undefined) core[key] = value[key];
  }
  return validateState(core);
}

function validName(name: string, id: string) {
  const extension = id.startsWith('user:') ? /\.sf2$/i : /\.(wave?|aiff?|mp3|m4a|caf|aac|flac|ogg|opus)$/i;
  return name.length <= 240 && !/[\\/:\u0000-\u001f]/.test(name) && extension.test(name);
}

export async function writePortableBackup(snapshot: unknown, library: SoundLibraryStore, effects: EffectAudioStore,
  tracks?: Pick<TrackLibraryStore, 'backupLibrary' | 'getFile'>): Promise<Blob> {
  const state = selectPortableState(snapshot);
  const assets: Record<string, Asset> = {};
  const writer = new ZipWriter(new BlobWriter('application/zip'), { useWebWorkers: false });
  let serial = 0;
  async function add(id: string, name: string, bytes: Blob) {
    if (!validName(name, id) || !bytes.size || serial >= 4095) throw invalid();
    const path = 'assets/' + serial++ + '.' + name.split('.').at(-1)!.toLowerCase();
    await writer.add(path, new BlobReader(bytes), { level: 0 });
    assets[id] = { name, path };
  }
  const users = await library.listUser();
  for (const ref of backupSoundIDs(state)) {
    if (!ref.startsWith('user:')) continue;
    const user = users.find(item => item.id === ref.slice(5));
    const bytes = user ? await library.getUserFile(user.id) : null;
    if (user && bytes) await add(ref, user.fileName, bytes);
  }
  for (const key of Object.keys(state.effectPads as Fields ?? {})) {
    const bank = key as EffectBankId;
    for (let slot = 1; slot <= 12; slot++) {
      const bytes = await effects.get(bank, slot);
      if (bytes) {
        const name = await effects.getFileName(bank, slot);
        if (!name) throw invalid();
        await add(`fx:${bank}:${slot}`, name, bytes);
      }
    }
  }
  if (tracks) {
    state.playlistLibrary = await tracks.backupLibrary();
    validatePlaylists(state.playlistLibrary);
    for (const track of state.playlistLibrary.tracks) {
      const audio = await tracks.getFile(track.id);
      if (!audio?.size) throw new Error('Não foi possível incluir o áudio de ' + track.name);
      await add('track:' + track.id, track.fileName, audio);
    }
  }
  const text = JSON.stringify({ format: 'bronze-keys', version: 1, state, assets });
  if (new Blob([text]).size > maxManifest) throw invalid();
  await writer.add('manifest.json', new TextReader(text), { level: 6 });
  return writer.close();
}

export async function readPortableBackup(file: Blob) {
  const reader = new ZipReader(new BlobReader(file), { useWebWorkers: false });
  try {
    const files = new Map<string, FileEntry>();
    let total = 0;
    for await (const file of reader.getEntriesGenerator()) {
      total += file.uncompressedSize;
      if (file.directory || files.has(file.filename) || file.encrypted || files.size >= 4096 || total > 32 * 1024 ** 3) throw invalid();
      files.set(file.filename, file);
    }
    const manifest = files.get('manifest.json');
    if (!manifest || manifest.uncompressedSize > maxManifest) throw invalid();
    const raw: unknown = JSON.parse(await manifest.getData(new TextWriter(), { checkSignature: true }));
    if (!record(raw) || raw.format !== 'bronze-keys' || raw.version !== 1 || !record(raw.assets)) throw invalid();
    const state = selectPortableState(raw.state);
    const assets = new Map<string, { name: string; entry: FileEntry }>();
    for (const [id, asset] of Object.entries(raw.assets)) {
      if (!/^(user:.+|fx:[1-8]:(?:[1-9]|1[0-2])|track:[a-zA-Z0-9_-]{1,120})$/.test(id) || !record(asset)
        || typeof asset.name !== 'string' || !validName(asset.name, id)
        || typeof asset.path !== 'string' || !/^assets\/[^/\\]+$/.test(asset.path)) throw invalid();
      const entry = files.get(asset.path);
      if (!entry) throw invalid();
      assets.set(id, { name: asset.name, entry });
    }
    const tracks = state.playlistLibrary?.tracks ?? [];
    if ([...assets.keys()].filter(id => id.startsWith('track:')).length !== tracks.length) throw invalid();
    for (const track of tracks) {
      const asset = assets.get('track:' + track.id);
      if (!asset?.entry.uncompressedSize || asset.name !== track.fileName) throw invalid();
    }
    return { state, assets, close: () => reader.close(), async extract(id: string) {
      const asset = assets.get(id);
      if (!asset) throw invalid();
      const bytes = await asset.entry.getData(new BlobWriter(), { checkSignature: true });
      if (bytes.size !== asset.entry.uncompressedSize) throw invalid();
      return new File([bytes], asset.name);
    } };
  } catch (error) { await reader.close(); throw error; }
}
