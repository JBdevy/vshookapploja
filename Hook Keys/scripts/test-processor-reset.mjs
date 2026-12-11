import assert from 'node:assert/strict';
import { build } from 'esbuild';
import { Window } from 'happy-dom';
import { webcrypto } from 'node:crypto';

const compiled = await build({ entryPoints: ['src/features/player/PlayerScreen.ts'], bundle: true,
  write: false, format: 'iife', globalName: 'HookPlayer', platform: 'browser' });
const window = new Window({ url: 'http://localhost:5173', settings: { enableJavaScriptEvaluation: true } });
Object.defineProperty(window, 'crypto', { value: webcrypto });
window.TextEncoder = TextEncoder;
window.Option = function Option(text = '', value = '') {
  const option = window.document.createElement('option');
  option.textContent = text;
  option.value = value;
  return option;
};
window.__TAURI_INTERNALS__ = {
  invoke: async (command) => {
    if (command === 'initialize' || command === 'audio_output_status') return { ready: true, failed: false };
    if (command === 'list_midi_devices' || command === 'list_audio_output_devices') return [];
    if (command === 'module_meter_levels') return [];
    if (command === 'module_analysis') return [0, 0];
    if (command === 'audio_load') return [0, 0, 0];
    return 1;
  },
  transformCallback: () => 1,
};
window.eval(compiled.outputFiles[0].text);

const root = window.document.createElement('div');
window.document.body.append(root);
const player = new window.HookPlayer.PlayerScreen(root, { email: 'reset-test@example.invalid', name: 'Reset test' },
  async () => {}, { getSoundCatalog: async () => ({ categories: [], sounds: [] }), getCompatibilityVideoUrl: async () => '' },
  { load: async () => null, save() {}, saveNow() {}, persistNow() {}, destroy() {} }, { start() {}, stop() {}, destroy() {} });

player.mount();
await player.nativeBootPromise;
await player.activateLiveMidi();

function openModuleSettings(moduleNumber) {
  root.querySelector(`[data-action="open-module-settings"][data-module="${moduleNumber}"]`).click();
  const modal = root.querySelector('.player-modal--module-settings');
  assert(modal, `módulo ${moduleNumber}: modal Config não abriu`);
  return modal;
}

function goToPage(modal, page) {
  const tab = modal.querySelector(`[data-module-settings-page="${page}"]`);
  assert(tab, `aba ${page} não existe nas páginas do Config`);
  tab.click();
}

openModuleSettings(1);

// Rotary não é uma aba do Config: só existe no editor próprio do Organ
// (módulo 7). As outras seis (incluindo Envelope) são comuns a qualquer
// módulo 1-6.
for (const page of ['envelope', 'eq', 'compressor', 'reverb', 'delay', 'chorus']) {
  const modal = root.querySelector('.player-modal--module-settings');
  assert(modal, `${page}: modal Config sumiu entre as abas`);
  goToPage(modal, page);
  const resetButton = modal.querySelector('.player-modal__actions [data-reset-processor]');
  assert(resetButton, `${page}: botão de Reset não está no rodapé`);
  assert.equal(resetButton.hidden, false, `${page}: Reset deve estar disponível ao abrir o Config`);
  assert.equal(resetButton.dataset.resetProcessor, page, `${page}: data-reset-processor não acompanhou a aba`);
  resetButton.click();
  const confirmation = modal.querySelector('[data-processor-reset-confirmation]');
  assert(confirmation, `${page}: clicar em Reset não abriu a janela de confirmação`);

  // Cancelar precisa mesmo fechar, sem mexer em nada.
  const cancelButton = confirmation.querySelector('[data-processor-reset-choice="cancel"]');
  assert(cancelButton, `${page}: confirmação sem botão de cancelar`);
  cancelButton.click();
  assert(!root.querySelector('[data-processor-reset-confirmation]'),
    `${page}: cancelar não fechou a janela de confirmação`);

  // Reabre e agora confirma de verdade.
  resetButton.click();
  const confirmButton = root.querySelector('[data-processor-reset-confirmation] [data-processor-reset-choice="confirm"]');
  assert(confirmButton, `${page}: confirmação sem botão de confirmar`);
  confirmButton.click();
  assert(!root.querySelector('[data-processor-reset-confirmation]'),
    `${page}: confirmar não fechou a janela de confirmação`);
}

const module = player.getActivePresetState().modules[0];
const nativeHandle = window.__TAURI_INTERNALS__;
delete window.__TAURI_INTERNALS__; // no device SF2 file is needed for this UI/state test

