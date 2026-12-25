import catalog from '../../../assets/CatSynth.json';
import { createParameterKnobMarkup } from './ParameterKnobView';
import './StudioWidgets';
import { readGlideMode, readGlideVelocity, type GlideMode } from './GlideView';

export const SYNTH_NAME = 'Bronze Synth';
export const SYNTH_PRESET_COUNT = catalog.presets.length;
export const synthFactoryNames = catalog.presets.map(preset => preset.name);

export function readSynthPresetColors(raw: unknown): number[] {
  const values = Array.isArray(raw) ? raw : [];
  return catalog.presets.map((preset, i) => {
    const index = values[i];
    return Number.isInteger(index) && catalog.presetColors[index] ? index : preset.color;
  });
}

function synthColorStyle(index: number): string {
  const { hex } = catalog.presetColors[index]!;
  return '--synth-accent:' + hex + ';--synth-tint:' + hex + '61';
}

export function createSynthPresetAppearance(name: string, color: number): string {
  const choices = catalog.presetColors.map((option, i) =>
    '<label class="synth-color-option" style="--synth-accent:' + option.hex + '">' +
      '<input type="radio" name="synth-preset-color" value="' + i + '" aria-label="' + option.name + '"' +
      (i === color ? ' checked' : '') + '><span aria-hidden="true"></span></label>').join('');
  return '<div class="synth-preset-identity"><label class="preset-name-editor__field"><span>Nome do preset</span>' +
    '<input type="text" maxlength="20" autocomplete="off" data-synth-preset-name-input value="' + escapeText(name) +
    '"></label><output aria-label="Prévia do preset" class="synth-preset-preview" style="' + synthColorStyle(color) +
    '">' + escapeText(name) + '</output></div><fieldset class="synth-preset-palette"><legend>Cor do preset</legend>' +
    '<span data-synth-color-name>' + catalog.presetColors[color]!.name + '</span><div>' + choices + '</div></fieldset>';
}

export function updateSynthPresetPreview(editor: HTMLElement, fallbackName: string): void {
  const choice = editor.querySelector<HTMLInputElement>('input[name="synth-preset-color"]:checked');
  const preview = editor.querySelector<HTMLOutputElement>('.synth-preset-preview');
  const label = editor.querySelector<HTMLElement>('[data-synth-color-name]');
  const input = editor.querySelector<HTMLInputElement>('[data-synth-preset-name-input]');
  if (!choice || !input || !preview || !label) return;
  const index = Number(choice.value);
  const color = catalog.presetColors[index];
  if (!color) return;
  preview.style.setProperty('--synth-accent', color.hex);
  preview.style.setProperty('--synth-tint', color.hex + '61');
  preview.textContent = input.value.trim() || fallbackName;
  label.textContent = color.name;
}

export interface SynthModuleSettings {
  catPatch: number[];
  holdMs: number;
  glideMs: number;
  glideSync: boolean;
  glideMode: GlideMode;
  glideVelocityEnabled: boolean;
  glideVelocityInverted: boolean;
  glideVelocityThreshold: number;
  voiceMode: 'mono' | 'poly';
  noVelocitySensitivity: boolean;
  /** OSC 1–3 desligados (igual ao oscillatorsOff do Swift); ausente = todos ligados. */
  oscillatorsOff?: boolean[];
  /** Glide Auto: só desliza quando a nota nova entra em legato. */
  glideAuto?: boolean;
}

function clamp(value: unknown, min: number, max: number, fallback = min): number {
  return typeof value === 'number' && Number.isFinite(value) ? Math.min(max, Math.max(min, value)) : fallback;
}

