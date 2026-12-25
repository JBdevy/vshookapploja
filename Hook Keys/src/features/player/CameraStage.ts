import { Muxer, StreamTarget } from 'mp4-muxer';
import { hookKeysNative } from '../../platform/native/HookKeysNative';
import { RECORD_SOURCES } from '../tracks/RecordingController';
import {
  FULL_KEYBOARD_RANGE,
  PerformanceKeyboardController,
  SPLIT_KEYBOARD_RANGE,
  createPerformanceKeysMarkup,
  type PerformanceKeyboardStyle,
} from './PerformanceKeyboard';

// CAM (botão à direita do REC), igual ao iPad e ao Mac: a tela toda vira a câmera
// (frontal primeiro; dá para escolher qualquer câmera, a qualidade e um filtro).
// Por cima ficam o teclado e o display de acordes do MIDI 1, cada um arrastável.
// O REC de dentro da câmera grava o vídeo com o áudio interno do Bronze Keys, usando
// as mesmas fontes da Config Rec. O vídeo sai como a tela (câmera com o filtro +
// teclado + display), sem os botões. O MP4 é montado aqui (WebCodecs) e o app só grava
// o arquivo: no Android vai para a galeria, no computador pergunta onde salvar.

export const CAMERA_QUALITY_KEY = 'bronze.cam.quality';
export const CAMERA_FILTER_KEY = 'bronze.cam.filter';
export const CAMERA_MIC_KEY = 'bronze.cam.mic';
/** Entrada do microfone: 'device' (o do aparelho, padrão) ou 'external' (a placa de áudio). */
export const CAMERA_MIC_INPUT_KEY = 'bronze.cam.micInput';

type CameraQualityId = '720p' | '1080p' | '4K';
const QUALITIES: ReadonlyArray<{ id: CameraQualityId; width: number; height: number; bitrate: number }> = [
  { id: '720p', width: 1280, height: 720, bitrate: 6_000_000 },
  { id: '1080p', width: 1920, height: 1080, bitrate: 12_000_000 },
  { id: '4K', width: 3840, height: 2160, bitrate: 40_000_000 },
];

interface CameraFilter {
  name: string;
  sepia: number;
  saturation: number;
  contrast: number;
  brightness: number;
  tint?: readonly [number, number, number, number];
}

function cameraFilter(name: string, values: Partial<Omit<CameraFilter, 'name'>> = {}): CameraFilter {
  return { name, sepia: 0, saturation: 1, contrast: 1, brightness: 1, ...values };
}

/** Os mesmos filtros do iPad e do Mac (as contas do filtro CSS e uma cor por cima). */
export const CAMERA_FILTERS: readonly CameraFilter[] = [
  cameraFilter('Normal'),
  cameraFilter('P&B', { saturation: 0, contrast: 1.08 }),
  cameraFilter('Noir', { saturation: 0, contrast: 1.45, brightness: 0.92 }),
  cameraFilter('Sépia', { sepia: 0.85 }),
  cameraFilter('Vívido', { saturation: 1.6, contrast: 1.12, brightness: 1.03 }),
  cameraFilter('Quente', { saturation: 1.2, contrast: 1.04, brightness: 1.04, tint: [255, 140, 40, 0.12] }),
  cameraFilter('Frio', { saturation: 0.95, contrast: 1.04, brightness: 1.04, tint: [40, 110, 255, 0.12] }),
  cameraFilter('Fade', { saturation: 0.65, contrast: 0.82, brightness: 1.1 }),
  cameraFilter('Neon', { saturation: 1.3, contrast: 1.15, brightness: 0.98, tint: [192, 77, 255, 0.14] }),
];
export const CAMERA_QUALITY_IDS: readonly string[] = QUALITIES.map(({ id }) => id);
export const CAMERA_FILTER_NAMES: readonly string[] = CAMERA_FILTERS.map(({ name }) => name);

function storedQuality(): CameraQualityId {
  const value = readStorage(CAMERA_QUALITY_KEY);
  return QUALITIES.find(({ id }) => id === value)?.id ?? '1080p';
}

function storedFilter(): CameraFilter {
  const value = readStorage(CAMERA_FILTER_KEY);
  return CAMERA_FILTERS.find(({ name }) => name === value) ?? CAMERA_FILTERS[0]!;
}

function readStorage(key: string): string | null {
  try { return window.localStorage.getItem(key); } catch { return null; }
}

function writeStorage(key: string, value: string): void {
  try { window.localStorage.setItem(key, value); } catch { /* sem storage */ }
}

/** Para o backup: o que está salvo agora. */
export function cameraPreferences(): {
  cameraQuality: string; cameraFilter: string; cameraMic: boolean; cameraMicInput: 'device' | 'external'; cameraLayout: Record<string, unknown>;
} {
  return {
    cameraQuality: storedQuality(), cameraFilter: storedFilter().name, cameraMic: readStorage(CAMERA_MIC_KEY) === '1',
    cameraMicInput: readStorage(CAMERA_MIC_INPUT_KEY) === 'external' ? 'external' : 'device',
    cameraLayout: cameraLayoutJson(storedCameraLayout()),
  };
}

/** Do backup: só valores conhecidos; o resto fica como está. */
export function restoreCameraPreferences(quality: unknown, filter: unknown, mic?: unknown, micInput?: unknown, cameraLayout?: unknown): void {
  if (cameraLayout && typeof cameraLayout === 'object') {
    Object.assign(layout, parseCameraLayout(cameraLayout));
    saveCameraLayout();
  }
  if (typeof mic === 'boolean') writeStorage(CAMERA_MIC_KEY, mic ? '1' : '0');
  if (micInput === 'device' || micInput === 'external') writeStorage(CAMERA_MIC_INPUT_KEY, micInput);
  if (typeof quality === 'string' && CAMERA_QUALITY_IDS.includes(quality)) writeStorage(CAMERA_QUALITY_KEY, quality);
  if (typeof filter === 'string' && CAMERA_FILTER_NAMES.includes(filter)) writeStorage(CAMERA_FILTER_KEY, filter);
}

function filterCss(filter: CameraFilter): string {
  if (filter.name === 'Normal') return 'none';
  return `sepia(${filter.sepia}) saturate(${filter.saturation}) contrast(${filter.contrast}) brightness(${filter.brightness})`;
}

function tintCss(filter: CameraFilter): string {
  const tint = filter.tint;
  return tint ? `rgba(${tint[0]}, ${tint[1]}, ${tint[2]}, ${tint[3]})` : 'transparent';
}

function escapeMarkup(value: string): string {
  return value.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;').replaceAll("'", '&#039;');
}

const KEYBOARD_SCALES = [0.4, 2] as const;
const CHORD_SCALES = [0.5, 3] as const;
export const CAMERA_LAYOUT_KEY = 'bronze.cam.layout';
type CameraPositionKey = 'keyboardLandscape' | 'keyboardPortrait' | 'chordLandscape' | 'chordPortrait';
const CAMERA_POSITION_KEYS: readonly CameraPositionKey[] = ['keyboardLandscape', 'keyboardPortrait', 'chordLandscape', 'chordPortrait'];

/** Posição (centro em frações da tela, uma para a paisagem e outra para a vertical), visibilidade e zoom do
 * teclado e do display. Fica salvo (volta como estava ao abrir o app de novo) e vai no backup ("cameraLayout"). */
interface CameraLayout {
  positions: Partial<Record<CameraPositionKey, { x: number; y: number }>>;
  showKeyboard: boolean;
  showChords: boolean;
  /** Zoom (pinça; no desktop, rolagem na alça do teclado e no display). */
  keyboardScale: number;
  chordScale: number;
}

function clampNumber(value: unknown, low: number, high: number): number | null {
  return typeof value === 'number' && Number.isFinite(value) ? Math.min(high, Math.max(low, value)) : null;
}

/** Lê o formato salvo/do backup; o que não for válido fica no padrão. */
function parseCameraLayout(value: unknown): CameraLayout {
  const source = value && typeof value === 'object' ? value as Record<string, unknown> : {};
  const positions: CameraLayout['positions'] = {};
  for (const key of CAMERA_POSITION_KEYS) {
    const point = source[key] as { x?: unknown; y?: unknown } | undefined;
    const x = clampNumber(point?.x, 0, 1);
    const y = clampNumber(point?.y, 0, 1);
    if (x !== null && y !== null) positions[key] = { x, y };
  }
  return {
    positions,
    showKeyboard: typeof source.showKeyboard === 'boolean' ? source.showKeyboard : true,
    showChords: typeof source.showChords === 'boolean' ? source.showChords : true,
    keyboardScale: clampNumber(source.keyboardScale, KEYBOARD_SCALES[0], KEYBOARD_SCALES[1]) ?? 1,
    chordScale: clampNumber(source.chordScale, CHORD_SCALES[0], CHORD_SCALES[1]) ?? 1,
  };
}

