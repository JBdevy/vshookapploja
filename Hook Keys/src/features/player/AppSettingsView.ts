import { mobilePlayer } from './PlayerLayout';
import { phoneAppearance } from './Appearance';
import type { MidiInputDevice } from '../midi/MidiInputService';
import type { PerformanceKeyboardStyle, PlayerBottomView } from './PerformanceKeyboard';
import { createAudioRouteOptions, type AudioBusRouting, type AudioOutputDevice } from '../audio/AudioOutputService';

export const BUFFER_SIZES = [64, 128, 256, 512] as const;
export type BufferSize = (typeof BUFFER_SIZES)[number];
export const SAMPLE_RATES = [44_100, 48_000] as const;
export type SampleRate = (typeof SAMPLE_RATES)[number];
// 128 quadros sao 2,7 ms a 48 kHz: uma unica falta de pagina ou um bloco no
// nucleo eficiente ja estoura o prazo. 256 da o dobro de folga e continua
// abaixo de 6 ms de latencia, imperceptivel ao tocar.
export const DEFAULT_BUFFER_SIZE: BufferSize = 256;
export const DEFAULT_SAMPLE_RATE: SampleRate = 48_000;
export function isBufferSize(value: number): value is BufferSize {
  return BUFFER_SIZES.some((bufferSize) => bufferSize === value);
}
export function isSampleRate(value: number): value is SampleRate {
  return SAMPLE_RATES.some((sampleRate) => sampleRate === value);
}

function escapeHtml(value: string): string {
  return value
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#039;');
}

function createDeviceOptions(
  devices: readonly MidiInputDevice[],
  selectedDeviceId: string | null,
): string {
  const options = devices.map((device) => `
    <option value="${escapeHtml(device.id)}"${device.id === selectedDeviceId ? ' selected' : ''}>
      ${escapeHtml(device.name)}
    </option>
  `).join('');
  return `<option value=""${selectedDeviceId === null ? ' selected' : ''}>Nenhum</option>${options}`;
}

// No desktop os presets e o teclado convivem, entao a barra Mostrar nao
// aparece - e era so por ela que se chegava ao estilo do teclado. Sem isto o
// aparelho ficava preso no ultimo estilo salvo, sem nenhum caminho de volta.
const KEYBOARD_STYLE_CHOICES: ReadonlyArray<readonly [PerformanceKeyboardStyle, string]> = [
  ['standard', 'Default'],
  ['black', 'Black'],
  ['hook', 'Bronze'],
];

export type PresetCompatibilityMode = 0 | 1 | 2 | 3;

