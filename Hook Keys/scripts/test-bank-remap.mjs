import assert from 'node:assert/strict';
import { build } from 'esbuild';
import { Window } from 'happy-dom';

const bundle = await build({ entryPoints: ['src/features/player/PlayerScreen.ts'], bundle: true,
  write: false, format: 'iife', globalName: 'HookPlayer', platform: 'browser' });
const window = new Window({ url: 'http://localhost', settings: {
  enableJavaScriptEvaluation: true, suppressInsecureJavaScriptEnvironmentWarning: true,
} });
window.TextEncoder = TextEncoder;
window.Option = function (text = '', value = '') {
  const option = window.document.createElement('option');
  return Object.assign(option, { textContent: text, value });
};
window.eval(bundle.outputFiles[0].text);
const root = window.document.createElement('div');
window.document.body.append(root);
const player = new window.HookPlayer.PlayerScreen(root, { email: 'test@example.invalid' }, async () => {},
  { getSoundCatalog: async () => ({ categories: [], sounds: [] }) },
  { load: async () => null, save() {}, saveNow() {}, persistNow() {}, destroy() {} },
  { start() {}, stop() {}, destroy() {} });
const bankButton = () => root.querySelector('[data-action="show-bank"][data-bank="A"]');
const select = number => root.querySelector('.player-preset-button[data-preset="' + number + '"]').click();
function mode(key) {
  player.openBankNameEditor('A', bankButton());
  window.document.querySelector('[data-modal-action="open-bank-advanced"]').click();
  assert.deepEqual([...window.document.querySelectorAll('[data-bank-fader-mode]')].map(b => b.textContent.trim()),
    ['Default', 'Master', 'Remap']);
  window.document.querySelector('[data-bank-fader-mode="' + key + '"]').click();
  player.closeModal();
}
const send = (cc, value) => player.handleMidiControlChange({ controller: cc, value, channel: 1, inputId: 'keyboard' });
function learn(cc) {
  player.openCcLearn({ kind: 'module-volume', moduleNumber: 1 }, root.querySelector('[data-module-fader="1"] .player-module__fader-rail'));
  send(cc, 110);
  window.document.querySelector('[data-modal-action="confirm-cc-learn"]').click();
}
const fader = n => player.faders.get(n);
const levels = () => Array.from(player.faders.values(), f => f.getValueDb());
try {
  player.mount();
  await player.nativeBootPromise;
  await player.activateLiveMidi();
  select(1);
  mode('bank2');
  fader(1).setValueDb(-14, true);
  fader(2).setValueDb(-9, true);
  learn(71);
  select(2);
  fader(1).setValueDb(-4, true);
  fader(2).setValueDb(-17, true);
  learn(72);
  select(1);
  assert.equal(fader(1).getValueDb(), -14);
  assert.equal(fader(2).getValueDb(), -9);
  send(72, 65);
  assert.deepEqual(levels().slice(0, 2), [-14, -9], 'inactive preset mapping ignored');
  send(71, 90);
  assert.notEqual(fader(1).getValueDb(), -14, 'current preset mapping moves its fader');
  // No Remap, ON/OFF, SOLO e tudo de Settings também ganham Learn por preset.
  const attack = { kind: 'module-control', moduleNumber: 1, control: 'attackMs', label: 'Attack' };
  assert.equal(player.ccMappingKeyForTarget(attack), 'remap:A:1:module-control:1:attackMs');
  assert.equal(player.ccMappingKeyForTarget({ kind: 'tap-tempo' }), 'metronome:tap', 'Tap stays global');
  player.openCcLearn({ kind: 'module-power', moduleNumber: 2 }, root);
  send(73, 127);
  window.document.querySelector('[data-modal-action="confirm-cc-learn"]').click();
  assert.equal(player.ccMappings.get('remap:A:1:power:2'), 73, 'ON/OFF learned only for preset 1');
  assert.equal(player.ccMappings.has('power:2'), false);
  assert.equal(player.activeCcTargetKey('remap:A:1:power:2'), 'power:2');
  assert.equal(player.activeCcTargetKey('remap:A:2:power:2'), null, 'another preset mapping is idle');
  assert.equal(player.activeCcTargetKey('module-control:1:attackMs'), null, 'global Settings mapping idle in Remap');
  assert.equal(player.activeCcTargetKey('metronome:tap'), 'metronome:tap');
  const moved = levels();
  const saved = JSON.parse(JSON.stringify(player.createSavedPlayerState()));
  saved.ccMappings['pad:A:C'] = 48;
  saved.ccMappings['octave:1:up'] = 48;
  saved.appleMidi = { controls: { transport: { controller: 79 } } };
  saved.appleSettings = { selectedModule: 3 };
  mode('default');
  player.applySavedPlayerState(saved);
  player.restoreActivePresetState();
  player.updateVisibleView();
  assert.deepEqual(levels(), moved);
  const reopened = player.createSavedPlayerState();
  assert.equal(reopened.ccMappings['pad:A:C'], 48);
  assert.equal(reopened.ccMappings['octave:1:up'], 48);
  assert.deepEqual(reopened.appleSettings, saved.appleSettings);
  assert.deepEqual(reopened.appleMidi, saved.appleMidi);
  assert.equal(bankButton().dataset.bankModeLabel, 'Remap');
  assert.equal(reopened.ccMappings['remap:A:1:power:2'], 73, 'per-preset Settings mapping is saved');
  select(2);
  assert.deepEqual(levels().slice(0, 2), [-4, -17]);
  assert.equal(player.activeCcTargetKey('remap:A:1:power:2'), null);
  const copied = player.copyFaderMappings('A', 1);
  player.pasteFaderMappings('A', 3, copied);
  assert.equal(player.ccMappings.get('remap:A:3:power:2'), 73, 'copy/paste of a preset carries its Settings mappings');
  const legacy = JSON.parse(JSON.stringify(saved));
  legacy.banks.A.faderMode = 'remap2';
  mode('default');
  player.applySavedPlayerState(legacy);
  player.updateVisibleView();
  assert.equal(bankButton().dataset.bankModeLabel, 'Remap', 'a saved Remap 2 bank opens as Remap');
  assert.equal(player.createSavedPlayerState().banks.A.faderMode, 'bank2');
  // Presets e bancos aprendem Program Change e trocam por ele (não por CC).
  const program = (number) => player.receiveProgramChange({ channel: 1, inputId: 'keyboard', program: number });
  player.openCcLearn({ kind: 'bank', bank: 'B' }, root);
  program(4);
  window.document.querySelector('[data-modal-action="confirm-cc-learn"]').click();
  assert.equal(player.ccMappings.get('bank:B'), 4);
  assert.equal(player.ccMappingOptions.get('bank:B').program, true);
  assert.equal(player.ccMappingLabel({ kind: 'bank', bank: 'B' }), 'PC 5 · CH 1');
  player.showBank('A');
  send(4, 127);
  assert.equal(player.activeBank, 'A', 'a CC with the program number does not switch banks');
  program(4);
  assert.equal(player.activeBank, 'B', 'Program Change 5 opens bank B');
  player.openCcLearn({ kind: 'preset', presetNumber: 3 }, root);
  program(9);
  window.document.querySelector('[data-modal-action="confirm-cc-learn"]').click();
  select(1);
  program(9);
  assert.equal(player.bankStates.get(player.activeBank).selectedPreset, 3, 'Program Change 10 opens preset 3');
  const savedPrograms = JSON.parse(JSON.stringify(player.createSavedPlayerState()));
  assert.equal(savedPrograms.ccMappingOptions['bank:B'].program, true, 'the Program Change flag is saved');
  console.log('BANK_REMAP_OK: one Remap mode, per-preset CC (faders and Settings) and levels, legacy Remap 2, Program Change for presets and banks');
} finally {
  player.destroy();
  await window.happyDOM.abort();
  await window.close();
}