function storedCameraLayout(): CameraLayout {
  try { return parseCameraLayout(JSON.parse(readStorage(CAMERA_LAYOUT_KEY) ?? 'null')); } catch { return parseCameraLayout(null); }
}

function cameraLayoutJson(value: CameraLayout): Record<string, unknown> {
  return {
    ...value.positions,
    showKeyboard: value.showKeyboard, showChords: value.showChords,
    keyboardScale: value.keyboardScale, chordScale: value.chordScale,
  };
}

const layout: CameraLayout = storedCameraLayout();

function saveCameraLayout(): void {
  writeStorage(CAMERA_LAYOUT_KEY, JSON.stringify(cameraLayoutJson(layout)));
}

function positionKey(kind: 'keyboard' | 'chord', stage: { width: number; height: number }): CameraPositionKey {
  return `${kind}${stage.height > stage.width ? 'Portrait' : 'Landscape'}`;
}

export interface CameraStageHost {
  container: HTMLElement;
  keyboardStyle: PerformanceKeyboardStyle;
  phone: boolean;
  onNote: (noteNumber: number, pressed: boolean, velocity: number) => string | null | void;
  heldMidiNotes: () => Iterable<number>;
  chordText: () => string;
  recordSources: () => number;
  canRecord: () => boolean;
  audioRecordingBusy: () => boolean;
  setStatus: (message: string) => void;
  onClose: () => void;
  /** Altura das teclas do teclado do player (o mesmo tamanho na câmera). */
  keyboardHeight: () => number | null;
  /** Tablet: com a câmera a tela gira também para a vertical; gravando, fica travada. Celular: a câmera
   * fica em pé ('portrait') e, deitado, só o teclado e o display giram. Devolve false onde o app não
   * controla a rotação (desktop). */
  setRotation: (mode: 'free' | 'locked' | 'landscape' | 'portrait') => boolean;
}

/** Microfone gravando junto, misturado ao áudio do Bronze Keys no fim. No Android grava pelo app
 * (WAV, com a entrada escolhida); no computador pelo navegador (Opus/WebM). */
interface MicRecording {
  stop: () => void;
  /** O áudio para decodificar e quando o primeiro pedaço foi gravado (relógio do performance.now()). */
  result: Promise<{ data: ArrayBuffer; startedAt: number } | null>;
}

interface MicInput {
  id: string;
  name: string;
  builtIn: boolean;
}

/** Microfone do próprio computador pelo nome (o resto é placa/interface). */
const BUILT_IN_MIC = /built-?in|intern|integrad|macbook|imac|array|realtek|conexant/i;

interface ActiveRecording {
  mic: MicRecording | null;
  canvas: HTMLCanvasElement;
  context: CanvasRenderingContext2D;
  encoder: VideoEncoder;
  muxer: Muxer<StreamTarget>;
  audioCodec: 'aac' | 'opus';
  writes: Promise<void>;
  writeFailed: boolean;
  recordingId: string;
  audioStartedAt: number;
  videoStartedAt: number | null;
  lastTimestamp: number;
  frameIndex: number;
  lastFrameAt: number;
  animation: number | null;
  watch: number | null;
  startedAt: number;
}

const FRAME_INTERVAL = 1000 / 30;
const WRITE_CHUNK = 1 << 20;
const AUDIO_RATE = 48_000;

function bytesToBase64(bytes: Uint8Array): string {
  let binary = '';
  for (let offset = 0; offset < bytes.length; offset += 0x8000) {
    binary += String.fromCharCode(...bytes.subarray(offset, offset + 0x8000));
  }
  return window.btoa(binary);
}

function base64ToBytes(base64: string): Uint8Array {
  const binary = window.atob(base64);
  const bytes = new Uint8Array(binary.length);
  for (let index = 0; index < binary.length; index += 1) bytes[index] = binary.charCodeAt(index);
  return bytes;
}

/** WAV do motor (PCM 16/24/32 ou float) em canais separados. */
function decodeWav(bytes: Uint8Array): { sampleRate: number; channels: Float32Array<ArrayBuffer>[] } {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const text = (offset: number) => String.fromCharCode(...bytes.subarray(offset, offset + 4));
  if (text(0) !== 'RIFF' || text(8) !== 'WAVE') throw new Error('wav');
  let format = 1;
  let channelCount = 2;
  let sampleRate = AUDIO_RATE;
  let bits = 16;
  let dataOffset = -1;
  let dataSize = 0;
  for (let offset = 12; offset + 8 <= bytes.length;) {
    const id = text(offset);
    const size = view.getUint32(offset + 4, true);
    const body = offset + 8;
    if (id === 'fmt ') {
      format = view.getUint16(body, true);
      channelCount = view.getUint16(body + 2, true);
      sampleRate = view.getUint32(body + 4, true);
      bits = view.getUint16(body + 14, true);
      // WAVE_FORMAT_EXTENSIBLE: o formato de verdade vem no subformato.
      if (format === 0xfffe && size >= 26) format = view.getUint16(body + 24, true);
    } else if (id === 'data') {
      dataOffset = body;
      // Gravação fechada às pressas pode ficar com o tamanho zerado: vale o que existe.
      dataSize = size > 0 && body + size <= bytes.length ? size : bytes.length - body;
      break;
    }
    offset = body + size + (size % 2);
  }
  if (dataOffset < 0 || channelCount < 1) throw new Error('wav');
  const bytesPerSample = bits / 8;
  const frames = Math.floor(dataSize / (bytesPerSample * channelCount));
  const channels = Array.from({ length: Math.min(2, channelCount) }, () => new Float32Array(frames));
  for (let frame = 0; frame < frames; frame += 1) {
    for (let channel = 0; channel < channels.length; channel += 1) {
      const at = dataOffset + (frame * channelCount + channel) * bytesPerSample;
      let value = 0;
      if (format === 3 && bits === 32) value = view.getFloat32(at, true);
      else if (bits === 16) value = view.getInt16(at, true) / 32768;
      else if (bits === 24) {
        const raw = bytes[at]! | (bytes[at + 1]! << 8) | (bytes[at + 2]! << 16);
        value = ((raw << 8) >> 8) / 8388608;
      } else if (bits === 32) value = view.getInt32(at, true) / 2147483648;
      channels[channel]![frame] = value;
    }
  }
  if (channels.length === 1) channels.push(channels[0]!.slice());
  return { sampleRate, channels };
}

export class CameraStage {
  private root: HTMLElement | null = null;
  private video: HTMLVideoElement | null = null;
  private stream: MediaStream | null = null;
  private keyboard: PerformanceKeyboardController | null = null;
  private devices: MediaDeviceInfo[] = [];
  private deviceId: string | null = null;
  private mirrored = true;
  private qualities: CameraQualityId[] = [];
  private quality: CameraQualityId = storedQuality();
  private filter: CameraFilter = storedFilter();
  private recording: ActiveRecording | null = null;
  private finishing = false;
  private clock: number | null = null;
  private baseKeysHeight = 0;
  private micEnabled = readStorage(CAMERA_MIC_KEY) === '1';
  private micStream: MediaStream | null = null;
  /** Android: o microfone grava pelo app (o navegador interno não escolhe a entrada). */
  private readonly nativeMic = hookKeysNative.nativeMicCapture;
  private nativeMicReady = false;
  private micInputs: MicInput[] = [];
  private micInputId: string | null = null;
  private stopWatchingInputs: (() => void) | null = null;
  private chordBase: { width: number; height: number; font: number } | null = null;
  /** Celular deitado (a tela fica em pé): o teclado e o display giram 90 ou -90 graus. */
  private turn: 0 | 90 | -90 = 0;
  private readonly onMotion = (event: DeviceMotionEvent) => {
    if (!this.host.phone || !this.root || this.recording || this.finishing) return;
    const gravity = event.accelerationIncludingGravity;
    if (gravity?.x == null || gravity.y == null) return;
    const x = gravity.x / 9.81;
    const y = gravity.y / 9.81;
    let next = this.turn;
    // No Android o eixo que aponta para cima mede +1: alto do celular para a esquerda dá x positivo.
    if (Math.abs(x) > 0.65 && Math.abs(x) > Math.abs(y) + 0.15) next = x > 0 ? 90 : -90;
    else if (y > 0.65 && Math.abs(y) > Math.abs(x) + 0.15) next = 0;
    if (next === this.turn) return;
    this.keyboard?.releaseTouches();
    this.turn = next;
    this.applyTurn();
  };
  private readonly handleResize = () => this.applyTurn();

  constructor(private readonly host: CameraStageHost) {}

  get isOpen(): boolean {
    return this.root !== null;
  }

