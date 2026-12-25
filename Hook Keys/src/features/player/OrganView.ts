// Bronze B3: o módulo 7 toca órgão. No lugar da Biblioteca ele abre esta tela,
// igual ao BronzeNativeOrganEditor do Swift: o Rotary (Leslie) com os quatro
// encoders em cima e o console dos nove drawbars embaixo. Cada drawbar tem um SF2
// próprio e o quanto ele está puxado para baixo vira o volume daquela barra.
import { effectControlProgress, formatModuleEffectValue, readModuleRotarySettings } from './ModuleEffectsView';
import { createPerformanceKeysMarkup, SPLIT_KEYBOARD_RANGE } from './PerformanceKeyboard';
import './StudioWidgets';

/** Foto do órgão à direita do Rotary e dos Drawbars (tablet, Windows e Mac antigo). */
const ORGAN_PHOTO = '/assets/organ/bronze-b3.jpg';

/** Teclado de 61 notas (C1 a C6) das telas do B3 e do Synth; toca como o teclado da tela. */
export function createEditorKeyboardMarkup(style: 'organ' | 'neon', midi: boolean, label: string): string {
  return `<div class="editor-keyboard editor-keyboard--${style}" data-editor-keyboard${midi ? ' data-editor-keyboard-midi' : ''} aria-label="${label}">${
    createPerformanceKeysMarkup(SPLIT_KEYBOARD_RANGE[0], SPLIT_KEYBOARD_RANGE[1])}</div>`;
}

/** Os dois manuais (UPPER e LOWER), um em cima do outro, no móvel de madeira com as laterais do órgão. */
function organManualsMarkup(): string {
  const manual = (name: string, midi: boolean) => `
    <div class="b3-manual">
      <div class="b3-manual__rail"><i class="b3-dot" aria-hidden="true"></i><span>${name}</span></div>
      ${createEditorKeyboardMarkup('organ', midi, `Manual ${name === 'UPPER' ? 'superior' : 'inferior'} do órgão`)
        .replace('data-editor-keyboard', `data-editor-keyboard data-organ-manual="${name === 'UPPER' ? 'upper' : 'lower'}"`)}
    </div>`;
  return `
    <div class="b3-manuals">
      <i class="b3-cheek" aria-hidden="true"></i>
      <div class="b3-manual-stack">${manual('UPPER', true)}${manual('LOWER', false)}</div>
      <i class="b3-cheek b3-cheek--right" aria-hidden="true"></i>
    </div>`;
}

export interface OrganSettings {
  drawbars: number[];
  /** Drawbars do LOWER (o segundo manual): vêm todos fechados. */
  lowerDrawbars: number[];
  /** Dispositivo de cada manual: -2 = o do módulo (padrão), 0..2 = MIDI 1 a 3. */
  upperInput: number;
  lowerInput: number;
}

// Pés de cada barra, na ordem do Hammond. O rótulo de baixo é o harmônico.
export const ORGAN_DRAWBARS: readonly { feet: string; name: string; tone: 'red' | 'white' | 'black' }[] = [
  { feet: '16', name: 'Bass 16', tone: 'red' },
  { feet: '5 1/3', name: 'Quint 5 1/3', tone: 'red' },
  { feet: '8', name: 'Flutes 8', tone: 'white' },
  { feet: '4', name: 'Oboes 4', tone: 'white' },
  { feet: '2 2/3', name: 'Tramp 2 2/3', tone: 'black' },
  { feet: '2', name: 'Str 2', tone: 'white' },
  { feet: '1 3/5', name: 'Flutes 1 3/5', tone: 'black' },
  { feet: '1 1/3', name: 'Str 1 1/3', tone: 'black' },
  { feet: '1', name: 'Str 1', tone: 'white' },
];

export const ORGAN_DRAWBAR_MAX = 8;

// Registro clássico de partida: os três primeiros pés abertos.
const DEFAULT_DRAWBARS = [8, 8, 8, 0, 0, 0, 0, 0, 0];