export function readSynthSettings(value: unknown): SynthModuleSettings {
  const raw = (value && typeof value === 'object' ? value : {}) as Record<string, unknown>;
  const first = catalog.presets[0]!.values;
  const saved = Array.isArray(raw.catPatch) && raw.catPatch.length === first.length ? raw.catPatch : undefined;
  const patch = saved ?? first;
  const catPatch = catalog.controls.map((control, i) => {
    const v = clamp(patch[i], control.min, control.max, first[i]!);
    return control.choices ? Math.round(v) : v;
  });
  const velocity = readGlideVelocity(raw);
  return {
    catPatch, holdMs: clamp(raw.holdMs, 0, 15000, saved ? 0 : catalog.presets[0]!.holdMs),
    glideMs: catPatch[30]! * 1000, glideSync: raw.glideSync === true, glideMode: readGlideMode(raw),
    glideVelocityEnabled: velocity.enabled, glideVelocityInverted: velocity.inverted,
    glideVelocityThreshold: velocity.threshold, voiceMode: catPatch[33] ? 'mono' : 'poly',
    noVelocitySensitivity: raw.noVelocitySensitivity === true,
    ...(Array.isArray(raw.oscillatorsOff) && raw.oscillatorsOff.slice(0, 3).some((off) => off === true)
      ? { oscillatorsOff: [0, 1, 2].map((i) => (raw.oscillatorsOff as unknown[])[i] === true) } : {}),
    ...(raw.glideAuto === true ? { glideAuto: true } : {}),
  };
}

export function synthOscillatorOn(settings: SynthModuleSettings, index: number): boolean {
  return settings.oscillatorsOff?.[index] !== true;
}

export function setSynthOscillator(settings: SynthModuleSettings, index: number, on: boolean): void {
  if (index < 0 || index > 2) return;
  const off = [0, 1, 2].map((i) => !synthOscillatorOn(settings, i));
  off[index] = !on;
  if (off.some(Boolean)) settings.oscillatorsOff = off;
  else delete settings.oscillatorsOff;
}

/** Opções do CatSynth no motor: bits 0–2 desligam OSC 1–3, bit 3 é o Glide Auto. */
export function synthEngineOptions(settings: SynthModuleSettings): number {
  return [0, 1, 2].reduce((options, i) => options | (synthOscillatorOn(settings, i) ? 0 : 1 << i), settings.glideAuto ? 8 : 0);
}

export function factorySynthPreset(slot: number): SynthModuleSettings {
  const preset = catalog.presets[Math.round(clamp(slot, 1, SYNTH_PRESET_COUNT)) - 1]!;
  return readSynthSettings({ catPatch: preset.values, holdMs: preset.holdMs });
}

export function factorySynthBankSettings() {
  const synth = factorySynthPreset(1);
  return {
    synthBankRevision: catalog.bankRevision,
    synth,
    synthPresets: catalog.presets.map((_, i) => factorySynthPreset(i + 1)),
    synthPresetNames: [...synthFactoryNames],
    synthPresetColors: readSynthPresetColors(undefined),
    synthActivePreset: 1,
    ...synthEnvelope(synth),
  };
}

export function restoreSynthBank(settings: Record<string, unknown>, saved?: Record<string, unknown> | null): void {
  if (typeof saved?.synthBankRevision !== 'number' || saved.synthBankRevision < catalog.bankRevision) {
    Object.assign(settings, factorySynthBankSettings());
    return;
  }
  const sound = readSynthSettings(saved.synth);
  Object.assign(settings, synthEnvelope(sound), { synth: sound });
}

function indexFor(key: string): number {
  return /^cat\d+$/.test(key) ? Number(key.slice(3)) : -1;
}

/** Igual ao BronzeProcessorParameter do Swift: Hz e ms com mínimo acima de zero andam em log. */
function logarithmicControl(control: { unit: string; min: number } | undefined): boolean {
  return Boolean(control && control.min > 0 && ['frequency', 'hertz', 'milliseconds'].includes(control.unit));
}

