import type { SoundCatalogCategory } from '../sound-library/SoundCatalog';
import { createEffectKnob } from './ModuleEffectsView';
import { fixedSoundButton, librarySectionButton } from './SoundSelectionView';
import {
  VOCODER_LIBRARY_CARRIER, VOCODER_PARAMETERS, VOCODER_SYNTH_CARRIER, VOCODER_TIMBRES,
  formatVocoderValue, vocoderBarHeight, vocoderLibrarySections, type ModuleVocoderSettings,
} from './Vocoder';

export interface VocoderPageView {
  /** Timbre da biblioteca que está no módulo. */
  soundName: string | null;
  synthNames: readonly string[];
  /** O usuário não liberou o microfone. */
  denied: boolean;
}

/** Página Vocoder do Settings (BronzeNativeVocoderEditor do Swift). */
export function createVocoderPageMarkup(settings: ModuleVocoderSettings, view: VocoderPageView): string {
  const timbre = VOCODER_TIMBRES.find(({ carrier }) => carrier === settings.carrier);
  const synth = settings.carrier === VOCODER_SYNTH_CARRIER;
  const library = settings.carrier === VOCODER_LIBRARY_CARRIER && view.soundName !== null;
  const button = (action: string, label: string, on: boolean, extra = '') => `
    <button type="button" class="vocoder-choice${on ? ' is-selected' : ''}${extra}" data-vocoder-action="${action}" aria-pressed="${on}"><span>${escapeMarkup(label)}</span></button>`;
  return `
    <section class="module-effect-editor module-vocoder-editor" data-module-effect-editor="vocoder" aria-label="Vocoder">
      <div class="vocoder-display">
        <canvas data-vocoder-display role="img" aria-label="Voz e bandas do Vocoder"></canvas>
        ${view.denied ? `<div class="vocoder-permission"><strong>O Vocoder precisa do microfone</strong>
          <button type="button" data-vocoder-action="permission">Abrir Ajustes</button></div>` : ''}
      </div>
      <div class="vocoder-sources">
        ${button('timbres', timbre?.name ?? 'Timbres', Boolean(timbre), ' has-menu')}
        ${button('synths', synth ? `Synth: ${view.synthNames[settings.synthPreset] ?? settings.synthPreset + 1}` : 'Bronze Synth', synth, ' has-menu')}
        ${button('library', view.soundName ?? 'Biblioteca', library)}
        <small>Bandas</small>
        ${button('bands-16', '16', settings.bands === 16, ' is-narrow')}
        ${button('bands-32', '32', settings.bands === 32, ' is-narrow')}
        ${button('isolate', `Isolador ${settings.isolate ? 'ON' : 'OFF'}`, settings.isolate, ' is-isolate')}
      </div>
      <div class="module-effect-controls module-effect-controls--vocoder">
        ${VOCODER_PARAMETERS.map(({ key, label, min, max, step }) => createEffectKnob('vocoder', {
          key, label, min, max, step, value: settings[key], formatted: formatVocoderValue(key, settings[key]),
        })).join('')}
      </div>
    </section>
  `;
}

/** Lista de timbres prontos ou de presets do Bronze Synth, por cima da página. */
export function createVocoderPickerMarkup(
  kind: 'timbres' | 'synths', settings: ModuleVocoderSettings, synthNames: readonly string[],
): string {
  const items = kind === 'timbres'
    ? VOCODER_TIMBRES.map((item, index) => ({ index, name: item.name, on: item.carrier === settings.carrier }))
    : synthNames.map((name, index) => ({ index, name, on: settings.carrier === VOCODER_SYNTH_CARRIER && settings.synthPreset === index }));
  return `
    <div class="vocoder-picker" data-vocoder-picker role="dialog" aria-label="${kind === 'timbres' ? 'Timbres do Vocoder' : 'Presets do Bronze Synth'}">
      <header><strong>${kind === 'timbres' ? 'Timbres' : 'Bronze Synth'}</strong>
        <button type="button" data-vocoder-action="close-picker">Voltar</button></header>
      <div>${items.map(({ index, name, on }) => `
        <button type="button" class="vocoder-choice${on ? ' is-selected' : ''}" data-vocoder-${kind === 'timbres' ? 'timbre' : 'synth'}="${index}" aria-pressed="${on}"><span>${escapeMarkup(name)}</span></button>`).join('')}
      </div>
    </div>
  `;
}

