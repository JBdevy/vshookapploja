// Primeira abertura do Bronze Keys nativo no Android por cima do app antigo (WebView): esta página roda na
// mesma origem do app antigo (https://localhost), lê o que ele guardou e entrega ao Java
// (android-native, Migration.java), que monta o mesmo ZIP do backup. Nada é apagado aqui.
// Gerar de novo: npm run build:android-migration
import { selectPortableState } from '../features/account/PortablePlayerBackup';
import { EffectAudioStore } from '../features/effects/EffectAudioStore';
import type { EffectBankId } from '../features/player/PadsEffectsView';
import { SoundLibraryStore } from '../features/sound-library/SoundLibraryStore';
import { MY_RECORD_PLAYLIST_ID, TrackLibraryStore, isRecordingTrackId, type PortablePlaylists } from '../features/tracks/TrackLibraryStore';

interface Bridge {
  session(): string;
  begin(target: 'zip' | 'file', name: string): void;
  chunk(base64: string): void;
  end(): void;
  progress(text: string): void;
  finish(info: string): void;
  fail(message: string): void;
}
declare const BronzeMigration: Bridge;

const CHUNK = 1536 * 1024;

function base64(part: Blob): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => { const text = String(reader.result); resolve(text.slice(text.indexOf(',') + 1)); };
    reader.onerror = () => reject(reader.error ?? new Error('Falha ao ler um arquivo.'));
    reader.readAsDataURL(part);
  });
}

/** Falso: o arquivo do app antigo não abre mais (fica de fora). Falta de espaço no Java interrompe tudo. */
async function send(target: 'zip' | 'file', name: string, bytes: Blob): Promise<boolean> {
  if (!bytes.size) return false;
  let first: string;
  try { first = await base64(bytes.slice(0, CHUNK)); } catch { return false; }
  BronzeMigration.begin(target, name);
  BronzeMigration.chunk(first);
  let complete = true;
  for (let at = CHUNK; at < bytes.size; at += CHUNK) {
    let part: string;
    try { part = await base64(bytes.slice(at, at + CHUNK)); } catch { complete = false; break; }
    BronzeMigration.chunk(part);
  }
  BronzeMigration.end();
  return complete;
}

function owner(): string {
  const saved = localStorage.getItem('bronze.mobile.storageOwner');
  if (saved) return saved;
  try { return (JSON.parse(BronzeMigration.session()) as { account?: { email?: string } }).account?.email?.trim() || 'device-local'; }
  catch { return 'device-local'; }
}

function fileName(name: string, fallback: string, allowed: RegExp, extension: string): string {
  const clean = name.replace(/[\\/:\u0000-\u001f]/g, '-').trim();
  if (clean.length <= 200 && allowed.test(clean)) return clean;
  return `${(fallback.replace(/[\\/:\u0000-\u001f]/g, '-').trim() || 'Arquivo').slice(0, 120)}.${extension}`;
}

const SF2 = /\.sf2$/i;
const AUDIO = /\.(wave?|aiff?|mp3|m4a|caf|aac|flac|ogg|opus)$/i;

interface FixedRecord { soundId: string; accountKey: string; file: Blob | null; nativeAssetKey?: string }
function fixedSounds(accountKey: string): Promise<FixedRecord[]> {
  return new Promise((resolve) => {
    const request = indexedDB.open('hookkeys-user-audio');
    request.onerror = () => resolve([]);
    request.onsuccess = () => {
      try {
        const all = request.result.transaction('fixed-soundfonts', 'readonly').objectStore('fixed-soundfonts').getAll();
        all.onsuccess = () => resolve((all.result as FixedRecord[]).filter(row => row.accountKey === accountKey));
        all.onerror = () => resolve([]);
      } catch { resolve([]); }
    };
  });
}

