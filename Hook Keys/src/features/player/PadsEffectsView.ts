import { mobilePlayer } from './PlayerLayout';
export type PerformanceTrigger =
  | { kind: 'note'; value: string; label: string; active?: boolean; padBank?: PadBankId }
  | { kind: 'effect'; value: string; label: string; active?: boolean; effectBank?: EffectBankId; volumeDb?: number };

export const PAD_BANK_IDS = ['A', 'B'] as const;
export type PadBankId = (typeof PAD_BANK_IDS)[number];
const ALL_EFFECT_BANK_IDS = ['1', '2', '3', '4', '5', '6', '7', '8'] as const;
export type EffectBankId = (typeof ALL_EFFECT_BANK_IDS)[number];
export const EFFECT_BANK_IDS = ALL_EFFECT_BANK_IDS;

const CHROMATIC_NOTES = [
  'C',
  'C#',
  'D',
  'D#',
  'E',
  'F',
  'F#',
  'G',
  'G#',
  'A',
  'A#',
  'B',
] as const;

const RELATIVE_MINOR_BY_NOTE: Readonly<Record<(typeof CHROMATIC_NOTES)[number], string>> = {
  C: 'Am',
  'C#': 'Bbm',
  D: 'Bm',
  'D#': 'Cm',
  E: 'C#m',
  F: 'Dm',
  'F#': 'Ebm',
  G: 'Em',
  'G#': 'Fm',
  A: 'F#m',
  'A#': 'Gm',
  B: 'G#m',
};

/** Nomes na tela, como no Swift: sustenido/bemol com ♯ e ♭ (o valor do pad continua C#, D#...). */
const NOTE_DISPLAY: Readonly<Record<(typeof CHROMATIC_NOTES)[number], readonly [string, string]>> = {
  C: ['C', 'Am'], 'C#': ['C♯', 'B♭m'], D: ['D', 'Bm'], 'D#': ['E♭', 'Cm'], E: ['E', 'C♯m'], F: ['F', 'Dm'],
  'F#': ['F♯', 'E♭m'], G: ['G', 'Em'], 'G#': ['A♭', 'Fm'], A: ['A', 'F♯m'], 'A#': ['B♭', 'Gm'], B: ['B', 'A♭m'],
};

export const EFFECT_COUNT = 12;

// Cores dos pads de FX: as 8 primeiras da paleta do Swift (BronzePresetPalette), como no Mac,
// no Windows e no celular. O índice salvo é o mesmo do backup do iOS (0 a 7).
export const EFFECT_PAD_COLORS = [
  ['#ff453a', '#ff453a59'],
  ['#ff850a', '#ff850a59'],
  ['#ffd60a', '#ffd60a59'],
  ['#b9ed21', '#b9ed2159'],
  ['#30e66b', '#30e66b59'],
  ['#18e0c1', '#18e0c159'],
  ['#24d4ff', '#24d4ff59'],
  ['#4b8dff', '#4b8dff59'],
] as const;

function createPadBankButton(bank: PadBankId): string {
  const isSelected = bank === 'A';
  const number = PAD_BANK_IDS.indexOf(bank) + 1;
  return `
    <button
      class="pad-bank-button${isSelected ? ' is-selected' : ''}"
      type="button"
      data-action="select-pad-bank"
      data-pad-bank="${bank}"
      aria-pressed="${isSelected}"
    ><span class="pad-bank-button__label">Pad<span class="pad-bank-button__plural">s</span> ${number}</span></button>
  `;
}

function createEffectBankButton(bank: EffectBankId): string {
  const isSelected = bank === '1';
  return `
    <button
      class="pad-bank-button${isSelected ? ' is-selected' : ''}"
      type="button"
      data-action="select-effect-bank"
      data-effect-bank="${bank}"
      aria-pressed="${isSelected}"
    ><span>${bank === '1' ? 'Church' : `FX ${bank}`}</span></button>
  `;
}

