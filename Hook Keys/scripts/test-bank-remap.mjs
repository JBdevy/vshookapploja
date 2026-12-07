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
    ['Default', 'Master', 'Remap 1', 'Remap 2']);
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
  mode('remap2');
  const before = levels();
  select(2);
  assert.deepEqual(levels(), before, 'all volumes stay where they were');
  send(71, 1);
  assert.deepEqual(levels(), before, 'inactive preset mapping ignored');
  send(72, 65);
  assert.notEqual(fader(1).getValueDb(), before[0], 'current preset mapping moves the shared fader');
  const after = levels();
  select(1);
  assert.deepEqual(levels(), after);
  send(72, 0);
  assert.deepEqual(levels(), after);
  send(71, 90);
  assert.notEqual(fader(1).getValueDb(), after[0]);
  const shared = levels();
  const saved = JSON.parse(JSON.stringify(player.createSavedPlayerState()));
  saved.ccMappings['pad:A:C'] = 48;
  saved.ccMappings['octave:1:up'] = 48;
  saved.appleMidi = { controls: { transport: { controller: 79 } } };
  saved.appleSettings = { selectedModule: 3 };
  mode('default');
  player.applySavedPlayerState(saved);
  player.restoreActivePresetState();
  player.updateVisibleView();
  assert.deepEqual(levels(), shared);
  const reopened = player.createSavedPlayerState();
  assert.equal(reopened.ccMappings['pad:A:C'], 48);
  assert.equal(reopened.ccMappings['octave:1:up'], 48);
  assert.deepEqual(reopened.appleSettings, saved.appleSettings);
  assert.deepEqual(reopened.appleMidi, saved.appleMidi);
  assert.equal(bankButton().dataset.bankModeLabel, 'Remap 2');
  mode('master');
  mode('remap2');
  assert.deepEqual(levels(), shared);
  mode('bank2');
  assert.deepEqual(levels().slice(0, 2), [-14, -9]);
  select(2);
  assert.deepEqual(levels().slice(0, 2), [-4, -17]);
  assert.equal(bankButton().dataset.bankModeLabel, 'Remap 1');
  console.log('BANK_REMAP_OK: shared faders, per-preset CC, saved levels and legacy Bank');
} finally {
  player.destroy();
  await window.happyDOM.abort();
  await window.close();
}