  async open(): Promise<void> {
    if (this.root) return;
    const root = document.createElement('section');
    root.className = 'camera-stage';
    root.setAttribute('role', 'dialog');
    root.setAttribute('aria-modal', 'true');
    root.setAttribute('aria-label', 'Câmera');
    const [first, last] = this.host.phone ? SPLIT_KEYBOARD_RANGE : FULL_KEYBOARD_RANGE;
    root.innerHTML = `
      <video class="camera-stage__video" playsinline muted autoplay></video>
      <div class="camera-stage__tint" aria-hidden="true"></div>
      <p class="camera-stage__message" data-camera-message hidden></p>
      <div class="camera-stage__overlay" data-camera-overlay>
      <div class="camera-stage__keyboard" data-camera-box="keyboard">
        <div class="camera-stage__grip" data-camera-grip aria-label="Arrastar o teclado"><i></i></div>
        <div class="performance-keyboard performance-keyboard--${this.host.keyboardStyle} camera-stage__keys" data-camera-keys>
          <div class="performance-keyboard__scroller">${createPerformanceKeysMarkup(first, last)}</div>
        </div>
      </div>
      <output class="camera-stage__chord" data-camera-box="chord" aria-label="Display de acordes">–</output>
      </div>
      <div class="camera-stage__top" data-camera-controls>
        <button class="camera-stage__toggle camera-stage__mic" type="button" data-camera-action="mic"${this.host.canRecord() ? '' : ' hidden'}><span aria-hidden="true"></span></button>
        <label class="camera-stage__menu camera-stage__menu--micinput" aria-label="Entrada do microfone" hidden>
          <span aria-hidden="true"></span><b data-camera-micinput-label></b><select data-camera-select="micinput"></select>
        </label>
        <button class="camera-stage__toggle camera-stage__toggle--keyboard" type="button" data-camera-action="keyboard">Keyboard</button>
        <button class="camera-stage__toggle camera-stage__toggle--chords" type="button" data-camera-action="chords">Acordes</button>
        <label class="camera-stage__menu camera-stage__menu--quality" aria-label="Qualidade da gravação">
          <b data-camera-quality-label>${this.quality}</b><select data-camera-select="quality"></select>
        </label>
      </div>
      <div class="camera-stage__bottom" data-camera-bottom>
        <div class="camera-stage__side">
          <button class="camera-stage__back" type="button" data-camera-action="close" aria-label="Voltar"><span aria-hidden="true"></span>Voltar</button>
        </div>
        <div class="camera-stage__center">
          <span class="camera-stage__clock" data-camera-clock hidden>0:00</span>
          <button class="camera-stage__shutter" type="button" data-camera-action="rec" aria-label="Gravar vídeo"${this.host.canRecord() ? '' : ' hidden'}><i aria-hidden="true"></i></button>
        </div>
        <div class="camera-stage__side camera-stage__side--end">
          <label class="camera-stage__menu camera-stage__menu--filter" aria-label="Filtro">
            <span aria-hidden="true"></span><b data-camera-filter-label></b><select data-camera-select="filter">
              ${CAMERA_FILTERS.map(({ name }) => `<option value="${escapeMarkup(name)}">${escapeMarkup(name)}</option>`).join('')}
            </select>
          </label>
          <label class="camera-stage__menu camera-stage__menu--camera" aria-label="Câmera">
            <span aria-hidden="true"></span><select data-camera-select="camera"></select>
          </label>
        </div>
      </div>
    `;
    // Teclas da mesma altura do teclado do player.
    const keysHeight = this.host.keyboardHeight();
    if (keysHeight && keysHeight > 0) root.style.setProperty('--cam-keys-h', `${Math.round(keysHeight)}px`);
    this.host.container.append(root);
    this.root = root;
    this.host.setRotation(this.host.phone ? 'portrait' : 'free');
    this.turn = 0;
    if (this.host.phone) window.addEventListener('devicemotion', this.onMotion);
    this.video = root.querySelector('video');
    const keys = root.querySelector<HTMLElement>('[data-camera-keys]');
    if (keys) {
      this.keyboard = new PerformanceKeyboardController(keys, () => {}, this.host.onNote);
      this.keyboard.mount();
      this.keyboard.setKeyLighting(true);
      for (const note of this.host.heldMidiNotes()) this.keyboard.setMidiNote(note, true);
      this.baseKeysHeight = keys.getBoundingClientRect().height;
    }
    const chordBox = root.querySelector<HTMLElement>('[data-camera-box="chord"]');
    if (chordBox) {
      const style = getComputedStyle(chordBox);
      this.chordBase = { width: parseFloat(style.width), height: parseFloat(style.height), font: parseFloat(style.fontSize) };
    }
    this.applyZoom();
    if (this.micEnabled && this.host.canRecord()) void this.setMic(true);
    root.addEventListener('click', this.onClick);
    root.addEventListener('change', this.onChange);
    this.attachDrag(root.querySelector<HTMLElement>('[data-camera-grip]'), root.querySelector<HTMLElement>('[data-camera-box="keyboard"]'), 'keyboard');
    const chord = root.querySelector<HTMLElement>('[data-camera-box="chord"]');
    this.attachDrag(chord, chord, 'chord');
    window.addEventListener('resize', this.handleResize);
    this.setChord(this.host.chordText());
    this.applyFilter();
    this.renderToggles();
    requestAnimationFrame(() => this.placeBoxes());
    await this.startCamera(null);
  }

  close(): void {
    if (!this.root) return;
    if (this.recording) void this.stopRecording();
    this.stopStream();
    this.stopMic();
    this.keyboard?.destroy();
    this.keyboard = null;
    window.removeEventListener('resize', this.handleResize);
    window.removeEventListener('devicemotion', this.onMotion);
    const root = this.root;
    this.root = null;
    this.video = null;
    const finish = () => {
      root.remove();
      this.host.onClose();
    };
    // Na vertical, a tela volta para a paisagem antes de mostrar o player de novo.
    if (this.host.setRotation('landscape') && window.innerHeight > window.innerWidth) {
      let done = false;
      const end = () => {
        if (done) return;
        done = true;
        window.removeEventListener('resize', onResize);
        finish();
      };
      const onResize = () => { if (window.innerWidth >= window.innerHeight) end(); };
      window.addEventListener('resize', onResize);
      window.setTimeout(end, 900);
    } else {
      finish();
    }
  }

  setChord(text: string): void {
    const output = this.root?.querySelector<HTMLElement>('[data-camera-box="chord"]');
    if (output && output.textContent !== text) output.textContent = text;
  }

  setMidiNote(noteNumber: number, pressed: boolean): void {
    this.keyboard?.setMidiNote(noteNumber, pressed);
  }

  /** REC mapeado no MIDI com o CAM aberto: liga e desliga o vídeo, sem confirmação. */
  toggleRecordFromMidi(): void {
    if (this.recording) void this.stopRecording();
    else void this.startRecording();
  }

  // ---- Câmera ---------------------------------------------------------------

  private stopStream(): void {
    for (const track of this.stream?.getTracks() ?? []) track.stop();
    this.stream = null;
  }

  private message(text: string | null): void {
    const element = this.root?.querySelector<HTMLElement>('[data-camera-message]');
    if (!element) return;
    element.hidden = !text;
    element.textContent = text ?? '';
  }

  private async startCamera(deviceId: string | null): Promise<void> {
    if (!navigator.mediaDevices?.getUserMedia) {
      this.message('Nenhuma câmera encontrada.');
      return;
    }
    const quality = QUALITIES.find(({ id }) => id === this.quality) ?? QUALITIES[1]!;
    this.stopStream();
    try {
      const stream = await navigator.mediaDevices.getUserMedia({
        audio: false,
        video: {
          ...(deviceId ? { deviceId: { exact: deviceId } } : { facingMode: 'user' }),
          width: { ideal: quality.width },
          height: { ideal: quality.height },
          frameRate: { ideal: 30 },
        },
      });
      if (!this.root) {
        for (const track of stream.getTracks()) track.stop();
        return;
      }
      this.stream = stream;
      const track = stream.getVideoTracks()[0];
      const settings = track?.getSettings() ?? {};
      this.deviceId = settings.deviceId ?? deviceId;
      // A frontal (e a webcam do computador) aparece espelhada, como no iPad e no Mac.
      this.mirrored = settings.facingMode !== 'environment';
      this.root.classList.toggle('is-mirrored', this.mirrored);
      const capabilities = typeof track?.getCapabilities === 'function' ? track.getCapabilities() : null;
      const longest = Math.max(capabilities?.width?.max ?? 1920, capabilities?.height?.max ?? 1080);
      const shortest = Math.min(capabilities?.width?.max ?? 1920, capabilities?.height?.max ?? 1080);
      this.qualities = QUALITIES.filter(({ width, height }) => width <= longest && height <= shortest).map(({ id }) => id);
      if (!this.qualities.length) this.qualities = ['720p'];
      if (!this.qualities.includes(this.quality)) {
        this.quality = [...this.qualities].reverse().find((id) => QUALITIES.findIndex((q) => q.id === id) < QUALITIES.findIndex((q) => q.id === this.quality))
          ?? this.qualities[0]!;
      }
      if (this.video) {
        this.video.srcObject = stream;
        void this.video.play().catch(() => {});
      }
      this.message(null);
      this.devices = (await navigator.mediaDevices.enumerateDevices()).filter(({ kind }) => kind === 'videoinput');
      this.renderMenus();
    } catch (error) {
      const denied = error instanceof DOMException && (error.name === 'NotAllowedError' || error.name === 'SecurityError');
      this.message(denied ? 'Sem acesso à câmera. Libere o Bronze Keys nas configurações do sistema.' : 'Nenhuma câmera encontrada.');
    }
  }