async function run(): Promise<void> {
  const email = owner();
  const account = email.trim().toLowerCase();
  const library = new SoundLibraryStore(email), effects = new EffectAudioStore(email), tracks = new TrackLibraryStore(email);
  const assets: Record<string, { path: string; name: string }> = {};
  let serial = 0;
  const add = async (id: string, name: string, bytes: Blob): Promise<boolean> => {
    if (serial >= 4000) return false;
    const path = `assets/${serial++}.${name.split('.').at(-1)!.toLowerCase()}`;
    if (!await send('zip', path, bytes)) return false;
    assets[id] = { path, name };
    return true;
  };

  // Bancos, presets e configurações (o mesmo estado que o backup leva).
  let state: Record<string, unknown> = {};
  try {
    const saved = JSON.parse(localStorage.getItem(`hookkeys.player-state.${account}`) ?? 'null') as { state?: unknown } | null;
    const source = { ...(saved?.state as Record<string, unknown> | undefined) };
    try { source.moduleView = JSON.parse(localStorage.getItem('hookkeys.moduleView') ?? 'null') ?? undefined; } catch { /* padrão */ }
    state = selectPortableState(source) as Record<string, unknown>;
  } catch { state = {}; }
  const hasState = !!state.banks;
  if (!hasState) {
    state = { version: 1, banks: { A: { name: 'A', presets: Array.from({ length: 16 }, () => ({ name: 'Empty', modules: [] })) } } };
  }

  BronzeMigration.progress('Trazendo seus timbres…');
  // Todos os SF2 do usuário, usados ou não em presets.
  for (const user of await library.listUser()) {
    const bytes = await library.getUserFile(user.id).catch(() => null);
    if (bytes) await add(`user:${user.id}`, fileName(user.fileName, user.name, SF2, 'sf2'), bytes);
  }
  // Timbres baixados da biblioteca: os que já são arquivos do aparelho só mudam de pasta.
  const fixed: Array<{ id: string; key?: string; file?: string }> = [];
  for (const row of await fixedSounds(account)) {
    if (row.nativeAssetKey) fixed.push({ id: row.soundId, key: row.nativeAssetKey });
    else if (row.file && await send('file', `${fixed.length}.sf2`, row.file)) fixed.push({ id: row.soundId, file: `${fixed.length}.sf2` });
  }

  BronzeMigration.progress('Trazendo seus efeitos…');
  for (let bank = 1; bank <= 8; bank++) {
    for (let slot = 1; slot <= 12; slot++) {
      const key = String(bank) as EffectBankId;
      const bytes = await effects.get(key, slot).catch(() => null);
      if (bytes) await add(`fx:${bank}:${slot}`, fileName(await effects.getFileName(key, slot).catch(() => null) ?? '', `Efeito ${bank}-${slot}`, AUDIO, 'wav'), bytes);
    }
  }

  const playlists: PortablePlaylists = await tracks.backupLibrary();
  const kept = new Set<string>();
  const all = playlists.tracks.length;
  for (const [index, track] of playlists.tracks.entries()) {
    BronzeMigration.progress(`Trazendo suas músicas… ${index + 1}/${all}`);
    const bytes = await tracks.getFile(track.id).catch(() => null);
    track.fileName = fileName(track.fileName, track.name, AUDIO, 'mp3');
    if (bytes && await add(`track:${track.id}`, track.fileName, bytes)) kept.add(track.id);
  }
  // Música cujo arquivo se perdeu no app antigo sai das listas, sem travar o resto.
  playlists.tracks = playlists.tracks.filter(track => kept.has(track.id));
  playlists.playlists = playlists.playlists.map(list => ({ ...list, trackIds: list.trackIds.filter(id => kept.has(id)) }));
  const blocks = new Set(playlists.blocks.map(block => block.id));
  for (const scope of Object.keys(playlists.layouts)) playlists.layouts[scope] = playlists.layouts[scope]!.filter(id => kept.has(id) || blocks.has(id));
  state.playlistLibrary = playlists;

  BronzeMigration.progress('Finalizando…');
  const records = (await tracks.listPlaylists()).find(list => list.id === MY_RECORD_PLAYLIST_ID);
  const recordings = (await tracks.list()).filter(track => isRecordingTrackId(track.id))
    .sort((a, b) => (records?.trackIds.indexOf(a.id) ?? 0) - (records?.trackIds.indexOf(b.id) ?? 0))
    .map(track => ({ name: track.name, file: `${track.id}.wav` }));

  const manifest = JSON.stringify({ format: 'bronze-keys', version: 1, state, assets });
  await send('zip', 'manifest.json', new Blob([manifest]));
  const color = (key: string) => localStorage.getItem(`bronze.appearance.${key}`) ?? undefined;
  BronzeMigration.finish(JSON.stringify({
    backup: hasState || serial > 0 || playlists.playlists.length > 0,
    unlocked: localStorage.getItem('bronze.libraryUnlocked') === '1',
    token: localStorage.getItem('bronze.libraryAccessToken') ?? undefined,
    colors: { background: color('background'), modules: color('modules'), fader: color('fader') },
    fixed, recordings,
  }));
}

void run().catch((error: unknown) => BronzeMigration.fail(error instanceof Error ? error.message : String(error)));