export function patchValueAtProgress(key: string, progress: number): number | undefined {
  const p = clamp(progress, 0, 1);
  if (key === 'holdMs') return Math.round(p * 15000);
  const control = catalog.controls[indexFor(key)];
  if (!control) return;
  const value = logarithmicControl(control) ? control.min * (control.max / control.min) ** p
    : control.min + p * (control.max - control.min);
  return control.choices || control.unit === 'semitones' ? Math.round(value) : value;
}

export function writeSynthParameter(settings: SynthModuleSettings, key: string, value: number): void {
  if (key === 'holdMs') { settings.holdMs = clamp(value, 0, 15000); return; }
  const index = indexFor(key);
  const control = catalog.controls[index];
  if (!control) return;
  const bounded = clamp(value, control.min, control.max);
  settings.catPatch[index] = control.choices ? Math.round(bounded) : bounded;
  if (index === 30) settings.glideMs = bounded * 1000;
  if (index === 33) settings.voiceMode = bounded ? 'mono' : 'poly';
}

export function synthEnvelope(settings: SynthModuleSettings) {
  const p = settings.catPatch;
  return { attackMs: p[18]! * 1000, holdMs: settings.holdMs, decayMs: p[19]! * 1000,
    sustainDb: 20 * Math.log10(Math.max(.001, p[20]!)), releaseMs: p[21]! * 1000 };
}

export function setSynthEnvelopeValue(settings: SynthModuleSettings, key: keyof ReturnType<typeof synthEnvelope>, value: number): void {
  if (key === 'holdMs') { writeSynthParameter(settings, key, value); return; }
  const index = { attackMs: 18, decayMs: 19, sustainDb: 20, releaseMs: 21 }[key];
  const raw = key === 'sustainDb' ? (value <= -60 ? 0 : 10 ** (value / 20)) : value / 1000;
  writeSynthParameter(settings, 'cat' + index, raw);
}

export function formatSynthValue(key: string, value: number): string {
  const c = catalog.controls[indexFor(key)];
  // Textos do Swift: "%.0f ms" e, a partir de 1 s, "%.1f s"; Fine em "cents".
  if (key === 'holdMs' || c?.unit === 'milliseconds') {
    const ms = key === 'holdMs' ? value : value * 1000;
    return ms >= 1000 ? (ms / 1000).toFixed(1) + ' s' : Math.round(ms) + ' ms';
  }
  if (!c) return '';
  if (c.choices) return c.choices[Math.round(value)] ?? '';
  if (c.unit === 'amplitude') return value <= .001 ? '−60 dB' : (20 * Math.log10(value)).toFixed(1) + ' dB';
  if (c.unit === 'percent') return Math.round(value * 100) + '%';
  if (c.unit === 'frequency') return value >= 1000 ? (value / 1000).toFixed(1) + ' kHz' : Math.round(value) + ' Hz';
  if (c.unit === 'hertz') return value.toFixed(2) + ' Hz';
  if (c.unit === 'rawCents') return Math.round(value) + ' cents';
  return String(Number(value.toFixed(2))) + ({ semitones: ' st', bend: ' st' }[c.unit] ?? '');
}

function escapeText(s: string): string {
  return s.replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]!));
}