  private renderMenus(): void {
    const root = this.root;
    if (!root) return;
    const camera = root.querySelector<HTMLSelectElement>('[data-camera-select="camera"]');
    if (camera) {
      camera.innerHTML = this.devices.map((device, index) => `
        <option value="${escapeMarkup(device.deviceId)}"${device.deviceId === this.deviceId ? ' selected' : ''}>${escapeMarkup(device.label || `Câmera ${index + 1}`)}</option>
      `).join('');
    }
    const quality = root.querySelector<HTMLSelectElement>('[data-camera-select="quality"]');
    if (quality) {
      quality.innerHTML = this.qualities.map((id) => `<option value="${id}"${id === this.quality ? ' selected' : ''}>${id}</option>`).join('');
    }
    const label = root.querySelector<HTMLElement>('[data-camera-quality-label]');
    if (label) label.textContent = this.quality;
    this.renderBusy();
  }

  private applyFilter(): void {
    const root = this.root;
    if (!root) return;
    if (this.video) this.video.style.filter = filterCss(this.filter);
    const tint = root.querySelector<HTMLElement>('.camera-stage__tint');
    if (tint) tint.style.background = tintCss(this.filter);
    const select = root.querySelector<HTMLSelectElement>('[data-camera-select="filter"]');
    if (select) select.value = this.filter.name;
    const label = root.querySelector<HTMLElement>('[data-camera-filter-label]');
    if (label) {
      label.textContent = this.filter.name === 'Normal' ? '' : this.filter.name;
      label.hidden = this.filter.name === 'Normal';
    }
  }

  private renderToggles(): void {
    const root = this.root;
    if (!root) return;
    root.querySelector('[data-camera-box="keyboard"]')?.toggleAttribute('hidden', !layout.showKeyboard);
    root.querySelector('[data-camera-box="chord"]')?.toggleAttribute('hidden', !layout.showChords);
    const keyboard = root.querySelector<HTMLElement>('[data-camera-action="keyboard"]');
    keyboard?.setAttribute('aria-pressed', String(layout.showKeyboard));
    keyboard?.setAttribute('aria-label', layout.showKeyboard ? 'Ocultar teclado' : 'Mostrar teclado');
    const chords = root.querySelector<HTMLElement>('[data-camera-action="chords"]');
    chords?.setAttribute('aria-pressed', String(layout.showChords));
    chords?.setAttribute('aria-label', layout.showChords ? 'Ocultar display de acordes' : 'Mostrar display de acordes');
    const mic = root.querySelector<HTMLElement>('[data-camera-action="mic"]');
    mic?.setAttribute('aria-pressed', String(this.micEnabled));
    mic?.setAttribute('aria-label', this.micEnabled ? 'Desligar o microfone' : 'Ligar o microfone');
  }

  // ---- Microfone -------------------------------------------------------------

  /** Liga ou desliga o microfone (fica salvo). Sem o processamento de voz, para não mudar o áudio do aparelho. */
  private async setMic(on: boolean): Promise<void> {
    if (!on) {
      this.stopMic();
      this.micEnabled = false;
      writeStorage(CAMERA_MIC_KEY, '0');
      this.renderToggles();
      return;
    }
    let granted = false;
    if (this.nativeMic) {
      const prepared = await hookKeysNative.prepareMicCapture();
      granted = prepared?.granted === true;
      this.nativeMicReady = granted;
      if (granted) this.micInputs = prepared!.inputs;
    } else {
      granted = await this.openMicStream();
    }
    if (!this.root) { this.stopMic(); return; }
    if (granted) {
      this.micEnabled = true;
      writeStorage(CAMERA_MIC_KEY, '1');
      this.watchMicInputs();
      await this.refreshMicInputs();
    } else {
      this.stopMic();
      this.micEnabled = false;
      writeStorage(CAMERA_MIC_KEY, '0');
      this.host.setStatus('Sem acesso ao microfone. Libere o Bronze Keys nas configurações do sistema.');
    }
    this.renderToggles();
  }