const librarySounds = (name) => player.soundCatalog.categories.find(category => category.name === name).sounds;
const librarySound = (name) => librarySounds(name)[0];
const freshSettings = player.getActivePresetState().modules[1].settings;
const choose = async (sound) => {
  player.installedFixedSoundIds.add(sound.id);
  module.category = sound.category; // The browser shows this category before choosing the sound.
  await player.selectFixedSound(1, sound.id);
};
const settingsOf = () => ({
  releaseMs: module.settings.releaseMs,
  filterVelocityEnabled: module.settings.filterVelocityEnabled,
  cutoffHz: module.settings.filterVelocityCutoffHz,
  noSens: module.settings.noVelocitySensitivity,
  mod: module.settings.modulationMode,
  rate: module.settings.modulationRateHz,
  glideMode: module.settings.glideMode,
  glideMs: module.settings.glideMs,
});
const piano = { releaseMs: 300, filterVelocityEnabled: true, cutoffHz: 300, noSens: false,
  mod: 'user', rate: 6.85, glideMode: 'auto', glideMs: 0 };
const keyboard = { ...piano, releaseMs: 140 };
const strings = { ...keyboard, filterVelocityEnabled: false };
const lead = { ...strings, releaseMs: 50, noSens: true, mod: 'lfo', rate: 7.05, glideMs: 8 };
const accordeon = { ...lead, noSens: false, mod: 'tremolo', glideMs: 0 };
const brass = { ...accordeon, releaseMs: 100, noSens: true, mod: 'user' };
const mallets = { ...brass, noSens: false };
for (const [name, expected] of [
  ['Grand Piano', piano], ['Upright', piano], ['Eletric', { ...piano, releaseMs: 190, cutoffHz: 1_100 }], ['GM', piano], ['Lite', piano], ['Keyboard', keyboard],
  ['Organ', { ...strings, cutoffHz: 100, noSens: true }],
  ...['Strings', 'Guitar', 'Bass'].map(name => [name, strings]),
  // Synth: Release 1,9 s.
  ['Synth', { ...strings, releaseMs: 1900 }],
  // Synth Pad: Release 3 s, Cutoff 475 Hz, Gain 0 dB e No Sens ligado.
  ['Synth Pad', { ...strings, releaseMs: 3000, noSens: true }],
  ['Lead', lead], ['Acordeon', accordeon], ['Arpeggiator', mallets], ['Mallets', mallets], ['Brass', brass],
]) {
  module.timbreId = null;
  module.settings = structuredClone(freshSettings);
  module.volumeDb = -9;
  module.settings.outputRoute = 'mono:1';
  await choose(librarySound(name));
  assert.deepEqual(settingsOf(), expected, `primeiro timbre da categoria ${name}`);
  assert.equal(module.volumeDb, -9);
  assert.equal(module.settings.outputRoute, 'mono:1');
  if (name === 'Synth Pad') {
    assert.equal(module.settings.cutoffHz, 475);
    assert.equal(module.settings.gainDb, 0);
  }
  if (name === 'Eletric') {
    const verify = () => {
      assert.equal(module.settings.releaseMs, 190);
      assert.equal(module.settings.filterVelocityCutoffHz, 1_100);
      assert.equal(module.settings.filterVelocityCurve.mode, 'middle');
      assert.deepEqual(Array.from(module.settings.filterVelocityCurve.points), [0, 32, 64, 96, 127]);
    };
    verify();
    module.settings.releaseMs = 620;
    module.settings.filterVelocityCurve.mode = 'soft';
    player.confirmModuleReset(1);
    verify();
    player.closeModal();
    module.settings.outputRoute = 'mono:1';
  }
  if (expected === brass || expected === mallets) {
    assert.equal(module.settings.reverb.enabled, true, name);
    assert.equal(module.settings.reverbSpace, 'room2', name);
    assert.equal(module.settings.reverbSpaces.room2.mix, 9, name);
  }
}

const reverbSettings = () => {
  const room = module.settings.reverbSpace;
  return { enabled: module.settings.reverb.enabled, room, mix: module.settings.reverbSpaces[room].mix };
};
const brassReverb = { enabled: true, room: 'room2', mix: 9 };
assert.deepEqual(reverbSettings(), brassReverb, 'Brass abre com Room 2 ligado a 9%');
const brassModal = openModuleSettings(1);
goToPage(brassModal, 'reverb');
brassModal.querySelector('[data-module-reverb-space="hall1"]').click();
assert.deepEqual(reverbSettings(), { ...brassReverb, room: 'hall1' }, 'mudar a sala preserva o Mix');
brassModal.querySelector('[data-module-effect-power="reverb"]').click();
brassModal.querySelector('[data-reset-processor="reverb"]').click();
brassModal.querySelector('[data-processor-reset-choice="confirm"]').click();
assert.deepEqual(reverbSettings(), brassReverb, 'Reset do Reverb recupera Room 2, Mix e estado ON');