function parameterCard(settings: SynthModuleSettings, index: number): string {
  const c = catalog.controls[index];
  const key = c ? 'cat' + index : 'holdMs';
  const label = c?.name ?? 'Hold';
  const value = c ? settings.catPatch[index]! : settings.holdMs;
  const display = formatSynthValue(key, value);
  if (c?.choices) {
    // Escolhas: botões do BronzeDeckButtonStyle (cinza, o escolhido com contorno branco).
    const options = c.choices.map((choice, option) =>
      `<label class="cat-choice${option === value ? ' is-selected' : ''}"><input type="radio" name="synth-${key}" data-synth-option="${key}" value="${option}"${option === value ? ' checked' : ''}><span>${escapeText(choice)}</span></label>`
    ).join('');
    return `<div class="cat-control cat-choices" role="radiogroup" aria-label="${escapeText(label)}" data-cat-choice="${key}">${options}</div>`;
  }
  const time = !c || c.unit === 'milliseconds';
  const frequency = c?.unit === 'frequency';
  const logarithmic = !frequency && logarithmicControl(c);
  const scale = c?.scale ?? 1;
  const min = frequency ? 0 : (c?.min ?? 0) * scale;
  const max = frequency ? 1000 : (c?.max ?? 15000) * scale;
  const position = frequency ? Math.log(value / c.min) / Math.log(c.max / c.min) * 1000 : value * scale;
  const step = time || frequency || c?.unit === 'semitones' || c?.unit === 'rawCents' ? 1 : .001;
  const progress = logarithmic ? Math.log(Math.max(min, position) / min) / Math.log(max / min) : (position - min) / (max - min);
  const input = '<input type="range" min="' + min + '" max="' + max + '" step="' + step + '" value="' + position +
    '" data-synth-parameter="' + key + '"' + (time ? ' data-cat-time' : '') + (logarithmic ? ' data-scale="log"' : '') +
    ' aria-label="' + label + '" aria-valuetext="' + display + '">';
  // Glide: o topo do cartão é o botão Auto (topAction do BronzeParameterCard).
  const head = index === 30
    ? '<button type="button" class="cat-control__action' + (settings.glideAuto ? ' is-selected' : '') + '" data-synth-glide-auto aria-pressed="' + Boolean(settings.glideAuto) + '">Auto</button>'
    : '<span>' + label + '</span>';
  return '<article class="cat-control' + (index === 30 ? ' has-action' : '') + '">' + head +
    '<div class="cat-dial-area">' + createParameterKnobMarkup(Math.min(1, Math.max(0, progress)), input) + '</div><output>' + display + '</output></article>';
}

function envelopePoints(settings: SynthModuleSettings, first: number): string {
  const values = settings.catPatch;
  const peak = values[first]!;
  const hold = first === 18 ? settings.holdMs / 1000 : 0;
  const decayEnd = peak + hold + values[first + 1]!;
  const sustain = values[first + 2]!;
  const releaseStart = decayEnd + .3;
  const duration = releaseStart + values[first + 3]!;
  return [[0,0],[peak,1],[peak + hold,1],[decayEnd,sustain],[releaseStart,sustain],[duration,0]]
    .map(([time,level]) => (100 * time! / duration).toFixed(3) + ',' + (21 - 20 * level!).toFixed(3)).join(' ');
}

export function updateSynthEnvelopeGraph(container: Element | null, settings: SynthModuleSettings): void {
  container?.querySelectorAll<SVGPolylineElement>('[data-cat-envelope]').forEach(line => {
    line.setAttribute('points', envelopePoints(settings, Number(line.dataset.catEnvelope)));
  });
}