/** Aba Biblioteca do Vocoder: só os timbres de Synth, Synth Pad e Lead. */
export function createVocoderLibraryMarkup(
  categories: readonly SoundCatalogCategory[],
  requestedSection: string | null,
  timbreId: string | null,
  installed: ReadonlySet<string>,
  seen: ReadonlySet<string>,
  locked: ReadonlySet<string>,
): string {
  const sections = vocoderLibrarySections(categories);
  const chosen = sections.find(({ id }) => id === requestedSection)
    ?? sections.find(({ sounds }) => sounds.some(({ id }) => `fixed:${id}` === timbreId)) ?? sections[0];
  return `
    <section class="module-effect-editor vocoder-library-page" data-module-effect-editor="vocoder" aria-label="Timbres da biblioteca para o Vocoder">
      <nav class="library-sections" aria-label="Categorias">
        ${sections.map((item) => librarySectionButton(item.name, item.color, item === chosen, `data-vocoder-section="${escapeMarkup(item.id)}"`)).join('')}
      </nav>
      <div class="fixed-sound-sections">
        ${chosen?.sounds.length ? `<div class="fixed-sound-grid">
          ${chosen.sounds.map((sound) => fixedSoundButton(sound, installed, timbreId, seen, locked)).join('')}
        </div>` : '<p class="sound-browser__empty">Nenhum timbre de Synth, Synth Pad ou Lead na biblioteca.</p>'}
      </div>
    </section>
  `;
}

/** Voz e bandas já suavizadas, na ordem do motor. */
export interface VocoderLevels {
  voice: number;
  open: boolean;
  bands: number[];
}

/** Barras das bandas (grave à esquerda) e, no lado, a voz que está entrando com a luz do Gate. */
export function drawVocoderDisplay(canvas: HTMLCanvasElement, levels: VocoderLevels, count: number): void {
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  if (width < 2 || height < 2) return;
  const ratio = Math.max(1, window.devicePixelRatio || 1);
  const w = Math.round(width * ratio);
  const h = Math.round(height * ratio);
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== h) canvas.height = h;
  const context = canvas.getContext('2d');
  if (!context) return;
  context.setTransform(ratio, 0, 0, ratio, 0, 0);
  context.clearRect(0, 0, width, height);
  const meter = 14;
  const led = 10;
  const voiceHeight = Math.max(1, height - led);
  context.fillStyle = 'rgba(255, 255, 255, .08)';
  context.fillRect(0, 0, meter, voiceHeight);
  const voice = vocoderBarHeight(levels.voice);
  if (voice > 0) {
    context.fillStyle = levels.voice >= 1 ? '#ff4246' : levels.voice >= 0.5 ? '#ffd702' : '#31d158';
    context.fillRect(0, voiceHeight * (1 - voice), meter, voiceHeight * voice);
  }
  context.fillStyle = levels.open ? '#31d158' : 'rgba(255, 255, 255, .18)';
  context.beginPath();
  context.arc(meter / 2, height - 3.5, 3.5, 0, Math.PI * 2);
  context.fill();
  const left = meter + 8;
  const gap = count > 16 ? 2 : 4;
  const bar = Math.max(1, (width - left - (count - 1) * gap) / count);
  for (let index = 0; index < count; index += 1) {
    const x = left + index * (bar + gap);
    context.fillStyle = 'rgba(255, 255, 255, .05)';
    context.fillRect(x, 0, bar, height);
    const size = vocoderBarHeight(levels.bands[index] ?? 0);
    if (size <= 0) continue;
    // Matiz do Swift: de 0,98 (vermelho, graves) a 0,62 (azul, agudos).
    context.fillStyle = `hsl(${(0.98 - 0.36 * (index / Math.max(1, count - 1))) * 360} 100% 62.5%)`;
    context.fillRect(x, height * (1 - size), bar, height * size);
  }
}

function escapeMarkup(value: string): string {
  return value.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;').replace(/'/g, '&#39;');
}
