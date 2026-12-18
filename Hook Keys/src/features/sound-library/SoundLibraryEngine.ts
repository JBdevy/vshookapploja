import type { SoundAssetGateway, SoundDownloadResponse } from './SoundAssetGateway';
import { SoundCatalog, type FixedSoundDefinition } from './SoundCatalog';
import { SoundLibraryStore, type InstalledFixedSound } from './SoundLibraryStore';
import { SoundPreviewPlayer } from './SoundPreviewPlayer';
import { androidCatalogStorage } from '../../platform/native/HookKeysNative';

export type SoundInstallPhase = 'downloading' | 'saving' | 'complete';

export interface SoundInstallProgress {
  soundId: string;
  phase: SoundInstallPhase;
  receivedBytes: number;
  totalBytes: number | null;
  percentage: number | null;
}

export type SoundInstallProgressListener = (progress: SoundInstallProgress) => void;

const MAX_SOUND_FILE_BYTES = 1024 * 1024 * 1024;
const DOWNLOAD_FLUSH_BYTES = 8 * 1024 * 1024;

export class SoundLibraryEngine {
  readonly preview: SoundPreviewPlayer;
  private readonly activeDownloads = new Map<string, Promise<InstalledFixedSound>>();

  constructor(
    readonly catalog: SoundCatalog,
    private readonly store: SoundLibraryStore,
    private readonly gateway: SoundAssetGateway,
  ) {
    this.preview = new SoundPreviewPlayer(gateway, store);
  }

  async isInstalled(soundId: string): Promise<boolean> {
    return (await this.store.getFixed(soundId)) !== null;
  }

  getInstalled(soundId: string): Promise<InstalledFixedSound | null> {
    return this.store.getFixed(soundId);
  }

  install(
    soundId: string,
    onProgress?: SoundInstallProgressListener,
    signal?: AbortSignal,
  ): Promise<InstalledFixedSound> {
    const running = this.activeDownloads.get(soundId);
    if (running) return running;
    const task = this.installOnce(soundId, onProgress, signal)
      .finally(() => this.activeDownloads.delete(soundId));
    this.activeDownloads.set(soundId, task);
    return task;
  }

  async remove(soundId: string): Promise<boolean> {
    const record = await this.store.getFixed(soundId);
    if (record?.nativeAssetKey && androidCatalogStorage.isAvailable()) {
      await androidCatalogStorage.remove(record.nativeAssetKey);
    }
    return this.store.removeFixed(soundId);
  }

  destroy(): void {
    this.preview.destroy();
  }

  private async installOnce(
    soundId: string,
    onProgress?: SoundInstallProgressListener,
    externalSignal?: AbortSignal,
  ): Promise<InstalledFixedSound> {
    const sound = this.requireSound(soundId);
    const existing = await this.store.getFixed(soundId);
    if (existing && existing.catalogVersion >= sound.catalogVersion) {
      if (existing.file) return existing;
      if (existing.nativeAssetKey &&
          (await androidCatalogStorage.availableKeys([existing.nativeAssetKey])).has(existing.nativeAssetKey)) return existing;
    }

    const controller = new AbortController();
    const abort = () => controller.abort(externalSignal?.reason);
    externalSignal?.addEventListener('abort', abort, { once: true });
    if (externalSignal?.aborted) abort();
    try {
      if (androidCatalogStorage.isAvailable()) {
        // Keep the existing storage keys for previously downloaded instruments.
        const identity = this.store.catalogAssetIdentity(soundId,
          JSON.stringify([sound.catalogVersion, sound.sf2ObjectKey, sound.sha256, sound.byteSize]));
        const asset = await androidCatalogStorage.download(identity, sound.sf2ObjectKey,
          controller.signal, (received, total) =>
            reportProgress(onProgress, soundId, 'downloading', received, total));
        const installed: InstalledFixedSound = {
          soundId, file: null, nativeAssetKey: asset.key, byteSize: asset.byteSize, sha256: asset.sha256,
          catalogVersion: sound.catalogVersion, installedAt: new Date().toISOString(),
        };
        try {
          await this.store.installFixed(installed);
        } catch (error) {
          await androidCatalogStorage.remove(asset.key).catch(() => {});
          throw error;
        }
        if (existing?.nativeAssetKey && existing.nativeAssetKey !== asset.key) {
          await androidCatalogStorage.remove(existing.nativeAssetKey).catch(() => {});
        }
        reportProgress(onProgress, soundId, 'complete', asset.byteSize, asset.byteSize);
        return installed;
      }
      const response = await this.gateway.openSoundfont(sound, controller.signal);
      const file = await readDownload(soundId, response, onProgress, controller.signal);
      if (controller.signal.aborted) {
        throw controller.signal.reason ?? new DOMException('Cancelado', 'AbortError');
      }
      reportProgress(onProgress, soundId, 'saving', file.size, response.byteSize);
      const installed: InstalledFixedSound = {
        soundId,
        file,
        byteSize: file.size,
        sha256: '',
        catalogVersion: sound.catalogVersion,
        installedAt: new Date().toISOString(),
      };
      await this.store.installFixed(installed);
      reportProgress(onProgress, soundId, 'complete', file.size, file.size);
      return installed;
    } finally {
      externalSignal?.removeEventListener('abort', abort);
    }
  }