export function createAppSettingsMarkup(
  compatibilityMode: PresetCompatibilityMode,
  seamlessPresetSwitching: boolean,
  bottomView: PlayerBottomView,
  allowKeyboardView: boolean,
  keyboardMidiSlot: number = 1,
  keyboardStyle: PerformanceKeyboardStyle = 'standard',
  showKeyboardSettings: boolean = true,
  liteMode: boolean = false,
  showLiteMode: boolean = true,
  libraryUnlocked: boolean = false,
  showRecordSettings: boolean = false,
): string {
  return `
    <section class="app-settings-panel app-settings-panel--main" aria-label="Settings do aplicativo">
      <button class="app-settings-navigation-card" type="button" data-settings-page="midi">
        <strong>Dispositivos MIDI</strong>
        <small>Teclados e controladores MIDI conectados</small>
      </button>

      <button class="app-settings-navigation-card" type="button" data-settings-page="audio">
        <strong>Dispositivo de áudio</strong>
        <small>Placa de áudio, buffer e canais de saída</small>
      </button>

      ${showRecordSettings ? `<button class="app-settings-navigation-card" type="button" data-settings-page="record">
        <strong>Config Rec</strong>
        <small>O que entra na gravação do botão REC</small>
      </button>` : ''}

      <label class="app-settings-field">
        <span>Modo de compatibilidade</span>
        <select data-setting="compatibility-mode">
          <option value="0"${compatibilityMode === 0 ? ' selected' : ''}>Desligado</option>
          <option value="1"${compatibilityMode === 1 ? ' selected' : ''}>Modo 1 · CC 91</option>
          <option value="2"${compatibilityMode === 2 ? ' selected' : ''}>Modo PC Sy</option>
          <option value="3"${compatibilityMode === 3 ? ' selected' : ''}>Modo Learn Note</option>
        </select>
      </label>

      <label class="app-settings-toggle app-settings-toggle--seamless-presets">
        <span>
          <strong>Troca de preset sem corte</strong>
          <small>Maior consumo de RAM.</small>
        </span>
        <input type="checkbox" data-setting="seamless-preset-switching"${seamlessPresetSwitching ? ' checked' : ''}>
        <i aria-hidden="true"></i>
      </label>

      ${phoneAppearance() ? '' : `<button class="app-settings-navigation-card" type="button" data-settings-page="background">
        <strong>Background</strong>
        <small>Cor do fundo da interface</small>
      </button>`}

      <button class="app-settings-navigation-card" type="button" data-settings-page="modules">
        <strong>Background Módulos</strong>
        <small>Cor do fundo dos módulos</small>
      </button>

      <button class="app-settings-navigation-card" type="button" data-settings-page="fader">
        <strong>Fader</strong>
        <small>Cor da alça dos faders de volume</small>
      </button>

      <button class="app-settings-navigation-card" type="button" data-settings-page="view">
        <strong>View</strong>
        <small>Botões que aparecem nos módulos</small>
      </button>

      <button class="app-settings-navigation-card" type="button" data-modal-action="make-backup"><strong>Exportar backup</strong></button>
      <button class="app-settings-navigation-card" type="button" data-modal-action="restore-backup"><strong>Importar backup</strong></button>
      <input type="file" accept=".zip,application/zip,.json,application/json" data-player-backup-file hidden>
      <output class="app-settings-backup-result" aria-live="polite" data-user-profile-message></output>

      ${showLiteMode ? `<label class="app-settings-toggle app-settings-toggle--lite-mode">
        <span>
          <strong>Modo Lite</strong>
          <small>Desativa o Organ e libera a memória das amostras.</small>
        </span>
        <input type="checkbox" data-setting="lite-mode"${liteMode ? ' checked' : ''}>
        <i aria-hidden="true"></i>
      </label>` : ''}

      <button class="app-settings-navigation-card" type="button" data-settings-page="library"${libraryUnlocked ? ' disabled' : ''}>
        <strong>${libraryUnlocked ? 'Biblioteca desbloqueada' : 'Desbloquear biblioteca'}</strong>
        <small>Acesse uma compra existente com e-mail e CPF.</small>
      </button>

      ${mobilePlayer || !showKeyboardSettings ? '' : allowKeyboardView ? `<article class="app-settings-display-card">
        <strong>Mostrar</strong>
        <div role="group" aria-label="Conteúdo exibido abaixo dos módulos">
          <button type="button" data-setting-view="presets" class="${bottomView === 'presets' ? 'is-selected' : ''}" aria-pressed="${bottomView === 'presets'}">Presets</button>
          <button type="button" data-setting-view="keyboard" class="${bottomView === 'keyboard' ? 'is-selected' : ''}" aria-pressed="${bottomView === 'keyboard'}">Keyboard</button>
        </div>
      </article>` : `<article class="app-settings-display-card app-settings-display-card--desktop-keyboard">
        <strong>Keyboard</strong>
        <div role="group" aria-label="Entrada MIDI que toca e ilumina o teclado">
          ${[1, 2, 3].map((slot) => `<button type="button" data-desktop-keyboard-midi-slot="${slot}" class="${slot === keyboardMidiSlot ? 'is-selected' : ''}" aria-pressed="${slot === keyboardMidiSlot}">MIDI ${slot}</button>`).join('')}
        </div>
        <strong>Estilo</strong>
        <div role="group" aria-label="Estilo visual do teclado">
          ${KEYBOARD_STYLE_CHOICES.map(([style, label]) => `<button type="button" data-keyboard-style="${style}" class="${style === keyboardStyle ? 'is-selected' : ''}" aria-pressed="${style === keyboardStyle}">${label}</button>`).join('')}
        </div>
      </article>`}
    </section>
  `;
}

export function createMidiSettingsMarkup(
  devices: readonly MidiInputDevice[],
  selectedDeviceIds: readonly (string | null)[],
): string {
  return `
    <section class="app-settings-panel app-settings-panel--devices" aria-label="Dispositivos MIDI">
      ${Array.from({ length: 3 }, (_, index) => `
        <label class="app-settings-field app-settings-field--midi" data-midi-field="${index + 1}">
          <span>Dispositivo MIDI ${index + 1}</span>
          <select data-setting="midi-device" data-midi-slot="${index}">
            ${createDeviceOptions(devices, selectedDeviceIds[index] ?? null)}
          </select>
        </label>
      `).join('')}
      ${mobilePlayer ? '<div><button class="app-settings-navigation-card" type="button" data-bluetooth-midi>Buscar MIDI Bluetooth</button><span role="status" data-bluetooth-status></span></div>' : ''}
    </section>
  `;
}

/** Entrada de áudio (voz do Vocoder): '' = padrão do sistema; canal -1 = todos somados. */
export interface AudioInputChoice {
  devices: readonly { id: string; name: string; channels: number }[];
  deviceId: string;
  channel: number;
}

