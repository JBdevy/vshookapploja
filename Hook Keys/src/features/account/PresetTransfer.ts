import { mobileModules, tenModuleRuntime } from './PortablePlayerBackup';
import { BlobReader, BlobWriter, TextReader, TextWriter, ZipReader, ZipWriter, type FileEntry } from '@zip.js/zip.js';
import type { SoundLibraryStore } from '../sound-library/SoundLibraryStore';

// Export/Import of one preset or one whole bank, shared by Android and iPad/Mac.
// The ZIP carries manifest.json with the presets in the same layout as the
// portable backup, plus the user SF2 files the presets use. MIDI mappings are
// never written: they stay with the slot that receives the import.
export const PRESET_TRANSFER_FORMAT = 'bronze-keys-presets';

export type PresetTransferKind = 'preset' | 'bank';
type Fields = Record<string, unknown>;
export type TransferSlot = Fields & { name: string; colorIndex: number; modules: Fields[] };
export interface TransferBank { name: string; faderMode: string; masterVolumes: number[] }

const maxManifest = 8 * 1024 * 1024;
const invalid = () => new Error('Arquivo de preset inválido.');
const record = (v: unknown): v is Fields => !!v && typeof v === 'object' && !Array.isArray(v);

function validSoundfontName(name: string) {
  return name.length <= 240 && !/[\\/:\u0000-\u001f]/.test(name) && /\.sf2$/i.test(name);
}

/** The catalog (fixed:) and user (user:) timbres a preset needs. */
export function transferSlotSounds(slot: { modules: readonly Fields[] }): string[] {
  return [...new Set(slot.modules.flatMap(module =>
    typeof module.timbreId === 'string' && /^(fixed|user):.+/.test(module.timbreId) ? [module.timbreId] : []))];
}

/** A clean copy of a preset for the file: no MIDI input, no mappings. */
export function transferSlot(preset: unknown): TransferSlot {
  if (!record(preset) || !Array.isArray(preset.modules)) throw invalid();
  const copy = JSON.parse(JSON.stringify(preset)) as Fields;
  const modules = (copy.modules as unknown[]).filter(record);
  for (const module of modules) module.midiInputId = null;
  return {
    name: typeof copy.name === 'string' ? copy.name : 'Preset',
    colorIndex: typeof copy.colorIndex === 'number' ? copy.colorIndex : 0,
    modules,
  };
}

