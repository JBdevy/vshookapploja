import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import {
  VOCODER_EFFECT_RANGES, VOCODER_PARAMETERS, VOCODER_TIMBRES, applyVocoderTimbre, formatVocoderValue, hasVocoder,
  readModuleVocoderSettings, resetVocoder, vocoderAcceptsSound, vocoderLibrarySections,
} from '../src/features/player/Vocoder.ts';

const read = (path) => readFileSync(new URL(path, import.meta.url), 'utf8');
const swift = read('../ios/App/App/BronzeNativeSession.swift');

test('os timbres prontos são iguais aos do Swift', () => {
  const pattern = /name: "([^"]+)", carrier: (\d+), bands: (\d+), formant: (-?[\d.]+), attack: ([\d.]+), release: ([\d.]+), consonants: ([\d.]+), ensemble: ([\d.]+)/g;
  const native = [...swift.matchAll(pattern)].map(([, name, ...values]) => [name, ...values.map(Number)]);
  assert.deepEqual(VOCODER_TIMBRES.map(({ name, carrier, bands, formant, attack, release, consonants, ensemble }) =>
    [name, carrier, bands, formant, attack, release, consonants, ensemble]), native);
});

test('knobs com os mesmos limites, valores iniciais e ordem do Swift', () => {
  const native = [...swift.matchAll(/case \.(\w+): return \.init\("([^"]+)", ([\w.-]+), ([\d.]+), (-?[\d.]+), \.\w+\)/g)]
    .filter(([, key]) => key in readModuleVocoderSettings({}))
    .map(([, key, label, min, max, initial]) => [key, label, min === 'BronzeVocoder.gateOff' ? -80 : Number(min), Number(max), Number(initial)]);
  assert.deepEqual(VOCODER_PARAMETERS.map(({ key, label, min, max, initial }) => [key, label, min, max, initial]), native);
  assert.deepEqual(VOCODER_EFFECT_RANGES['vocoder:gate'], [-80, 0]);
});

test('ajustes estranhos voltam a valores válidos e os bons são mantidos', () => {
  const clean = readModuleVocoderSettings({ carrier: 99, bands: 7, voice: 400, mix: 'x', isolate: 1, release: NaN });
  assert.equal(clean.carrier, 4); assert.equal(clean.bands, 16); assert.equal(clean.voice, 24);
  assert.equal(clean.mix, 1); assert.equal(clean.isolate, false); assert.equal(clean.release, 28);
  assert.equal(readModuleVocoderSettings({ carrier: 2 }).carrier, 4, 'sem o som do Synth guardado, toca o Clássico');
  const synth = { catPatch: [1, 2], holdMs: 3, oscillatorsOff: [true, false, false] };
  const saved = readModuleVocoderSettings({ carrier: 2, synthPreset: 6, synth, isolate: true, gate: -80 });
  assert.deepEqual(readModuleVocoderSettings(JSON.parse(JSON.stringify(saved))), saved, 'preset e backup não mudam nada');
});

test('timbre pronto preserva Voz, Gate, Mix e Isolador; Reset preserva o timbre da biblioteca', () => {
  const settings = readModuleVocoderSettings({ voice: 5, gate: -40, mix: 0.5, isolate: true });
  applyVocoderTimbre(settings, VOCODER_TIMBRES.find(({ name }) => name === 'Grave'));
  assert.deepEqual([settings.carrier, settings.formant, settings.voice, settings.gate, settings.mix, settings.isolate], [10, -4, 5, -40, 0.5, true]);
  assert(!('name' in settings));
  assert.equal(resetVocoder({ ...settings, carrier: 3 }).carrier, 3);
  assert.equal(resetVocoder(settings).carrier, 4);
});

test('textos dos knobs', () => {
  assert.equal(formatVocoderValue('gate', -80), 'OFF'); assert.equal(formatVocoderValue('gate', -52), '-52.0 dB');
  assert.equal(formatVocoderValue('formant', 3), '+3.0 st'); assert.equal(formatVocoderValue('formant', -4), '-4.0 st');
  assert.equal(formatVocoderValue('release', 1000), '1.0 s'); assert.equal(formatVocoderValue('mix', 0.5), '50%');
});

test('a aba Biblioteca só tem Synth, Synth Pad e Lead', () => {
  const category = (id, name) => ({ id, name, color: '#fff', sounds: [{ id: `${id}-1`, category: id, name: id }] });
  const categories = [category('a', 'Grand Piano'), category('b', 'Lead'), category('c', 'Synth'), category('d', 'Synth Pad'), category('e', 'Synth Bass')];
  assert.deepEqual(vocoderLibrarySections(categories).map(({ name }) => name), ['Synth', 'Synth Pad', 'Lead']);
  assert(vocoderAcceptsSound(categories, 'b-1')); assert(!vocoderAcceptsSound(categories, 'e-1')); assert(!vocoderAcceptsSound(categories, null));
});

test('o player liga o Vocoder no motor sem timbre e nunca cria ajustes pelo MIDI', () => {
  const player = read('../src/features/player/PlayerScreen.ts');
  assert.match(player, /isTimbreModuleNumber\(moduleIndex \+ 1\) && hasVocoder\(moduleState\.settings\)/);
  assert.match(player, /if \(effectKind === 'vocoder' && !hasVocoder\(moduleState\.settings\)\) return;/);
  assert.equal(hasVocoder({}), false); assert.equal(hasVocoder({ vocoder: {} }), true);
});