// Rótulos do BronzeOrganDrawbar do Swift.
const FOOTAGE = ["16'", "5⅓'", "8'", "4'", "2⅔'", "2'", "1⅗'", "1⅓'", "1'"];
const HARMONIC = ['SUB', '5TH', 'FUND', '8VA', '12TH', '15TH', '17TH', '19TH', '22ND'];
// Famílias do B3: marrons (subharmônicos), brancos (oitavas) e pretos (quintas e terças).
const FAMILY = {
  red: { grip: '#7a3424', accent: '#ff8a4c' },
  white: { grip: '#e9e1d2', accent: '#ffd27a' },
  black: { grip: '#1d1c21', accent: '#7fd8ff' },
} as const;

const SPEEDS = [
  { key: 'brake', label: 'Brake', color: '#ff5a5a' },
  { key: 'slow', label: 'Slow', color: '#ffd25a' },
  { key: 'fast', label: 'Fast', color: '#ff8a3c' },
] as const;

export function readOrganSettings(value: unknown): OrganSettings {
  const source = value && typeof value === 'object' ? value as Record<string, unknown> : {};
  const bars = (raw: unknown, fallback: readonly number[]) => {
    const stored = Array.isArray(raw) ? raw : [];
    return ORGAN_DRAWBARS.map((_, index) => {
      const bar = Number(stored[index]);
      if (!Number.isFinite(bar)) return fallback[index] ?? 0;
      return Math.min(ORGAN_DRAWBAR_MAX, Math.max(0, Math.round(bar)));
    });
  };
  const input = (raw: unknown) => {
    const slot = Number(raw);
    return Number.isInteger(slot) && slot >= -2 && slot <= 2 ? slot : -2;
  };
  return {
    drawbars: bars(source.drawbars, DEFAULT_DRAWBARS),
    lowerDrawbars: bars(source.lowerDrawbars, []),
    upperInput: input(source.upperInput),
    lowerInput: input(source.lowerInput),
  };
}

// Quanto cada barra soa, de 0 (fechada, em cima) a 1 (toda puxada, embaixo).
export function organDrawbarGain(position: number): number {
  return Math.min(ORGAN_DRAWBAR_MAX, Math.max(0, position)) / ORGAN_DRAWBAR_MAX;
}

/** Registro dos drawbars como no Swift: "88 8000 000". */
export function organRegistration(drawbars: readonly number[]): string {
  const digits = ORGAN_DRAWBARS.map((_, index) => String(Math.min(ORGAN_DRAWBAR_MAX, Math.max(0, Math.round(drawbars[index] ?? 0)))));
  return `${digits.slice(0, 2).join('')} ${digits.slice(2, 6).join('')} ${digits.slice(6, 9).join('')}`;
}

function drawbarMarkup(index: number, position: number): string {
  const drawbar = ORGAN_DRAWBARS[index] ?? ORGAN_DRAWBARS[0]!;
  const family = FAMILY[drawbar.tone];
  const ticks = Array.from({ length: ORGAN_DRAWBAR_MAX + 1 }, (_, stage) => `<i class="b3-drawbar__tick${
    stage > 0 && stage <= position ? ' is-lit' : ''}${stage % 4 === 0 ? ' is-long' : ''}" style="--s:${stage}"></i>`).join('');
  return `
    <div class="b3-drawbar b3-drawbar--${drawbar.tone}${position === 0 ? ' is-closed' : ''}"
      style="--drawbar-position:${position};--b3-tint:${family.accent};--b3-grip:${family.grip}">
      <span class="b3-drawbar__label"><b>${FOOTAGE[index]}</b><small>${HARMONIC[index]}</small></span>
      <div class="b3-drawbar__track" data-organ-drawbar-track="${index}"
        role="slider" tabindex="0" aria-label="${drawbar.name}"
        title="Learn CC: segure por 2 segundos no app ou clique com o botão direito no desktop"
        aria-valuemin="0" aria-valuemax="${ORGAN_DRAWBAR_MAX}" aria-valuenow="${position}"
        aria-valuetext="${position} de ${ORGAN_DRAWBAR_MAX}">
        <span class="b3-drawbar__ticks" aria-hidden="true">${ticks}</span>
        <i class="b3-drawbar__slot" aria-hidden="true"></i>
        <i class="b3-drawbar__fill" aria-hidden="true"></i>
        <b class="b3-drawbar__grip" aria-hidden="true"></b>
      </div>
      <input type="range" min="0" max="${ORGAN_DRAWBAR_MAX}" step="1" value="${position}"
        data-organ-drawbar="${index}" aria-hidden="true" tabindex="-1">
      <output data-organ-drawbar-value="${index}">${position}</output>
    </div>
  `;
}

