import assert from 'node:assert/strict';
import { build } from 'esbuild';
import { Window } from 'happy-dom';

// 1. The file itself: roundtrip, user SF2 inside, no MIDI input, kinds checked.
const transferBundle = await build({ entryPoints: ['src/features/account/PresetTransfer.ts'], bundle: true,
  write: false, format: 'esm', platform: 'neutral', mainFields: ['module', 'main'] });
const transfer = await import('data:text/javascript;base64,' + Buffer.from(transferBundle.outputFiles[0].text).toString('base64'));

const sf2 = new Blob([new Uint8Array([82, 73, 70, 70, 1, 2, 3, 4])]);
const library = {
  listUser: async () => [{ id: 'abc', fileName: 'Meu Piano.sf2' }],
  getUserFile: async id => id === 'abc' ? sf2 : null,
};
const moduleRow = (timbreId, extra = {}) => ({ timbreId, timbreName: 'x', midiInputId: 'teclado-casa', enabled: true,
  volumeDb: -3, settings: { attackMs: 12 }, ...extra });
const emptyModules = () => Array.from({ length: 8 }, () => moduleRow(null));
const preset = { name: 'Culto', colorIndex: 3, modules: [moduleRow('user:abc'), ...emptyModules().slice(1)] };
const slot = transfer.transferSlot(preset);
assert.equal(slot.modules[0].midiInputId, null, 'a entrada MIDI não vai no arquivo');
assert.equal(preset.modules[0].midiInputId, 'teclado-casa', 'o preset original não muda');
const zip = await transfer.writePresetTransfer('preset', [slot], null, library);
const read = await transfer.readPresetTransfer(zip);
assert.equal(read.kind, 'preset');
assert.equal(read.presets[0].name, 'Culto');
assert.equal(read.presets[0].modules[0].settings.attackMs, 12, 'leva toda a configuração');
assert.deepEqual([...read.assets.keys()], ['user:abc'], 'o SF2 do usuário vai junto');
const extracted = await read.extract('user:abc');
assert.equal(extracted.name, 'Meu Piano.sf2');
assert.equal(extracted.size, sf2.size);
await read.close();
assert.equal(transfer.presetTransferFileName('preset', 'A/B: C'), 'Preset A B C.zip');
await assert.rejects(transfer.writePresetTransfer('bank', [slot], null, library), /inválido/, 'banco precisa dos 16 presets');
await assert.rejects(transfer.writePresetTransfer('preset', [transfer.transferSlot({ ...preset,
  modules: [moduleRow('user:sumiu'), ...emptyModules().slice(1)] })], null, library), /não está mais/);
const bankZip = await transfer.writePresetTransfer('bank', Array.from({ length: 16 }, () => slot),
  { name: 'Domingo', faderMode: 'bank2', masterVolumes: [0, 0, 0, 0, 0, 0, 0, 0] }, library);
const bank = await transfer.readPresetTransfer(bankZip);
assert.equal(bank.kind, 'bank');
assert.equal(bank.presets.length, 16);
assert.deepEqual(bank.bank, { name: 'Domingo', faderMode: 'bank2', masterVolumes: [0, 0, 0, 0, 0, 0, 0, 0] });
assert.equal(bank.assets.size, 1, 'o mesmo SF2 entra uma vez só');
await bank.close();

// 2. In the player: the menus, the refusal when the timbre is locked, and a real import.
const bundle = await build({ entryPoints: ['src/features/player/PlayerScreen.ts'], bundle: true,
  write: false, format: 'iife', globalName: 'HookPlayer', platform: 'browser' });