export function presetTransferFileName(kind: PresetTransferKind, name: string): string {
  const clean = name.replace(/[\\/:*?"<>|\u0000-\u001f]/g, ' ').replace(/\s+/g, ' ').trim().slice(0, 60);
  return `${kind === 'bank' ? 'Banco' : 'Preset'} ${clean || 'Bronze Keys'}.zip`;
}

export async function writePresetTransfer(kind: PresetTransferKind, presets: readonly TransferSlot[],
  bank: TransferBank | null, library: Pick<SoundLibraryStore, 'listUser' | 'getUserFile'>): Promise<Blob> {
  if ((kind === 'preset' && presets.length !== 1) || (kind === 'bank' && presets.length !== 16)) throw invalid();
  const writer = new ZipWriter(new BlobWriter('application/zip'), { useWebWorkers: false });
  const assets: Record<string, { path: string; name: string }> = {};
  const users = await library.listUser();
  let serial = 0;
  for (const ref of new Set(presets.flatMap(transferSlotSounds))) {
    if (!ref.startsWith('user:')) continue;
    const user = users.find(item => item.id === ref.slice(5));
    const bytes = user ? await library.getUserFile(user.id) : null;
    if (!user || !bytes?.size || !validSoundfontName(user.fileName)) {
      await writer.close();
      throw new Error(`O SF2 ${user?.fileName ?? ref.slice(5)} não está mais neste aparelho.`);
    }
    const path = `assets/${serial++}.sf2`;
    await writer.add(path, new BlobReader(bytes), { level: 0 });
    assets[ref] = { path, name: user.fileName };
  }
  const manifest: Fields = { format: PRESET_TRANSFER_FORMAT, version: 1, kind, presets, assets };
  if (bank) manifest.bank = bank;
  const text = JSON.stringify(manifest);
  if (new Blob([text]).size > maxManifest) throw invalid();
  await writer.add('manifest.json', new TextReader(text), { level: 6 });
  return writer.close();
}

export async function readPresetTransfer(file: Blob) {
  const reader = new ZipReader(new BlobReader(file), { useWebWorkers: false });
  try {
    const files = new Map<string, FileEntry>();
    let total = 0;
    for await (const entry of reader.getEntriesGenerator()) {
      total += entry.uncompressedSize;
      if (entry.directory || files.has(entry.filename) || entry.encrypted || files.size >= 1024 || total > 16 * 1024 ** 3) throw invalid();
      files.set(entry.filename, entry);
    }
    const manifest = files.get('manifest.json');
    if (!manifest || manifest.uncompressedSize > maxManifest) throw invalid();
    const raw: unknown = JSON.parse(await manifest.getData(new TextWriter(), { checkSignature: true }));
    if (record(raw) && raw.format === 'bronze-keys') {
      throw new Error('Este arquivo é um backup completo. Use Restaurar backup para abri-lo.');
    }
    if (!record(raw) || raw.format !== PRESET_TRANSFER_FORMAT || raw.version !== 1 || !record(raw.assets)
      || (raw.kind !== 'preset' && raw.kind !== 'bank') || !Array.isArray(raw.presets)) throw invalid();
    const kind = raw.kind as PresetTransferKind;
    if (raw.presets.length !== (kind === 'bank' ? 16 : 1)) throw invalid();
    const presets: TransferSlot[] = raw.presets.map((slot) => {
      if (!record(slot) || !Array.isArray(slot.modules) || ![0, 8, 10].includes(slot.modules.length)
        || !slot.modules.every(record)) throw invalid();
      return {
        ...slot,
        name: typeof slot.name === 'string' ? slot.name.slice(0, 40) : 'Preset',
        colorIndex: typeof slot.colorIndex === 'number' && Number.isInteger(slot.colorIndex) ? slot.colorIndex : 0,
        modules: mobileModules(slot.modules as Fields[]),
      };
    });
    let bank: TransferBank | null = null;
    if (kind === 'bank') {
      const source = record(raw.bank) ? raw.bank : {};
      const volumes = Array.isArray(source.masterVolumes) && [8, 10].includes(source.masterVolumes.length)
        && source.masterVolumes.every(value => typeof value === 'number' && Number.isFinite(value))
        ? (source.masterVolumes as number[]).slice(0, tenModuleRuntime() ? 10 : 8) : [];
      bank = {
        name: typeof source.name === 'string' ? source.name.slice(0, 12) : '',
        faderMode: typeof source.faderMode === 'string' ? source.faderMode : 'default',
        masterVolumes: volumes,
      };
    }
    const assets = new Map<string, { name: string; entry: FileEntry }>();
    for (const [id, asset] of Object.entries(raw.assets)) {
      if (!/^user:[^/\\]{1,200}$/.test(id) || !record(asset) || typeof asset.name !== 'string'
        || !validSoundfontName(asset.name) || typeof asset.path !== 'string' || !/^assets\/[^/\\]+$/.test(asset.path)) throw invalid();
      const entry = files.get(asset.path);
      if (!entry?.uncompressedSize) throw invalid();
      assets.set(id, { name: asset.name, entry });
    }
    return {
      kind, presets, bank, assets,
      close: () => reader.close(),
      async extract(id: string) {
        const asset = assets.get(id);
        if (!asset) throw invalid();
        const bytes = await asset.entry.getData(new BlobWriter(), { checkSignature: true });
        if (bytes.size !== asset.entry.uncompressedSize) throw invalid();
        return new File([bytes], asset.name);
      },
    };
  } catch (error) { await reader.close(); throw error; }
}