export function createAudioInputOptions({ devices, deviceId }: AudioInputChoice): string {
  const missing = deviceId !== '' && !devices.some(({ id }) => id === deviceId);
  return `<option value=""${deviceId === '' ? ' selected' : ''}>Padrão</option>${devices.map((device) => (
    `<option value="${escapeHtml(device.id)}"${device.id === deviceId ? ' selected' : ''}>${escapeHtml(device.name)}</option>`
  )).join('')}${missing ? `<option value="${escapeHtml(deviceId)}" selected>Dispositivo reconectando…</option>` : ''}`;
}

export function createAudioInputChannelOptions({ devices, deviceId, channel }: AudioInputChoice): string {
  const device = devices.find(({ id }) => id === deviceId);
  // No Padrão a entrada pode ser qualquer uma: oferece os canais da maior.
  const channels = Math.max(1, channel + 1, device?.channels ?? devices.reduce((most, item) => Math.max(most, item.channels), 1));
  return `<option value="-1"${channel < 0 ? ' selected' : ''}>Todos</option>${Array.from({ length: Math.min(32, channels) }, (_, index) => (
    `<option value="${index}"${index === channel ? ' selected' : ''}>Entrada ${index + 1}</option>`
  )).join('')}`;
}

export function createAudioSettingsMarkup(
  audioDevices: readonly AudioOutputDevice[],
  selectedAudioDeviceId: string,
  audioRouting: AudioBusRouting,
  bufferSize: BufferSize,
  sampleRate: SampleRate,
  openedChannelCount?: number,
  input: AudioInputChoice = { devices: [], deviceId: '', channel: -1 },
): string {
  const bufferOptions = BUFFER_SIZES.map((size) =>
    `<option value="${size}"${size === bufferSize ? ' selected' : ''}>${size}</option>`,
  ).join('');
  const sampleRateOptions = SAMPLE_RATES.map((rate) => (
    `<option value="${rate}"${rate === sampleRate ? ' selected' : ''}>${rate === 44_100 ? '44.100 Hz' : '48.000 Hz'}</option>`
  )).join('');
  const selectedAudioDevice = audioDevices.find(({ id }) => id === selectedAudioDeviceId);
  const channelCount = openedChannelCount ?? selectedAudioDevice?.channels ?? 2;
  const audioDeviceOptions = audioDevices.map((device) => `
    <option value="${escapeHtml(device.id)}"${device.id === selectedAudioDeviceId ? ' selected' : ''}>${escapeHtml(device.name)} · ${device.channels} canais</option>
  `).join('');
  // A ordem dos campos é a mesma na tela e no HTML, para o menu do seletor
  // saber quando abrir para cima (os dois últimos da última linha).
  const routeField = (bus: keyof AudioBusRouting, label: string) => `
    <label class="app-settings-field app-settings-field--audio-route" data-audio-route-field="${bus}">
      <span>${label}</span>
      <select data-setting="audio-route" data-audio-bus="${bus}">
        ${createAudioRouteOptions(channelCount, audioRouting[bus])}
      </select>
    </label>
  `;

  return `
    <section class="app-settings-panel app-settings-panel--devices" aria-label="Dispositivo de áudio">
      <label class="app-settings-field app-settings-field--audio-input">
        <span>Dispositivo de entrada</span>
        <select data-setting="audio-input">${createAudioInputOptions(input)}</select>
        <small class="app-settings-field__caption">Voz do Vocoder</small>
      </label>

      <label class="app-settings-field app-settings-field--audio-device">
        <span>Dispositivo de saída</span>
        <select data-setting="audio-device">
          <option value=""${selectedAudioDeviceId === '' ? ' selected' : ''}>Padrão</option>
          ${audioDeviceOptions}
        </select>
        <small class="app-settings-field__caption">Em uso: ${selectedAudioDevice ? escapeHtml(selectedAudioDevice.name) : 'saída padrão do sistema'}</small>
      </label>

      <label class="app-settings-field app-settings-field--audio-input-channel">
        <span>Canal de entrada</span>
        <select data-setting="audio-input-channel">${createAudioInputChannelOptions(input)}</select>
      </label>

      <label class="app-settings-field app-settings-field--buffer">
        <span>Buffer Size</span>
        <select data-setting="buffer-size">${bufferOptions}</select>
        <small class="app-settings-field__caption">Em uso: ${bufferSize} amostras · ${(bufferSize / (sampleRate || 48_000) * 1000).toFixed(2)} ms</small>
      </label>

      ${routeField('timbres', 'Saídas - Módulos')}

      ${routeField('music', 'Saídas - Playlist')}

      ${routeField('pads', 'Saídas - Pads')}
      ${routeField('effects', 'Saídas - Effects')}
      ${routeField('metronome', 'Saídas - Metrônomo')}

      <label class="app-settings-field app-settings-field--sample-rate">
        <span>Sample Rate</span>
        <select data-setting="sample-rate">${sampleRateOptions}</select>
      </label>

    </section>
  `;
}