const window = new Window({ url: 'http://localhost', settings: {
  enableJavaScriptEvaluation: true, suppressInsecureJavaScriptEnvironmentWarning: true,
} });
window.TextEncoder = TextEncoder;
// zip.js runs on the platform streams, as it does in the WebView.
Object.assign(window, { TextDecoder, ReadableStream, WritableStream, TransformStream,
  CompressionStream, DecompressionStream, Response });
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
const doc = window.document;
const added = [];
try {
  player.mount();
  await player.nativeBootPromise;
  player.desktopRuntime = true;
  player.soundLibrary = {
    ...player.soundLibrary,
    listInstalledFixedIds: async () => new Set(),
    listUser: async () => added.map(id => ({ id, fileName: 'Meu Piano.sf2' })),
    addUser: async (name, file, id) => { added.push(id); return { id, fileName: file.name }; },
    getUserFile: async () => sf2,
  };
  const presetButton = root.querySelector('.player-preset-button[data-preset="2"]');
  player.onRootContextMenu({ target: presetButton, preventDefault() {} });
  assert.equal(player.currentModalKind, 'preset-name');
  assert(doc.querySelector('[data-modal-action="export-preset-file"]'), 'menu do preset tem Export preset');
  assert(doc.querySelector('[data-modal-action="import-preset-file"]'), 'menu do preset tem Import preset');

  // happy-dom's Blob cannot feed zip.js; the real WebView File can, as Node's does.
  const fileOf = blob => new File([blob], 'Preset.zip', { type: 'application/zip' });
  // A catalog timbre that is not unlocked: the preset is not loaded and the reason is shown.
  const lockedZip = await transfer.writePresetTransfer('preset', [transfer.transferSlot({ name: 'Bloqueado', colorIndex: 1,
    modules: [moduleRow('fixed:grand-piano-x'), ...emptyModules().slice(1)] })], null, library);
  const before = JSON.stringify(player.bankStates.get(player.activeBank).presets[1]);
  let asked = 0;
  window.confirm = () => { asked += 1; return true; };
  await player.importPresetTransfer(player.modal, 'preset', player.activeBank, 2, fileOf(lockedZip));
  assert.equal(asked, 0, 'nem pergunta: o preset bloqueado não entra');
  assert.match(doc.querySelector('[data-preset-transfer-message]').textContent, /não foi carregado: precisa da biblioteca desbloqueada/);
  assert.equal(JSON.stringify(player.bankStates.get(player.activeBank).presets[1]), before, 'o preset do lugar continua igual');

  // A bank file in the preset menu is refused.
  await player.importPresetTransfer(player.modal, 'preset', player.activeBank, 2, fileOf(bankZip));
  assert.match(doc.querySelector('[data-preset-transfer-message]').textContent, /arquivo é de um banco/);

  // A preset with a user SF2: the SF2 comes out of the file and the preset replaces the slot.
  player.ccMappings.set(`module-bank:${player.activeBank}:2:1`, 21);
  await player.importPresetTransfer(player.modal, 'preset', player.activeBank, 2, fileOf(zip));
  assert.equal(asked, 1, 'pede confirmação antes de substituir');
  assert.deepEqual(added, ['abc'], 'o SF2 do usuário foi guardado com o mesmo id');
  const imported = player.bankStates.get(player.activeBank).presets[1];
  assert.equal(imported.name, 'Culto');
  assert.equal(imported.modules[0].timbreId, 'user:abc');
  assert.equal(imported.modules[0].settings.attackMs, 12);
  assert.equal(imported.modules[0].midiInputId, null);
  assert.equal(player.ccMappings.get(`module-bank:${player.activeBank}:2:1`), 21, 'os mapeamentos do lugar continuam');
  assert.equal(player.currentModalKind, 'preset-name', 'o menu reabre com o preset importado');
  assert.match(doc.querySelector('[data-preset-transfer-message]').textContent, /importado/);

  // Bank menu: Exportar/Importar banco, with the same rules per preset.
  const bankButton = root.querySelector('[data-action="show-bank"][data-bank="B"]');
  player.onRootContextMenu({ target: bankButton, preventDefault() {} });
  assert.equal(player.currentModalKind, 'bank-name');
  assert(doc.querySelector('[data-modal-action="export-preset-file"]'), 'menu do banco tem Exportar banco');
  const mixed = Array.from({ length: 16 }, (_, i) => transfer.transferSlot({ name: `P${i + 1}`, colorIndex: 0,
    modules: [moduleRow(i === 4 ? 'fixed:grand-piano-x' : 'user:abc'), ...emptyModules().slice(1)] }));
  const mixedZip = await transfer.writePresetTransfer('bank', mixed,
    { name: 'Domingo', faderMode: 'remap2', masterVolumes: [-1, -2, -3, -4, -5, -6, -7, -8] }, library);
  const keptFifth = JSON.stringify(player.bankStates.get('B').presets[4]);
  await player.importPresetTransfer(player.modal, 'bank', 'B', null, fileOf(mixedZip));
  const bankB = player.bankStates.get('B');
  assert.equal(bankB.name, 'Domingo');
  assert.equal(bankB.faderMode, 'bank2', 'o Remap antigo abre como Remap');
  assert.deepEqual(Array.from(bankB.masterVolumes), [-1, -2, -3, -4, -5, -6, -7, -8]);
  assert.equal(bankB.presets[0].name, 'P1');
  assert.equal(JSON.stringify(bankB.presets[4]), keptFifth, 'o preset com timbre bloqueado não entra');
  assert.match(doc.querySelector('[data-preset-transfer-message]').textContent, /Não foram carregados \(1\): 05 P5 \(precisa da biblioteca desbloqueada/);
  console.log('PRESET_TRANSFER_OK: ZIP with user SF2 and no mappings, locked timbres refused with the reason, preset and bank import');
} finally {
  player.destroy();
  await window.happyDOM.abort();
  await window.close();
}