function createNoteButton(note: string): string {
  const isSharp = note.endsWith('#');
  const relative = RELATIVE_MINOR_BY_NOTE[note as keyof typeof RELATIVE_MINOR_BY_NOTE] ?? '';
  const label = `${note} - ${relative}`;
  const [shown, shownRelative] = NOTE_DISPLAY[note as keyof typeof NOTE_DISPLAY] ?? [note, relative];
  return `
    <button
      class="performance-pad performance-pad--note${isSharp ? ' is-sharp' : ''}"
      type="button"
      data-performance-kind="note"
      data-performance-value="${note}"
      aria-label="${label}"
      aria-pressed="false"
    >
      <span class="performance-pad__note">${shown}</span>
      <small class="performance-pad__relative">${shownRelative}</small>
    </button>
  `;
}

function createEffectButton(effectNumber: number): string {
  const colors = EFFECT_PAD_COLORS[effectNumber - 1] ?? EFFECT_PAD_COLORS[0];
  return `
    <div class="performance-effect-cell">
    <button
      class="performance-pad performance-pad--effect"
      type="button"
      data-performance-kind="effect"
      data-performance-value="${effectNumber}"
      aria-label="Efeito ${effectNumber}"
      style="--effect-accent: ${colors[0]}; --effect-dark: ${colors[1]}"
    >
      <span>Efeito ${effectNumber}</span>
    </button>
    <label class="performance-effect-volume" data-effect-led-fader>
      <input type="range" min="-36" max="0" step="0.1" value="0"
        data-effect-inline-volume="${effectNumber}" aria-label="Volume do efeito ${effectNumber}">
      <output>${mobilePlayer ? '0' : '0 dB'}</output>
    </label>
    </div>
  `;
}

/** Knobs do filtro que só aparecem na lateral de Pads + FX (segurar o Keyboard).
 *  Tocar num deles abre o mesmo modal do Filter. */
function createPadsSplitFilterMarkup(): string {
  const knob = (kind: 'low' | 'high', label: string, value: string, angle: number) => `
    <button class="pads-split-knob" type="button" data-action="open-pad-filter" data-pad-split-knob="${kind}"
      style="--knob-angle:${angle}deg;--knob-accent:#ffb02e" aria-label="${label}">
      <span class="knob-focus__face" aria-hidden="true"><i></i></span>
      <span class="pads-split-knob__text"><strong>${label}</strong><output data-pad-split-value="${kind}">${value}</output></span>
    </button>`;
  return `<div class="pads-split-filters">${knob('low', 'Low Cut', '20 Hz', -135)}${knob('high', 'High Cut', '20.0 kHz', 135)}</div>`;
}