export function createSynthModuleMarkup(value: unknown, _occupied: readonly boolean[] = [], active = 1, _bpm = 120, names: readonly string[] = [], page = 0, presetColors?: unknown): string {
  const settings = readSynthSettings(value);
  const colors = readSynthPresetColors(presetColors);
  const presets = synthFactoryNames.map((name,i) =>
    '<button type="button" class="synth-preset-button ' + (i + 1 === active ? 'is-selected' : '') +
    '" data-synth-preset="' + (i+1) + '" style="' + synthColorStyle(colors[i]!) + '" aria-pressed="' +
    (i+1 === active) + '"><b class="synth-preset-button__number">' + String(i + 1).padStart(2, '0') +
    '</b><span class="synth-preset-button__label">' + escapeText(names[i] || name) + '</span></button>').join('');
  const oscillators = catalog.sections.slice(0, 3);
  const activePage = Number.isInteger(page) && oscillators[page] ? page : 0;
  const navigation = oscillators.map((group, index) =>
    '<button type="button" id="bronze-synth-page-' + index + '" data-synth-page="' + index +
    '" aria-label="' + group.name + '" aria-controls="bronze-synth-section-' + index + '"' +
    (index === activePage ? ' aria-current="page"' : '') + '>' + (group.tab ?? group.name) + '</button>').join('');
  const groups = catalog.sections.map((group, index) => {
    const indices = group.name === 'AMPLIFIER ENV' ? [18, -1, 19, 20, 21] : group.indices;
    const first = group.name === 'AMPLIFIER ENV' ? 18 : group.name === 'FILTER ENV' ? 22 : 0;
    const graph = first ? '<svg class="cat-envelope-graph" viewBox="0 0 100 22" preserveAspectRatio="none" aria-hidden="true"><polyline vector-effect="non-scaling-stroke" data-cat-envelope="' + first + '" points="' + envelopePoints(settings, first) + '"/></svg>' : '';
    const choices = indices.filter(i => catalog.controls[i]?.choices).map(i => parameterCard(settings, i)).join('');
    const parameters = indices.filter(i => !catalog.controls[i]?.choices);
    const knobs = parameters.map(i => parameterCard(settings, i)).join('');
    const controls = graph + choices + `<div class="cat-parameter-space"><div class="cat-parameters" style="--parameter-count:${parameters.length}">${knobs}</div></div>`;
    if (index < oscillators.length) {
      return '<section class="cat-oscillator-panel" id="bronze-synth-section-' + index + '" data-synth-section="' + index +
        '" aria-labelledby="bronze-synth-page-' + index + '"' + (activePage === index ? '' : ' hidden') + '>' + controls + '</section>';
    }
    return '<section class="cat-section" aria-labelledby="bronze-synth-heading-' + index + '"><h3 id="bronze-synth-heading-' +
      index + '">' + group.name + '</h3>' + controls + '</section>';
  });
  return '<section class="synth-editor cat-synth" data-synth-editor><nav class="cat-presets" aria-label="Presets do ' + SYNTH_NAME + '">' +
    presets + '</nav><div class="cat-sections"><div class="cat-section"><nav class="cat-oscillator-tabs" aria-label="Osciladores">' +
    navigation + '</nav>' + groups.slice(0, oscillators.length).join('') + '</div>' + groups.slice(oscillators.length).join('') + '</div></section>';
}

export function selectSynthPage(editor: HTMLElement, page: number): boolean {
  if (!Number.isInteger(page) || !editor.querySelector('[data-synth-section="' + page + '"]')) return false;
  for (const button of editor.querySelectorAll<HTMLButtonElement>('[data-synth-page]')) {
    if (Number(button.dataset.synthPage) === page) button.setAttribute('aria-current', 'page');
    else button.removeAttribute('aria-current');
  }
  for (const section of editor.querySelectorAll<HTMLElement>('[data-synth-section]')) {
    section.hidden = Number(section.dataset.synthSection) !== page;
  }
  return true;
}

export function updateSynthRangeOutput(input: HTMLInputElement): number {
  const key = input.dataset.synthParameter ?? '';
  const c = catalog.controls[indexFor(key)];
  const raw = Number(input.value);
  const minimum = Number(input.min);
  const maximum = Number(input.max);
  const progress = input.dataset.scale === 'log' && minimum > 0
    ? Math.log(Math.max(minimum, raw) / minimum) / Math.log(maximum / minimum)
    : (raw - minimum) / (maximum - minimum);
  const value = c?.unit === 'frequency' ? patchValueAtProgress(key,progress)! : raw / (c?.scale ?? 1);
  const display = formatSynthValue(key,value);
  input.setAttribute('aria-valuetext',display);
  const knob = input.closest<HTMLElement>('.module-envelope-knob');
  knob?.style.setProperty('--knob-progress',String(progress));
  knob?.style.setProperty('--knob-angle',(-135 + progress * 270) + 'deg');
  const output = input.closest('article')?.querySelector('output');
  if (output) output.value = display;
  return value;
}