  private requireSound(soundId: string): FixedSoundDefinition {
    const sound = this.catalog.get(soundId);
    if (!sound) throw new Error(`sound_not_found:${soundId}`);
    return sound;
  }
}

async function readDownload(
  soundId: string,
  response: SoundDownloadResponse,
  onProgress: SoundInstallProgressListener | undefined,
  signal: AbortSignal,
): Promise<Blob> {
  if (response.byteSize && response.byteSize > MAX_SOUND_FILE_BYTES) throw new Error('sound_too_large');
  if (!response.body) throw new Error('sound_download_body_missing');

  const reader = response.body.getReader();
  // Um SF2 grande (o Astoria Grand tem ~490 MB) não cabe inteiro na memória do
  // celular como pedaços soltos: a cada 8 MB os pedaços viram um Blob, que o
  // sistema guarda fora da memória do JavaScript.
  const parts: BlobPart[] = [];
  let pending: BlobPart[] = [];
  let pendingBytes = 0;
  let receivedBytes = 0;
  const flushPending = () => {
    if (pending.length === 0) return;
    parts.push(new Blob(pending));
    pending = [];
    pendingBytes = 0;
  };
  try {
    while (true) {
      if (signal.aborted) throw signal.reason ?? new DOMException('Cancelado', 'AbortError');
      const result = await reader.read();
      if (result.done) break;
      receivedBytes += result.value.byteLength;
      if (receivedBytes > MAX_SOUND_FILE_BYTES) throw new Error('sound_too_large');
      // O fetch já entrega um Uint8Array independente. Guardá-lo diretamente
      // evita manter uma segunda cópia de todo o SF2 na memória. O TS tipa o
      // buffer como ArrayBufferLike (poderia ser compartilhado); aqui é sempre
      // um ArrayBuffer comum.
      pending.push(result.value as unknown as BlobPart);
      pendingBytes += result.value.byteLength;
      if (pendingBytes >= DOWNLOAD_FLUSH_BYTES) flushPending();
      reportProgress(onProgress, soundId, 'downloading', receivedBytes, response.byteSize);
    }
  } catch (error) {
    await reader.cancel(error).catch(() => undefined);
    throw error;
  } finally {
    reader.releaseLock();
  }
  flushPending();

  if (receivedBytes === 0) throw new Error('sound_download_empty');
  if (response.byteSize && receivedBytes !== response.byteSize) throw new Error('sound_download_incomplete');
  const file = new Blob(parts, { type: response.mimeType });
  const header = new Uint8Array(await file.slice(0, 12).arrayBuffer());
  if (header.length !== 12 || String.fromCharCode(...header.subarray(0, 4)) !== 'RIFF' ||
      String.fromCharCode(...header.subarray(8)) !== 'sfbk') throw new Error('sound_integrity_failed');
  const riffSize = new DataView(header.buffer).getUint32(4, true) + 8;
  if (riffSize > file.size) throw new Error('sound_download_incomplete');
  return file;
}

function reportProgress(
  listener: SoundInstallProgressListener | undefined,
  soundId: string,
  phase: SoundInstallPhase,
  receivedBytes: number,
  totalBytes: number | null,
): void {
  listener?.({
    soundId,
    phase,
    receivedBytes,
    totalBytes,
    percentage: totalBytes ? Math.min(100, Math.round((receivedBytes / totalBytes) * 100)) : null,
  });
}

export { MAX_SOUND_FILE_BYTES };
