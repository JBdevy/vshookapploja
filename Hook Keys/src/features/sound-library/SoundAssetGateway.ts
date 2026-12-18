import type { FixedSoundDefinition } from './SoundCatalog';

export interface SoundDownloadResponse {
  body: ReadableStream<Uint8Array> | null;
  byteSize: number | null;
  mimeType: string;
}

export interface SoundAssetGateway {
  downloadPreview(sound: FixedSoundDefinition, signal: AbortSignal): Promise<Blob>;
  openSoundfont(sound: FixedSoundDefinition, signal: AbortSignal): Promise<SoundDownloadResponse>;
}

const instrumentOrigin = 'https://pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev';

function downloadUrl(reference: string): string {
  const asset = new URL(reference);
  if (asset.origin !== instrumentOrigin || asset.username || asset.password) throw new Error('sound_catalog_url_invalid');
  if (document.documentElement.dataset.platform !== 'android') return asset.href;
  // Capacitor streams this same-origin GET from the native HTTP connection. No CORS
  // grant or base64 copy of a multi-hundred-megabyte SoundFont is needed.
  const native = new URL('/_capacitor_http_interceptor_', location.origin);
  native.searchParams.set('u', asset.href);
  return native.href;
}

export class HttpSoundAssetGateway implements SoundAssetGateway {
  async downloadPreview(sound: FixedSoundDefinition, signal: AbortSignal): Promise<Blob> {
    const url = downloadUrl(sound.previewObjectKey);
    const response = await fetch(url, { method: 'GET', signal, cache: 'no-store', credentials: 'omit', referrerPolicy: 'no-referrer' });
    if (!response.ok) throw new Error(`sound_preview_download_failed:${response.status}`);
    const file = await response.blob();
    if (file.size === 0) throw new Error('sound_preview_download_empty');
    return file;
  }

  async openSoundfont(
    sound: FixedSoundDefinition,
    signal: AbortSignal,
  ): Promise<SoundDownloadResponse> {
    const url = downloadUrl(sound.sf2ObjectKey);
    const response = await fetch(url, { method: 'GET', signal, cache: 'no-store', credentials: 'omit', referrerPolicy: 'no-referrer' });
    if (response.status !== 200) throw new Error(`sound_download_failed:${response.status}`);
    const encoding = response.headers.get('content-encoding');
    const rawSize = !encoding || encoding === 'identity' ? Number(response.headers.get('content-length')) : 0;
    return {
      body: response.body,
      byteSize: Number.isSafeInteger(rawSize) && rawSize > 0 ? rawSize : null,
      mimeType: response.headers.get('content-type') || 'application/octet-stream',
    };
  }
}