  /** Computador: abre o microfone (o da entrada escolhida, ou o padrão do sistema). */
  private async openMicStream(deviceId?: string): Promise<boolean> {
    if (!navigator.mediaDevices?.getUserMedia) return false;
    const current = this.micStream?.getAudioTracks()[0]?.getSettings().deviceId;
    if (this.micStream && (!deviceId || current === deviceId)) return true;
    try {
      const stream = await navigator.mediaDevices.getUserMedia({
        audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false, ...(deviceId ? { deviceId: { exact: deviceId } } : {}) },
        video: false,
      });
      for (const track of this.micStream?.getTracks() ?? []) track.stop();
      this.micStream = stream;
      return true;
    } catch {
      return this.micStream !== null;
    }
  }

  /** Lista as entradas e usa a salva: o microfone do aparelho por padrão; a placa se ele escolheu. */
  private async refreshMicInputs(): Promise<void> {
    if (!this.micEnabled) return;
    const external = readStorage(CAMERA_MIC_INPUT_KEY) === 'external';
    if (this.nativeMic) {
      const prepared = await hookKeysNative.prepareMicCapture();
      if (prepared?.granted) this.micInputs = prepared.inputs;
    } else if (navigator.mediaDevices?.enumerateDevices) {
      const devices = (await navigator.mediaDevices.enumerateDevices().catch(() => []))
        .filter(({ kind, deviceId }) => kind === 'audioinput' && deviceId && deviceId !== 'default' && deviceId !== 'communications');
      this.micInputs = devices.map(({ deviceId, label }, index) => ({
        id: deviceId, name: label || `Microfone ${index + 1}`, builtIn: BUILT_IN_MIC.test(label),
      }));
    }
    const pick = this.micInputs.find(({ builtIn }) => builtIn !== external) ?? null;
    this.micInputId = pick?.id ?? this.micInputs[0]?.id ?? null;
    if (!this.nativeMic && pick) await this.openMicStream(pick.id);
    this.renderMicInputs();
  }

  private selectMicInput(id: string): void {
    const input = this.micInputs.find((item) => item.id === id);
    if (!input || this.recording || this.finishing) return;
    writeStorage(CAMERA_MIC_INPUT_KEY, input.builtIn ? 'device' : 'external');
    void this.refreshMicInputs();
  }

  /** Placa ligada ou desligada com a câmera aberta: refaz a lista. */
  private watchMicInputs(): void {
    if (this.stopWatchingInputs) return;
    const refresh = () => { if (this.micEnabled && !this.recording && !this.finishing) void this.refreshMicInputs(); };
    if (this.nativeMic) {
      this.stopWatchingInputs = hookKeysNative.onMicInputsChanged(refresh);
    } else if (navigator.mediaDevices?.addEventListener) {
      navigator.mediaDevices.addEventListener('devicechange', refresh);
      this.stopWatchingInputs = () => navigator.mediaDevices.removeEventListener('devicechange', refresh);
    }
  }

  private renderMicInputs(): void {
    const root = this.root;
    if (!root) return;
    const menu = root.querySelector<HTMLElement>('.camera-stage__menu--micinput');
    const select = root.querySelector<HTMLSelectElement>('[data-camera-select="micinput"]');
    const label = root.querySelector<HTMLElement>('[data-camera-micinput-label]');
    const show = this.host.canRecord() && this.micEnabled && this.micInputs.length > 1;
    menu?.toggleAttribute('hidden', !show);
    if (select) {
      select.innerHTML = this.micInputs.map(({ id, name }) => `<option value="${escapeMarkup(id)}"${id === this.micInputId ? ' selected' : ''}>${escapeMarkup(name)}</option>`).join('');
    }
    const current = this.micInputs.find(({ id }) => id === this.micInputId);
    const own = document.documentElement.dataset.runtime === 'desktop' ? (/Mac/i.test(navigator.userAgent) ? 'Mac' : 'PC') : 'Aparelho';
    if (label) label.textContent = current ? (current.builtIn ? own : 'Placa') : 'Entrada';
    if (show) requestAnimationFrame(() => this.placeBoxes());
  }

  private stopMic(): void {
    for (const track of this.micStream?.getTracks() ?? []) track.stop();
    this.micStream = null;
    this.nativeMicReady = false;
    this.stopWatchingInputs?.();
    this.stopWatchingInputs = null;
    this.micInputs = [];
    this.micInputId = null;
    this.renderMicInputs();
  }

  private get micReady(): boolean {
    return this.micEnabled && (this.nativeMic ? this.nativeMicReady : this.micStream !== null);
  }

  private async startMicRecording(): Promise<MicRecording | null> {
    if (!this.micReady) return null;
    if (this.nativeMic) {
      const external = this.micInputs.find(({ id }) => id === this.micInputId)?.builtIn === false;
      if (!(await hookKeysNative.startMicCapture(external))) return null;
      let result: MicRecording['result'] | null = null;
      return {
        stop: () => {
          result ??= hookKeysNative.stopMicCapture().then(async (stopped) => {
            if (!stopped) return null;
            const response = await fetch(stopped.url);
            if (!response.ok) return null;
            return { data: await response.arrayBuffer(), startedAt: stopped.startedAt - performance.timeOrigin };
          }).catch(() => null);
        },
        get result() { return result ?? Promise.resolve(null); },
      };
    }
    const stream = this.micStream;
    if (!stream || typeof MediaRecorder === 'undefined') return null;
    const mimeType = ['audio/webm;codecs=opus', 'audio/webm', 'audio/mp4'].find((type) => MediaRecorder.isTypeSupported(type));
    try {
      const recorder = new MediaRecorder(stream, mimeType ? { mimeType, audioBitsPerSecond: 128_000 } : undefined);
      const chunks: Blob[] = [];
      let startedAt = performance.now();
      recorder.addEventListener('dataavailable', (event) => { if (event.data.size) chunks.push(event.data); });
      recorder.addEventListener('start', () => { startedAt = performance.now(); }, { once: true });
      const result = new Promise<{ data: ArrayBuffer; startedAt: number } | null>((resolve) => {
        recorder.addEventListener('stop', () => {
          new Blob(chunks, { type: recorder.mimeType }).arrayBuffer().then((data) => resolve({ data, startedAt }), () => resolve(null));
        }, { once: true });
      });
      recorder.start(1000);
      return { stop: () => { if (recorder.state !== 'inactive') recorder.stop(); }, result };
    } catch {
      return null;
    }
  }

  private renderBusy(): void {
    const root = this.root;
    if (!root) return;
    const busy = this.recording !== null || this.finishing;
    for (const select of root.querySelectorAll<HTMLSelectElement>('[data-camera-select="camera"], [data-camera-select="quality"]')) {
      select.disabled = busy;
    }
    const mic = root.querySelector<HTMLButtonElement>('[data-camera-action="mic"]');
    if (mic) mic.disabled = busy;
    const micInput = root.querySelector<HTMLSelectElement>('[data-camera-select="micinput"]');
    if (micInput) micInput.disabled = busy;
    root.querySelector<HTMLElement>('.camera-stage__menu--camera')?.toggleAttribute('hidden', this.devices.length === 0);
    const close = root.querySelector<HTMLButtonElement>('[data-camera-action="close"]');
    if (close) close.disabled = busy;
    const rec = root.querySelector<HTMLButtonElement>('[data-camera-action="rec"]');
    if (rec) {
      rec.disabled = this.finishing || this.stream === null || this.host.audioRecordingBusy();
      rec.classList.toggle('is-recording', this.recording !== null);
      rec.setAttribute('aria-label', this.recording ? 'Parar gravação do vídeo' : 'Gravar vídeo');
    }
    root.classList.toggle('is-finishing', this.finishing);
  }

  private readonly onClick = (event: Event) => {
    const action = (event.target as Element).closest<HTMLElement>('[data-camera-action]')?.dataset.cameraAction;
    if (action === 'close') this.close();
    else if (action === 'keyboard') {
      layout.showKeyboard = !layout.showKeyboard;
      saveCameraLayout();
      if (!layout.showKeyboard) this.keyboard?.releaseTouches();
      this.renderToggles();
      this.applyZoom();
      this.placeBoxes();
    } else if (action === 'chords') {
      layout.showChords = !layout.showChords;
      saveCameraLayout();
      this.renderToggles();
      this.placeBoxes();
    } else if (action === 'mic') {
      if (!this.recording && !this.finishing) void this.setMic(!this.micEnabled);
    } else if (action === 'rec') {
      if (this.recording) void this.stopRecording();
      else this.confirmRecording();
    }
  };

  private readonly onChange = (event: Event) => {
    const select = (event.target as Element).closest<HTMLSelectElement>('[data-camera-select]');
    if (!select) return;
    const kind = select.dataset.cameraSelect;
    if (kind === 'filter') {
      this.filter = CAMERA_FILTERS.find(({ name }) => name === select.value) ?? CAMERA_FILTERS[0]!;
      writeStorage(CAMERA_FILTER_KEY, this.filter.name);
      this.applyFilter();
    } else if (kind === 'quality' && !this.recording) {
      const next = QUALITIES.find(({ id }) => id === select.value)?.id;
      if (!next) return;
      this.quality = next;
      writeStorage(CAMERA_QUALITY_KEY, next);
      void this.startCamera(this.deviceId);
    } else if (kind === 'micinput' && !this.recording) {
      this.selectMicInput(select.value);
    } else if (kind === 'camera' && !this.recording) {
      void this.startCamera(select.value || null);
    }
  };

  // ---- Teclado e display arrastáveis ---------------------------------------

  /** Um dedo arrasta; dois dedos (pinça) mudam o zoom. No desktop, a rolagem em cima muda o zoom. */
  private attachDrag(handle: HTMLElement | null, box: HTMLElement | null, kind: 'keyboard' | 'chord'): void {
    if (!handle || !box) return;
    const pointers = new Map<number, { x: number; y: number }>();
    let grab: { id: number; dx: number; dy: number } | null = null;
    let pinch: { distance: number; scale: number } | null = null;
    const spread = () => {
      const [a, b] = [...pointers.values()];
      return a && b ? Math.hypot(a.x - b.x, a.y - b.y) : 0;
    };
    handle.addEventListener('pointerdown', (event) => {
      if (event.pointerType === 'mouse' && event.button !== 0) return;
      pointers.set(event.pointerId, { x: event.clientX, y: event.clientY });
      handle.setPointerCapture(event.pointerId);
      event.preventDefault();
      if (pointers.size === 1) {
        const local = this.toLocal(event.clientX, event.clientY);
        const at = this.boxPosition(box);
        grab = { id: event.pointerId, dx: local.x - at.x, dy: local.y - at.y };
      } else if (pointers.size === 2) {
        grab = null;
        pinch = { distance: Math.max(1, spread()), scale: this.zoomOf(kind) };
      }
    });
    handle.addEventListener('pointermove', (event) => {
      if (!pointers.has(event.pointerId) || !this.root) return;
      pointers.set(event.pointerId, { x: event.clientX, y: event.clientY });
      if (pinch && pointers.size >= 2) {
        this.setZoom(kind, pinch.scale * spread() / pinch.distance);
      } else if (grab && grab.id === event.pointerId) {
        const local = this.toLocal(event.clientX, event.clientY);
        this.moveBox(box, local.x - grab.dx, local.y - grab.dy);
      }
    });
    const end = (event: PointerEvent) => {
      if (!pointers.delete(event.pointerId) || !this.root) return;
      if (pointers.size < 2) pinch = null;
      if (!grab || grab.id !== event.pointerId) return;
      grab = null;
      const area = this.overlaySize();
      const at = this.boxPosition(box);
      layout.positions[positionKey(kind, area)] = {
        x: Math.min(1, Math.max(0, (at.x + box.offsetWidth / 2) / Math.max(1, area.width))),
        y: Math.min(1, Math.max(0, (at.y + box.offsetHeight / 2) / Math.max(1, area.height))),
      };
      saveCameraLayout();
    };
    handle.addEventListener('pointerup', end);
    handle.addEventListener('pointercancel', end);
    handle.addEventListener('wheel', (event) => {
      event.preventDefault();
      this.setZoom(kind, this.zoomOf(kind) * Math.exp(-event.deltaY / 300));
    }, { passive: false });
  }

  private zoomOf(kind: 'keyboard' | 'chord'): number {
    return kind === 'keyboard' ? layout.keyboardScale : layout.chordScale;
  }

  private setZoom(kind: 'keyboard' | 'chord', value: number): void {
    const [low, high] = kind === 'keyboard' ? KEYBOARD_SCALES : CHORD_SCALES;
    const next = Math.min(high, Math.max(low, value));
    if (kind === 'keyboard') layout.keyboardScale = next;
    else layout.chordScale = next;
    saveCameraLayout();
    this.applyZoom();
    this.placeBoxes();
  }

  /** Zoom menor que 1 encolhe o teclado todo; maior que 1 só cresce a altura (a largura já é a da tela). */
  private applyZoom(): void {
    const root = this.root;
    if (!root) return;
    const box = root.querySelector<HTMLElement>('[data-camera-box="keyboard"]');
    const keys = root.querySelector<HTMLElement>('[data-camera-keys]');
    if (box && keys && this.baseKeysHeight > 0) {
      box.style.width = '';
      const usable = this.usableRange();
      const full = box.offsetWidth - usable.start - usable.end;
      if (full > 0) box.style.width = `${Math.max(140, Math.min(full, full * layout.keyboardScale))}px`;
      keys.style.setProperty('height', `${Math.round(this.baseKeysHeight * layout.keyboardScale)}px`, 'important');
    }
    const chord = root.querySelector<HTMLElement>('[data-camera-box="chord"]');
    if (chord && this.chordBase) {
      const scale = layout.chordScale;
      chord.style.width = `${this.chordBase.width * scale}px`;
      chord.style.height = `${this.chordBase.height * scale}px`;
      chord.style.fontSize = `${this.chordBase.font * scale}px`;
    }
  }

  private moveBox(box: HTMLElement, left: number, top: number): void {
    if (!this.root) return;
    const area = this.overlaySize();
    const width = box.offsetWidth;
    const height = box.offsetHeight;
    box.style.left = `${Math.min(Math.max(0, left), Math.max(0, area.width - width))}px`;
    box.style.top = `${Math.min(Math.max(0, top), Math.max(0, area.height - height))}px`;
  }

  private boxPosition(box: HTMLElement): { x: number; y: number } {
    return { x: parseFloat(box.style.left) || box.offsetLeft, y: parseFloat(box.style.top) || box.offsetTop };
  }

  /** Tamanho da área do teclado e do display (deitada quando o celular está deitado). */
  private overlaySize(): { width: number; height: number } {
    const stage = this.root?.getBoundingClientRect();
    if (!stage) return { width: 0, height: 0 };
    return this.turn ? { width: stage.height, height: stage.width } : { width: stage.width, height: stage.height };
  }

  /** Ponto da tela → ponto dentro da área (que pode estar girada). */
  private toLocal(clientX: number, clientY: number): { x: number; y: number } {
    const stage = this.root?.getBoundingClientRect();
    if (!stage) return { x: 0, y: 0 };
    if (!this.turn) return { x: clientX - stage.left, y: clientY - stage.top };
    const dx = clientX - (stage.left + stage.width / 2);
    const dy = clientY - (stage.top + stage.height / 2);
    const area = this.overlaySize();
    // Gira de volta (a área está girada `turn` graus no sentido horário).
    const x = this.turn === 90 ? dy : -dy;
    const y = this.turn === 90 ? -dx : dx;
    return { x: x + area.width / 2, y: y + area.height / 2 };
  }

  /** Retângulo de um elemento dentro da área (para desenhar o vídeo como a pessoa vê). */
  private localRect(element: Element): { x: number; y: number; w: number; h: number } {
    const rect = element.getBoundingClientRect();
    const a = this.toLocal(rect.left, rect.top);
    const b = this.toLocal(rect.right, rect.bottom);
    return { x: Math.min(a.x, b.x), y: Math.min(a.y, b.y), w: Math.abs(b.x - a.x), h: Math.abs(b.y - a.y) };
  }

  /** Deitado, as barras ficam nas pontas para quem vê: o teclado fica entre elas. */
  private usableRange(): { start: number; end: number } {
    const root = this.root;
    if (!root || !this.turn) return { start: 0, end: 0 };
    const stage = root.getBoundingClientRect();
    const top = (root.querySelector<HTMLElement>('[data-camera-controls]')?.getBoundingClientRect().bottom ?? stage.top) - stage.top;
    const bottom = stage.bottom - (root.querySelector<HTMLElement>('[data-camera-bottom]')?.getBoundingClientRect().top ?? stage.bottom);
    // Girado 90°: o começo da área é o alto do celular; girado -90°, é o pé.
    return this.turn === 90 ? { start: top, end: bottom } : { start: bottom, end: top };
  }

  /** Aplica o giro da área (celular deitado) e refaz o teclado e o display. */
  private applyTurn(): void {
    const root = this.root;
    const overlay = root?.querySelector<HTMLElement>('[data-camera-overlay]');
    if (!root || !overlay) return;
    const stage = root.getBoundingClientRect();
    if (this.turn) {
      overlay.style.width = `${stage.height}px`;
      overlay.style.height = `${stage.width}px`;
      overlay.style.left = `${(stage.width - stage.height) / 2}px`;
      overlay.style.top = `${(stage.height - stage.width) / 2}px`;
      overlay.style.transform = `rotate(${this.turn}deg)`;
    } else {
      overlay.style.cssText = '';
    }
    this.applyZoom();
    this.placeBoxes();
  }

  private placeBoxes(): void {
    const root = this.root;
    if (!root) return;
    const stage = root.getBoundingClientRect();
    const area = this.overlaySize();
    const usable = this.usableRange();
    const middle = usable.start + (area.width - usable.start - usable.end) / 2;
    // Em pé, o display começa abaixo da barra de cima e o teclado fica acima da barra do REC; deitado, as
    // barras ficam nas pontas e o display vai em cima, o teclado embaixo.
    const controls = root.querySelector<HTMLElement>('[data-camera-controls]');
    const bottomBar = root.querySelector<HTMLElement>('[data-camera-bottom]');
    const controlsBottom = this.turn ? 0 : controls ? controls.getBoundingClientRect().bottom - stage.top : 0;
    const bottomTop = this.turn ? area.height : bottomBar ? bottomBar.getBoundingClientRect().top - stage.top : stage.height;
    for (const kind of ['keyboard', 'chord'] as const) {
      const box = root.querySelector<HTMLElement>(`[data-camera-box="${kind}"]`);
      if (!box || box.hidden) continue;
      const saved = layout.positions[positionKey(kind, area)];
      const width = box.offsetWidth;
      const height = box.offsetHeight;
      const center = saved
        ? { x: saved.x * area.width, y: saved.y * area.height }
        : kind === 'keyboard'
          ? { x: middle, y: bottomTop - height / 2 - 8 }
          : { x: middle, y: controlsBottom + 10 + height / 2 };
      this.moveBox(box, center.x - width / 2, center.y - height / 2);
    }
  }

  // ---- Gravação -------------------------------------------------------------

  private confirmRecording(): void {
    const root = this.root;
    if (!root || this.recording || this.finishing) return;
    root.querySelector('[data-camera-confirm]')?.remove();
    const names = RECORD_SOURCES.filter((source) => this.host.recordSources() & source.bit).map(({ name }) => name)
      .concat(this.micReady ? ['Microfone'] : []);
    const dialog = document.createElement('section');
    dialog.className = 'user-sf2-remove-confirmation record-dialog camera-stage__confirm';
    dialog.dataset.cameraConfirm = '';
    dialog.setAttribute('role', 'alertdialog');
    dialog.setAttribute('aria-modal', 'true');
    dialog.innerHTML = `<div><small>Bronze Keys</small>
      <strong>Gravar vídeo?</strong>
      <p>Entra na gravação: ${escapeMarkup(names.join(', '))}. Qualidade ${this.quality}. Para mudar o áudio, abra Config Rec nas configurações.</p>
      <span>
        <button type="button" data-camera-choice="cancel">Cancelar</button>
        <button type="button" data-camera-choice="start" data-user-sf2-remove-choice="confirm">Gravar</button>
      </span></div>`;
    dialog.addEventListener('click', (event) => {
      const choice = (event.target as Element).closest<HTMLElement>('[data-camera-choice]')?.dataset.cameraChoice;
      if (!choice) return;
      event.stopPropagation();
      dialog.remove();
      if (choice === 'start') void this.startRecording();
    });
    root.append(dialog);
    dialog.querySelector<HTMLButtonElement>('[data-camera-choice="start"]')?.focus();
  }

  private async pickVideoCodec(width: number, height: number, bitrate: number): Promise<{ config: VideoEncoderConfig; muxer: 'avc' | 'vp9' } | null> {
    const candidates: Array<{ codec: string; muxer: 'avc' | 'vp9' }> = [
      ...(width * height > 1920 * 1088 ? [{ codec: 'avc1.640033', muxer: 'avc' as const }] : []),
      { codec: 'avc1.640028', muxer: 'avc' },
      { codec: 'avc1.4d0028', muxer: 'avc' },
      { codec: 'avc1.42e028', muxer: 'avc' },
      { codec: 'vp09.00.41.08', muxer: 'vp9' },
    ];
    for (const candidate of candidates) {
      const config: VideoEncoderConfig = {
        codec: candidate.codec, width, height, bitrate, framerate: 30, latencyMode: 'realtime',
        ...(candidate.muxer === 'avc' ? { avc: { format: 'avc' } } : {}),
      };
      try {
        if ((await VideoEncoder.isConfigSupported(config)).supported) return { config, muxer: candidate.muxer };
      } catch { /* próximo */ }
    }
    return null;
  }

  private async pickAudioCodec(): Promise<'aac' | 'opus' | null> {
    for (const [codec, name] of [['mp4a.40.2', 'aac'], ['opus', 'opus']] as const) {
      try {
        const support = await AudioEncoder.isConfigSupported({ codec, sampleRate: AUDIO_RATE, numberOfChannels: 2, bitrate: 192_000 });
        if (support.supported) return name;
      } catch { /* próximo */ }
    }
    return null;
  }

  private async startRecording(): Promise<void> {
    const root = this.root;
    const video = this.video;
    if (!root || !video || this.recording || this.finishing || !this.stream || !this.host.canRecord() || this.host.audioRecordingBusy()) return;
    if (typeof VideoEncoder === 'undefined' || typeof AudioEncoder === 'undefined' || typeof VideoFrame === 'undefined') {
      this.host.setStatus('Este aparelho não grava vídeo pelo app.');
      return;
    }
    this.finishing = true;
    this.renderBusy();
    let videoSaveStarted = false;
    try {
      // O vídeo tem o formato da área do teclado e do display como a pessoa vê (deitado com o celular deitado).
      const stage = this.overlaySize();
      const quality = QUALITIES.find(({ id }) => id === this.quality) ?? QUALITIES[1]!;
      const scale = quality.width / Math.max(stage.width, stage.height);
      const width = Math.max(2, Math.floor(stage.width * scale / 2) * 2);
      const height = Math.max(2, Math.floor(stage.height * scale / 2) * 2);
      const videoCodec = await this.pickVideoCodec(width, height, quality.bitrate);
      const audioCodec = await this.pickAudioCodec();
      if (!videoCodec || !audioCodec) throw new Error('codec');
      await hookKeysNative.cameraVideo.begin();
      videoSaveStarted = true;
      const canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      const context = canvas.getContext('2d', { alpha: false });
      if (!context) throw new Error('canvas');
      const active: Partial<ActiveRecording> & { writes: Promise<void>; writeFailed: boolean } = { writes: Promise.resolve(), writeFailed: false };
      const muxer = new Muxer({
        target: new StreamTarget({
          chunked: true,
          chunkSize: WRITE_CHUNK,
          onData: (data, position) => {
            const copy = data.slice();
            active.writes = active.writes.then(() => hookKeysNative.cameraVideo.write(bytesToBase64(copy), position))
              .catch(() => { active.writeFailed = true; });
          },
        }),
        video: { codec: videoCodec.muxer, width, height },
        audio: { codec: audioCodec, numberOfChannels: 2, sampleRate: AUDIO_RATE },
        fastStart: false,
        firstTimestampBehavior: 'offset',
      });
      const encoder = new VideoEncoder({
        // O Android não informa a duração do pedaço: vale a de um quadro.
        output: (chunk, meta) => {
          const data = new Uint8Array(chunk.byteLength);
          chunk.copyTo(data);
          muxer.addVideoChunkRaw(data, chunk.type, chunk.timestamp, chunk.duration ?? Math.round(FRAME_INTERVAL * 1000), meta);
        },
        error: () => { active.writeFailed = true; },
      });
      encoder.configure(videoCodec.config);
      const before = performance.now();
      const recordingId = await hookKeysNative.recorder.start(this.host.recordSources());
      const after = performance.now();
      Object.assign(active, {
        mic: await this.startMicRecording(),
        canvas, context, encoder, muxer, audioCodec, recordingId,
        audioStartedAt: (before + after) / 2, videoStartedAt: null, lastTimestamp: 0, frameIndex: 0,
        lastFrameAt: 0, animation: null, watch: null, startedAt: Date.now(),
      });
      this.recording = active as ActiveRecording;
      this.finishing = false;
      // O vídeo tem o formato da tela: gravando, a rotação fica travada.
      if (!this.host.phone) this.host.setRotation('locked');
      this.renderBusy();
      this.startClock();
      this.recording.animation = requestAnimationFrame(this.drawFrame);
      // O áudio pode reiniciar (troca de saída) e fechar a gravação sozinho.
      this.recording.watch = window.setInterval(() => {
        void hookKeysNative.recorder.status().then((running) => { if (!running && this.recording) void this.stopRecording(); }).catch(() => {});
      }, 1000);
    } catch {
      this.finishing = false;
      if (videoSaveStarted) await hookKeysNative.cameraVideo.discard().catch(() => {});
      this.renderBusy();
      this.host.setStatus('Não foi possível iniciar a gravação. Confira se o áudio está ativo.');
    }
  }

  private startClock(): void {
    const clock = this.root?.querySelector<HTMLElement>('[data-camera-clock]');
    if (!clock) return;
    clock.hidden = false;
    const tick = () => {
      const seconds = this.recording ? Math.max(0, Math.floor((Date.now() - this.recording.startedAt) / 1000)) : 0;
      clock.textContent = `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, '0')}`;
    };
    tick();
    this.clock = window.setInterval(tick, 500);
  }

  private stopClock(): void {
    if (this.clock !== null) window.clearInterval(this.clock);
    this.clock = null;
    const clock = this.root?.querySelector<HTMLElement>('[data-camera-clock]');
    if (clock) clock.hidden = true;
  }

  private readonly drawFrame = (now: number) => {
    const recording = this.recording;
    if (!recording) return;
    recording.animation = requestAnimationFrame(this.drawFrame);
    if (now - recording.lastFrameAt < FRAME_INTERVAL - 2 || recording.encoder.encodeQueueSize > 4) return;
    recording.lastFrameAt = now;
    this.paint(recording);
    if (recording.videoStartedAt === null) recording.videoStartedAt = now;
    const timestamp = Math.round((now - recording.videoStartedAt) * 1000);
    const frame = new VideoFrame(recording.canvas, { timestamp, duration: Math.round(FRAME_INTERVAL * 1000) });
    recording.encoder.encode(frame, { keyFrame: recording.frameIndex % 60 === 0 });
    frame.close();
    recording.frameIndex += 1;
    recording.lastTimestamp = timestamp;
  };

  /** Câmera (com o filtro) preenchendo o quadro e, por cima, o teclado e o display como estão na tela. */
  private paint(recording: ActiveRecording): void {
    const { canvas, context } = recording;
    const root = this.root;
    const video = this.video;
    if (!root || !video) return;
    context.fillStyle = '#000';
    context.fillRect(0, 0, canvas.width, canvas.height);
    if (video.videoWidth > 0) {
      // A câmera como está na tela (em pé); com o celular deitado, girada para ficar de pé para quem vê.
      const screenWidth = this.turn ? canvas.height : canvas.width;
      const screenHeight = this.turn ? canvas.width : canvas.height;
      const fill = Math.max(screenWidth / video.videoWidth, screenHeight / video.videoHeight);
      const width = video.videoWidth * fill;
      const height = video.videoHeight * fill;
      context.save();
      context.filter = filterCss(this.filter);
      context.translate(canvas.width / 2, canvas.height / 2);
      if (this.turn) context.rotate(-this.turn * Math.PI / 180);
      if (this.mirrored) context.scale(-1, 1);
      context.drawImage(video, -width / 2, -height / 2, width, height);
      context.restore();
      if (this.filter.tint) {
        context.fillStyle = tintCss(this.filter);
        context.fillRect(0, 0, canvas.width, canvas.height);
      }
    }
    const k = canvas.width / Math.max(1, this.overlaySize().width);
    if (layout.showKeyboard) this.paintKeyboard(context, k);
    if (layout.showChords) this.paintChord(context, k);
  }

  private paintKeyboard(context: CanvasRenderingContext2D, k: number): void {
    const keys = this.root?.querySelector<HTMLElement>('[data-camera-keys]');
    if (!keys) return;
    const area = this.localRect(keys);
    const x0 = area.x * k;
    const y0 = area.y * k;
    const width = area.w * k;
    const height = area.h * k;
    context.save();
    context.beginPath();
    context.roundRect(x0, y0, width, height, 6 * k);
    context.clip();
    context.fillStyle = '#0b0614';
    context.fillRect(x0, y0, width, height);
    const neon = context.createLinearGradient(x0, 0, x0 + width, 0);
    ['#7c3aff', '#c04dff', '#ff4fd8', '#a855ff', '#5b6cff', '#8b3dff'].forEach((color, index, list) => neon.addColorStop(index / (list.length - 1), color));
    const rectOf = (key: Element) => {
      const rect = this.localRect(key);
      return { x: rect.x * k, y: rect.y * k, w: rect.w * k, h: rect.h * k };
    };
    for (const key of keys.querySelectorAll('.performance-keyboard__key--white')) {
      const r = rectOf(key);
      const held = key.classList.contains('is-pressed');
      if (held) {
        const fire = context.createLinearGradient(0, r.y, 0, r.y + r.h);
        fire.addColorStop(0, 'rgba(255, 213, 74, .92)'); fire.addColorStop(0.55, 'rgba(255, 106, 0, .95)'); fire.addColorStop(1, '#ff4300');
        context.fillStyle = fire;
      } else context.fillStyle = neon;
      context.fillRect(r.x, r.y, r.w, r.h);
      const depth = context.createLinearGradient(0, r.y, 0, r.y + r.h);
      depth.addColorStop(0, 'rgba(0, 0, 0, .42)'); depth.addColorStop(0.5, 'rgba(0, 0, 0, .04)');
      depth.addColorStop(0.9, 'rgba(255, 255, 255, .10)'); depth.addColorStop(1, 'rgba(0, 0, 0, .38)');
      context.fillStyle = depth;
      context.fillRect(r.x, r.y, r.w, r.h);
      context.fillStyle = 'rgba(11, 6, 20, .92)';
      context.fillRect(r.x + r.w - 0.75 * k, r.y, 1.5 * k, r.h);
      const label = key.textContent?.trim();
      if (label) {
        context.fillStyle = held ? '#3a1000' : 'rgba(255, 255, 255, .85)';
        context.font = `700 ${9 * k}px "JetBrains Mono", ui-monospace, monospace`;
        context.textBaseline = 'alphabetic';
        context.fillText(label, r.x + 3 * k, r.y + r.h - 6 * k);
      }
    }
    for (const key of keys.querySelectorAll('.performance-keyboard__key--black')) {
      const r = rectOf(key);
      const held = key.classList.contains('is-pressed');
      context.save();
      context.shadowColor = held ? 'rgba(255, 90, 0, .95)' : 'rgba(0, 0, 0, .6)';
      context.shadowBlur = (held ? 12 : 4) * k;
      context.shadowOffsetY = held ? 0 : 2 * k;
      context.fillStyle = held ? '#ff6a00' : '#120a20';
      context.beginPath();
      context.roundRect(r.x + 0.5 * k, r.y, r.w - k, r.h, [0, 0, 3 * k, 3 * k]);
      context.fill();
      context.restore();
    }
    context.restore();
  }

  private paintChord(context: CanvasRenderingContext2D, k: number): void {
    const box = this.root?.querySelector<HTMLElement>('[data-camera-box="chord"]');
    if (!box) return;
    const local = this.localRect(box);
    const rect = { width: local.w, height: local.h };
    const style = getComputedStyle(box);
    const x = local.x * k;
    const y = local.y * k;
    context.save();
    context.beginPath();
    context.roundRect(x, y, rect.width * k, rect.height * k, 14 * k);
    context.fillStyle = 'rgba(8, 8, 8, .72)';
    context.fill();
    context.lineWidth = k;
    context.strokeStyle = 'rgba(240, 173, 102, .55)';
    context.stroke();
    context.fillStyle = '#f0ad66';
    context.font = `800 ${parseFloat(style.fontSize) * k}px "JetBrains Mono", ui-monospace, monospace`;
    context.textAlign = 'center';
    context.textBaseline = 'middle';
    context.fillText(box.textContent ?? '–', x + rect.width * k / 2, y + rect.height * k / 2, rect.width * k - 24 * k);
    context.restore();
  }

  private async stopRecording(): Promise<void> {
    const recording = this.recording;
    if (!recording) return;
    this.recording = null;
    this.finishing = true;
    if (recording.animation !== null) cancelAnimationFrame(recording.animation);
    if (recording.watch !== null) window.clearInterval(recording.watch);
    if (this.root && !this.host.phone) this.host.setRotation('free');
    this.stopClock();
    this.renderBusy();
    let saved: boolean | null = null;
    recording.mic?.stop();
    try {
      const stopped = await hookKeysNative.recorder.stop();
      await recording.encoder.flush();
      recording.encoder.close();
      const recordingId = stopped.id ?? recording.recordingId;
      await this.encodeAudio(recording, recordingId).finally(() => hookKeysNative.recorder.delete(recordingId).catch(() => {}));
      recording.muxer.finalize();
      await recording.writes;
      if (recording.writeFailed) throw new Error('write');
      const stamp = new Date();
      const pad = (value: number) => String(value).padStart(2, '0');
      const name = `Bronze Keys ${stamp.getFullYear()}-${pad(stamp.getMonth() + 1)}-${pad(stamp.getDate())} ${pad(stamp.getHours())}.${pad(stamp.getMinutes())}.${pad(stamp.getSeconds())}`;
      saved = await hookKeysNative.cameraVideo.finish(name);
    } catch {
      await hookKeysNative.cameraVideo.discard().catch(() => {});
    } finally {
      this.finishing = false;
      this.renderBusy();
    }
    if (saved === null) this.host.setStatus('A gravação falhou e não foi salva.');
    else if (saved) this.host.setStatus(document.documentElement.dataset.runtime === 'desktop' ? 'Vídeo salvo.' : 'Vídeo salvo na galeria (Filmes/Bronze Keys).');
  }

  /** WAV do motor → 48 kHz, alinhado ao primeiro quadro e do tamanho do vídeo → AAC (ou Opus). */
  private async encodeAudio(recording: ActiveRecording, recordingId: string): Promise<void> {
    const parts: Uint8Array[] = [];
    let size = Infinity;
    for (let offset = 0; offset < size;) {
      const chunk = await hookKeysNative.cameraVideo.readRecording(recordingId, offset, 4 << 20);
      size = chunk.size;
      const bytes = base64ToBytes(chunk.base64);
      if (!bytes.length) break;
      parts.push(bytes);
      offset += bytes.length;
    }
    const total = parts.reduce((sum, part) => sum + part.length, 0);
    const bytes = new Uint8Array(total);
    let at = 0;
    for (const part of parts) { bytes.set(part, at); at += part.length; }
    const wav = decodeWav(bytes);
    const duration = Math.max(0.1, recording.lastTimestamp / 1e6 + FRAME_INTERVAL / 1000);
    // Quanto o vídeo começou depois do áudio.
    const offset = ((recording.videoStartedAt ?? recording.audioStartedAt) - recording.audioStartedAt) / 1000;
    const frames = Math.ceil(duration * AUDIO_RATE);
    const offline = new OfflineAudioContext(2, frames, AUDIO_RATE);
    const source = offline.createBufferSource();
    const length = wav.channels[0]?.length ?? 0;
    if (length > 0) {
      const buffer = offline.createBuffer(2, length, wav.sampleRate);
      buffer.copyToChannel(wav.channels[0]!, 0);
      buffer.copyToChannel(wav.channels[1]!, 1);
      source.buffer = buffer;
      source.connect(offline.destination);
      if (offset >= 0) source.start(0, offset);
      else source.start(-offset);
    }
    // Microfone: decodificado e posto no mesmo tempo do vídeo, por cima do áudio do Bronze Keys.
    if (recording.mic) {
      try {
        const mic = await recording.mic.result;
        if (mic) {
          const decoded = await offline.decodeAudioData(mic.data);
          const micSource = offline.createBufferSource();
          micSource.buffer = decoded;
          micSource.connect(offline.destination);
          const micOffset = ((recording.videoStartedAt ?? mic.startedAt) - mic.startedAt) / 1000;
          if (micOffset >= 0) micSource.start(0, micOffset);
          else micSource.start(-micOffset);
        }
      } catch { /* sem o microfone, fica só o áudio do Bronze Keys */ }
    }
    const rendered = await offline.startRendering();
    const left = rendered.getChannelData(0);
    const right = rendered.getChannelData(1);
    let failed = false;
    const encoder = new AudioEncoder({
      output: (chunk, meta) => {
        const data = new Uint8Array(chunk.byteLength);
        chunk.copyTo(data);
        const frameSamples = recording.audioCodec === 'aac' ? 1024 : 960;
        recording.muxer.addAudioChunkRaw(data, chunk.type, chunk.timestamp, chunk.duration ?? Math.round(frameSamples / AUDIO_RATE * 1e6), meta);
      },
      error: () => { failed = true; },
    });
    encoder.configure({ codec: recording.audioCodec === 'aac' ? 'mp4a.40.2' : 'opus', sampleRate: AUDIO_RATE, numberOfChannels: 2, bitrate: 192_000 });
    const block = 4800;
    for (let start = 0; start < rendered.length && !failed; start += block) {
      const count = Math.min(block, rendered.length - start);
      const planar = new Float32Array(count * 2);
      planar.set(left.subarray(start, start + count), 0);
      planar.set(right.subarray(start, start + count), count);
      const data = new AudioData({
        format: 'f32-planar', sampleRate: AUDIO_RATE, numberOfFrames: count, numberOfChannels: 2,
        timestamp: Math.round(start / AUDIO_RATE * 1e6), data: planar,
      });
      encoder.encode(data);
      data.close();
      if (encoder.encodeQueueSize > 32) await new Promise((resolve) => setTimeout(resolve, 0));
    }
    await encoder.flush();
    encoder.close();
    if (failed) throw new Error('audio');
  }
}