module.settings.eqEnabled = true;
await choose(librarySound('Lead'));
assert.deepEqual(settingsOf(), lead, 'selecionar Lead a partir de Brass aplica o padrão da nova categoria');
assert.equal(module.settings.eqEnabled, false);
assert.equal(module.settings.reverb.enabled, false);
assert.equal(module.settings.outputRoute, 'mono:1');

module.settings.releaseMs = 780;
module.settings.noVelocitySensitivity = false;
await choose(librarySounds('Lead')[1]);
assert.deepEqual(settingsOf(), { ...lead, releaseMs: 780, noSens: false },
  'a troca entre timbres da mesma categoria preserva os ajustes');
const leadModal = openModuleSettings(1);
goToPage(leadModal, 'envelope');
leadModal.querySelector('[data-reset-processor="envelope"]').click();
leadModal.querySelector('[data-processor-reset-choice="confirm"]').click();
assert.deepEqual(settingsOf(), lead, 'Reset recupera o padrão de Lead do timbre selecionado');
assert.equal(module.settings.gainDb, 6);
assert.equal(module.volumeDb, -9);
assert.equal(module.settings.outputRoute, 'mono:1');

await choose(librarySound('GM'));
assert.deepEqual(settingsOf(), piano, 'escolher GM em um módulo com Lead aplica o padrão de Grand Piano');
module.settings.releaseMs = 420;
player.confirmModuleReset(1);
assert.deepEqual(settingsOf(), piano, 'Reset de GM recupera o mesmo padrão de Grand Piano');
assert.equal(module.settings.gainDb, 6);

const expectDrumFactory = (name) => {
  const settings = module.settings;
  assert.equal(settings.releaseMs, 25_000, name);
  assert.equal(settings.filterVelocityEnabled, false, name);
  assert.equal(settings.noVelocitySensitivity, false, name);
  assert.equal(settings.eqEnabled, false, name);
  for (const effect of ['arpeggiator', 'chorus', 'compressor', 'cutoffEnvelope', 'delay', 'lofi', 'rotary', 'tranceGate']) {
    assert.equal(settings[effect].enabled, false, `${name} · ${effect}`);
  }
  assert.deepEqual(reverbSettings(), { ...brassReverb }, name);
  assert.equal(settings.drumZeroReleaseNotes, undefined, 'as notas com release especial são lidas do kit selecionado');
};
for (const kit of librarySounds('Drum')) {
  await choose(librarySound('Grand Piano'));
  module.settings.attackMs = 111;
  await choose(kit);
  expectDrumFactory(kit.name);
  assert.equal(module.settings.attackMs, 0, kit.name);
}
module.settings.releaseMs = 550;
module.settings.reverbSpaces.room2.mix = 27;
await choose(librarySound('Drum'));
assert.equal(module.settings.releaseMs, 550, 'trocar de kit dentro de Drum mantém o Release editado');
assert.equal(reverbSettings().mix, 27, 'trocar de kit dentro de Drum mantém o Mix editado');
player.confirmProcessorReset(1, 'envelope');
player.confirmProcessorReset(1, 'reverb');
expectDrumFactory('Reset das páginas de Drum');

// Recalling saved presets is independent of library selection.
player.closeModal();
const savedPreset = player.getActivePresetState();
module.settings.releaseMs = 614;
const bank = player.bankStates.get(player.activeBank);
const originalPreset = bank.selectedPreset;
const otherPreset = originalPreset === 1 ? 2 : 1;
const presetButton = (index) => root.querySelector(`[data-action="select-preset"][data-preset="${index}"]`);
presetButton(otherPreset).click();
const otherModule = player.getActivePresetState().modules[0];
const pianoSound = librarySound('Grand Piano');
otherModule.timbreId = `fixed:${pianoSound.id}`;
otherModule.category = pianoSound.category;
otherModule.settings.releaseMs = 921;
presetButton(originalPreset).click();
assert.equal(player.getActivePresetState(), savedPreset);
assert.equal(player.getActivePresetState().modules[0].settings.releaseMs, 614);
presetButton(otherPreset).click();
assert.equal(player.getActivePresetState().modules[0].settings.releaseMs, 921);

window.__TAURI_INTERNALS__ = nativeHandle;
console.log('PROCESSOR_RESET_OK: padrões por categoria, Reset, ajustes dentro da categoria e presets salvos');
player.destroy();
await window.happyDOM.abort();