interface RotaryKnob {
  key: 'slowHz' | 'fastHz' | 'rampSeconds' | 'depth';
  label: string;
  min: number;
  max: number;
  step: number;
  tint: string;
}

const ROTARY_KNOBS: readonly RotaryKnob[] = [
  { key: 'slowHz', label: 'Slow', min: 0.2, max: 2, step: 0.01, tint: '#ffd25a' },
  { key: 'fastHz', label: 'Fast', min: 2, max: 10, step: 0.01, tint: '#ff8a3c' },
  { key: 'rampSeconds', label: 'Acceleration', min: 0.1, max: 10, step: 0.01, tint: '#b18cff' },
  { key: 'depth', label: 'Depth', min: 0, max: 100, step: 1, tint: '#5ee8c0' },
];

function rotaryKnobMarkup(knob: RotaryKnob, value: number): string {
  const control = `rotary:${knob.key}`;
  const progress = effectControlProgress(control, value, knob.min, knob.max);
  const logarithmic = knob.key !== 'depth';
  const formatted = formatModuleEffectValue('rotary', knob.key, value);
  return `
    <label class="module-effect-knob b3-knob" style="--studio-tint:${knob.tint};--knob-accent:${knob.tint};--knob-angle:${-135 + progress * 270}deg;--knob-progress:${progress}">
      <span class="b3-knob__title">${knob.label}</span>
      <bronze-encoder aria-hidden="true"></bronze-encoder>
      <input type="range" min="${knob.min}" max="${knob.max}" step="${knob.step}" value="${value}" data-module-effect-kind="rotary" data-module-effect-control="${knob.key}"${logarithmic ? ' data-scale="log"' : ''} aria-label="${knob.label}" aria-valuetext="${formatted}">
      <output data-module-effect-output="${knob.key}">${formatted}</output>
    </label>
  `;
}

/** Os nove drawbars do manual escolhido (as abas UPPER/LOWER só trocam quais aparecem). */
export function organDrawbarsMarkup(drawbars: readonly number[]): string {
  return drawbars.map((position, index) => drawbarMarkup(index, position)).join('');
}

// "pianokeys" do SF Symbols: teclas brancas cheias e as pretas vazadas.
const PIANO_KEYS_ICON = '<svg viewBox="0 0 24 22" aria-hidden="true"><path fill-rule="evenodd" d="M4.5 2h15A2.5 2.5 0 0 1 22 4.5v13a2.5 2.5 0 0 1-2.5 2.5h-15A2.5 2.5 0 0 1 2 17.5v-13A2.5 2.5 0 0 1 4.5 2zM5.4 2h3.2v10.5H5.4zM10.4 2h3.2v10.5h-3.2zM15.4 2h3.2v10.5h-3.2zM6.55 12.5h.9V20h-.9zM11.55 12.5h.9V20h-.9zM16.55 12.5h.9V20h-.9z"/></svg>';

/** Map Keyboard: qual dispositivo MIDI toca o UPPER e qual toca o LOWER. Padrão: o dispositivo do módulo nos dois. */
export function createOrganMapKeyboardMarkup(moduleSettings: Readonly<Record<string, unknown>>, slotNames: readonly string[]): string {
  const settings = readOrganSettings(moduleSettings.organ);
  const row = (name: 'UPPER' | 'LOWER', input: number) => `
    <label class="app-settings-field organ-map-keyboard__row">
      <span>Dispositivo do ${name}</span>
      <select data-setting="organ-manual-input" data-organ-manual="${name === 'UPPER' ? 'upper' : 'lower'}">
        <option value="-2"${input < 0 ? ' selected' : ''}>Padrão</option>
        ${[0, 1, 2].map((slot) => `<option value="${slot}"${input === slot ? ' selected' : ''}>MIDI ${slot + 1} · ${slotNames[slot] ?? 'Nenhum'}</option>`).join('')}
      </select>
    </label>`;
  return `<section class="organ-map-keyboard">${row('UPPER', settings.upperInput)}${row('LOWER', settings.lowerInput)}</section>`;
}

