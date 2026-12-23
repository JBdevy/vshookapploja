// Playlist fixa "Loops": os WAV da pasta 23-Loops do R2, igual ao app da loja.
// A lista é a mesma do iPad/Mac (ios/App/App/BronzeLoops/r2-loops.json): um arquivo só para todas as plataformas.
import catalog from '../../../ios/App/App/BronzeLoops/r2-loops.json';

export const LOOPS_PLAYLIST_ID = 'playlist-loops';
export const LOOPS_NAME = 'Loops';
const TRACK_PREFIX = 'loop-r2-';
/** Maior WAV aceito (os loops têm ~1,5 MB). */
export const CATALOG_LOOP_MAX_BYTES = 64 * 1024 * 1024;

export interface CatalogLoop {
  key: string;
  name: string;
  size: number;
  fileName: string;
  /** Id da música depois de baixada: o mesmo loop sempre cai no mesmo id. */
  trackId: string;
}

function slug(text: string): string {
  return text.toLowerCase().normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
}

export const CATALOG_LOOPS: readonly CatalogLoop[] = catalog.files.map(({ key, name, size }) => ({
  key,
  name,
  size,
  fileName: key.split('/').pop() ?? `${name}.wav`,
  trackId: `${TRACK_PREFIX}${slug(name)}`,
}));

export function catalogLoopUrl(loop: CatalogLoop): string {
  return `https://${catalog.host}/${loop.key.split('/').map(encodeURIComponent).join('/')}`;
}

export function isLoopsPlaylist(id: string | null | undefined): boolean {
  return id === LOOPS_PLAYLIST_ID;
}

export function isCatalogLoopTrackId(id: string | null | undefined): boolean {
  return typeof id === 'string' && id.startsWith(TRACK_PREFIX);
}

/** Confere que os bytes baixados são um WAV de verdade (RIFF....WAVE). */
export async function isWaveBlob(blob: Blob): Promise<boolean> {
  if (blob.size < 12 || blob.size > CATALOG_LOOP_MAX_BYTES) return false;
  const header = new Uint8Array(await blob.slice(0, 12).arrayBuffer());
  const text = (from: number) => String.fromCharCode(...header.slice(from, from + 4));
  return text(0) === 'RIFF' && text(8) === 'WAVE';
}