export function createPadsEffectsMarkup(): string {
  const notes = CHROMATIC_NOTES.map(createNoteButton).join('');
  const effects = Array.from(
    { length: EFFECT_COUNT },
    (_, index) => createEffectButton(index + 1),
  ).join('');

  return `
    <section class="pads-effects-view" data-player-view="pads-effects" hidden>
      <section class="performance-section performance-section--notes" aria-label="Pads de notas musicais">
        <nav class="pad-bank-selector" aria-label="Bancos dos pads">
          <span class="studio-section-title studio-section-title--pads" aria-hidden="true">Pads</span>
          ${PAD_BANK_IDS.map(createPadBankButton).join('')}
          <button class="pad-bank-button pad-filter-button" type="button" data-action="open-pad-filter"
            data-pad-filter-button aria-haspopup="dialog" aria-pressed="false"><span class="pad-filter-button__title">Filter</span><small class="pad-filter-button__range" data-pad-filter-summary>20 Hz · 20.0 kHz</small></button>
        </nav>
        <div class="performance-grid performance-grid--notes">${notes}</div>
        ${createPadsSplitFilterMarkup()}
      </section>

      <section class="performance-section performance-section--effects" aria-label="Efeitos">
        <nav class="pad-bank-selector pad-bank-selector--effects" aria-label="Bancos dos efeitos">
          <span class="studio-section-title studio-section-title--fx" aria-hidden="true">FX</span>
          ${EFFECT_BANK_IDS.map(createEffectBankButton).join('')}
          <button class="pad-bank-button performance-effects-edit" type="button"
            data-action="toggle-effect-edit" aria-label="Editar efeitos" aria-pressed="false">
            <svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
              <path d="m4 16-1 5 5-1L21 7a1.4 1.4 0 0 0 0-2l-2-2a1.4 1.4 0 0 0-2 0L4 16Zm11-11 4 4"/>
            </svg></button>
        </nav>
        <div class="pads-split-fx-bar">
          <button class="pad-bank-button" type="button" data-action="step-effect-bank" data-direction="-1" aria-label="Banco de efeitos anterior">‹</button>
          <span class="pads-split-fx-name">
            <output data-effect-bank-name>Church</output>
            <span class="pads-split-fx-dots" aria-hidden="true">${EFFECT_BANK_IDS.map((bank, index) => `<i data-effect-bank-dot="${bank}"${index === 0 ? ' class="is-selected"' : ''}></i>`).join('')}</span>
          </span>
          <button class="pad-bank-button" type="button" data-action="step-effect-bank" data-direction="1" aria-label="Próximo banco de efeitos">›</button>
          <button class="pad-bank-button pads-split-fx-edit" type="button" data-action="toggle-effect-edit" aria-label="Editar efeitos" aria-pressed="false">
            <svg viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
              <path d="m4 16-1 5 5-1L21 7a1.4 1.4 0 0 0 0-2l-2-2a1.4 1.4 0 0 0-2 0L4 16Zm11-11 4 4"/>
            </svg></button>
        </div>
        <div class="performance-grid performance-grid--effects">${effects}</div>
      </section>

      <div class="pad-filter-modal" data-pad-filter-modal role="dialog" aria-modal="true" aria-label="Filter dos Pads" hidden>
        <header class="pad-filter-modal__header">
          <h2>Filter · Pads</h2>
          <button class="pad-filter-modal__back" type="button" data-action="close-pad-filter">Voltar</button>
        </header>
        <div class="pad-filter-modal__cards">
          <div class="knob-focus__card pad-filter-card" data-pad-filter-card="low" style="--knob-angle:-135deg;--knob-progress:0;--knob-accent:#ffb02e">
            <strong>Low Cut</strong>
            <div class="knob-focus__controls">
              <div class="knob-focus__stepper" aria-label="Ajuste fino do Low Cut">
                <button type="button" data-pad-filter-step="1" aria-label="Aumentar o Low Cut">+</button>
                <button type="button" data-pad-filter-step="-1" aria-label="Diminuir o Low Cut">−</button>
              </div>
              <span class="knob-focus__face" data-pad-filter-drag aria-hidden="true"><i></i></span>
              <div class="knob-focus__fader" data-pad-filter-drag style="--focus-fader-progress:0">
                <input type="range" min="0" max="100" step="0.1" value="0" data-pad-low-cut aria-label="High-pass dos Pads" aria-valuetext="20 Hz">
              </div>
            </div>
            <output data-pad-low-cut-value>20 Hz</output>
          </div>
          <div class="knob-focus__card pad-filter-card" data-pad-filter-card="high" style="--knob-angle:135deg;--knob-progress:1;--knob-accent:#ffb02e">
            <strong>High Cut</strong>
            <div class="knob-focus__controls">
              <div class="knob-focus__stepper" aria-label="Ajuste fino do High Cut">
                <button type="button" data-pad-filter-step="1" aria-label="Aumentar o High Cut">+</button>
                <button type="button" data-pad-filter-step="-1" aria-label="Diminuir o High Cut">−</button>
              </div>
              <span class="knob-focus__face" data-pad-filter-drag aria-hidden="true"><i></i></span>
              <div class="knob-focus__fader" data-pad-filter-drag style="--focus-fader-progress:1">
                <input type="range" min="0" max="100" step="0.1" value="100" data-pad-high-cut aria-label="Low-pass dos Pads" aria-valuetext="20.0 kHz">
              </div>
            </div>
            <output data-pad-high-cut-value>20.0 kHz</output>
          </div>
        </div>
      </div>
    </section>
  `;
}

export function readPerformanceTrigger(button: HTMLButtonElement): PerformanceTrigger | null {
  const kind = button.dataset.performanceKind;
  const value = button.dataset.performanceValue;
  if (!value) return null;

  if (kind === 'note') return { kind, value, label: `Nota ${value}` };
  if (kind === 'effect') return { kind, value, label: `Efeito ${value}` };
  return null;
}