/** `manuals`: foto e os dois teclados do órgão (fora do celular, como no iPad e no Mac). */
export function createOrganMarkup(moduleSettings: Readonly<Record<string, unknown>>, manuals = false, editingLower = false): string {
  const settings = readOrganSettings(moduleSettings.organ);
  const lower = manuals && editingLower;
  const shown = lower ? settings.lowerDrawbars : settings.drawbars;
  const tab = (name: 'UPPER' | 'LOWER') => {
    const selected = (name === 'LOWER') === lower;
    return `<button type="button" class="b3-manual-tab${selected ? ' is-selected' : ''}" data-organ-manual-tab="${name === 'UPPER' ? 'upper' : 'lower'}"
      aria-pressed="${selected}" aria-label="Drawbars do ${name}"><i aria-hidden="true"></i><span>${name}</span></button>`;
  };
  const rotary = readModuleRotarySettings(moduleSettings.rotary);
  return `
    <section class="b3-editor${manuals ? ' has-manuals' : ''}" data-organ-panel>
      ${manuals ? '<div class="b3-main"><div class="b3-controls">' : ''}
      <div class="b3-top">
        <div class="b3-leslie" data-organ-leslie data-speed="${rotary.speed}">
          <div class="b3-leslie__head">
            <i class="b3-dot" aria-hidden="true"></i>
            <span class="b3-caption">Rotary</span>
            <button type="button" data-module-rotary-cabinet class="b3-cabinet${rotary.cabinetEnabled ? ' is-selected' : ''}"
              aria-pressed="${rotary.cabinetEnabled}"><i aria-hidden="true"></i>Gabinet</button>
          </div>
          <div class="b3-leslie__row">
            <bronze-leslie-rotor aria-hidden="true"></bronze-leslie-rotor>
            <div class="b3-speeds" role="group" aria-label="Velocidade do Rotary">
              ${SPEEDS.map((speed) => `<button type="button" class="b3-speed${rotary.speed === speed.key ? ' is-selected' : ''}"
                data-module-rotary-speed="${speed.key}" aria-pressed="${rotary.speed === speed.key}"
                style="--speed-color:${speed.color}"><i aria-hidden="true"></i><span>${speed.label}</span></button>`).join('')}
            </div>
          </div>
        </div>
        ${ROTARY_KNOBS.map((knob) => rotaryKnobMarkup(knob, rotary[knob.key])).join('')}
      </div>
      <div class="b3-console">
        <div class="b3-console__head">
          <div class="b3-console__side">
            <i class="b3-dot" aria-hidden="true"></i>
            <span class="b3-caption">Drawbars</span>
          </div>
          ${manuals ? `<div class="b3-manual-tabs" role="group" aria-label="Manual dos drawbars">${tab('UPPER')}${tab('LOWER')}</div>` : ''}
          <div class="b3-console__side b3-console__side--end">
            ${manuals ? `<button type="button" class="b3-map-keyboard" data-modal-action="open-organ-map-keyboard"
              aria-label="Map Keyboard: dispositivo do Upper e do Lower">${PIANO_KEYS_ICON}<span>Map Keyboard</span></button>` : ''}
            <output class="b3-registration" data-organ-registration aria-label="Registro dos drawbars">${organRegistration(shown)}</output>
          </div>
        </div>
        <div class="b3-drawbars" role="group" aria-label="Drawbars" data-organ-drawbars data-organ-manual="${lower ? 'lower' : 'upper'}">
          ${organDrawbarsMarkup(shown)}
        </div>
      </div>
      ${manuals ? `</div><img class="b3-photo" src="${ORGAN_PHOTO}" alt="" aria-hidden="true" draggable="false"></div>${organManualsMarkup()}` : ''}
    </section>
  `;
}
