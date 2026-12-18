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
const doc = window.document;
const settingsButton = n => root.querySelector(`[data-action="open-module-settings"][data-module="${n}"]`);
const module = n => player.getActivePresetState().modules[n - 1];
try {
  player.mount();
  await player.nativeBootPromise;
  player.desktopRuntime = true; // right click as on a computer

  // Right click on Settings opens the favorite confirmation, not the copy mode.
  player.onRootContextMenu({ target: settingsButton(2), preventDefault() {} });
  assert.equal(player.currentModalKind, 'module-favorite-save');
  assert.equal(player.moduleConfigCopySource, null);
  assert(doc.querySelector('[data-modal-action="save-module-favorite"]').disabled, 'no timbre, nothing to save');
  player.closeModal();

  Object.assign(module(2), { timbreId: 'fixed:piano', timbreName: 'Grand Piano', timbreColor: null,
    octaveShift: 1, enabled: true, volumeDb: -6 });
  module(2).settings.reverb = { mix: 33 };
  player.onRootContextMenu({ target: settingsButton(2), preventDefault() {} });
  // O favorito pede um nome: o campo nasce com o nome original do timbre.
  assert.equal(doc.querySelector('[data-module-favorite-name-input]')?.value, 'Grand Piano', 'o nome vem preenchido com o timbre');
  assert.equal(doc.querySelector('[data-module-favorite-label]').textContent, '001 - Grand Piano');
  doc.querySelector('[data-modal-action="save-module-favorite"]').click();
  assert.equal(player.currentModalKind, null);
  assert.deepEqual(Array.from(player.moduleFavorites, f => f.name), ['Grand Piano']);

  // The second one saved is 002, in saving order.
  Object.assign(module(3), { timbreId: 'fixed:rhodes', timbreName: 'Rhodes', timbreColor: null, enabled: true });
  player.onRootContextMenu({ target: settingsButton(3), preventDefault() {} });
  assert.equal(doc.querySelector('[data-module-favorite-label]').textContent, '002 - Rhodes');
  // Um nome digitado substitui o original.
  doc.querySelector('[data-module-favorite-name-input]').value = 'Rhodes Ballad';
  doc.querySelector('[data-modal-action="save-module-favorite"]').click();
  assert.deepEqual(Array.from(player.moduleFavorites, f => f.name), ['Grand Piano', 'Rhodes Ballad']);

  // "Copiar ajustes" keeps the old copy mode reachable.
  player.onRootContextMenu({ target: settingsButton(2), preventDefault() {} });
  doc.querySelector('[data-modal-action="favorite-copy-settings"]').click();
  assert.equal(player.moduleConfigCopySource, 2);
  player.cancelModuleConfigCopy();

  // Choosing the favorite on another module brings the timbre and settings, not the volume or ON/OFF.
  Object.assign(module(4), { enabled: false, volumeDb: -20, octaveShift: 0 });
  player.openModal('sound-selection', 4, root.querySelector('[data-module="4"]'));
  const favorites = doc.querySelector('[data-sound-category="favorites"]');
  assert(favorites, 'Favorites aparece na biblioteca');
  const categoryOrder = [...doc.querySelectorAll('.sound-browser__categories [data-sound-category]')].map(b => b.textContent.trim());
  assert.deepEqual(categoryOrder.slice(0, 2), ['User', 'Favorites'], 'Favorites fica abaixo de User');
  favorites.click();
  const favoriteButtons = [...doc.querySelectorAll('[data-module-favorite-id]')];
  assert.deepEqual(favoriteButtons.map(b => b.querySelector('span').textContent), ['001 - Grand Piano', '002 - Rhodes Ballad']);
  const favoriteButton = favoriteButtons[0];
  favoriteButton.click();
  assert.equal(module(4).timbreId, 'fixed:piano');
  assert.equal(module(4).octaveShift, 1);
  assert.equal(module(4).settings.reverb.mix, 33);
  assert.equal(module(4).enabled, false);
  assert.equal(module(4).volumeDb, -20);

  // Favorites survive saving and reopening, and can be removed.
  const saved = JSON.parse(JSON.stringify(player.createSavedPlayerState()));
  player.moduleFavorites = [];
  player.applySavedPlayerState(saved);
  assert.deepEqual(Array.from(player.moduleFavorites, f => f.name), ['Grand Piano', 'Rhodes Ballad']);
  assert.equal(player.moduleFavorites[0].module.timbreId, 'fixed:piano');
  player.openModal('sound-selection', 4, root.querySelector('[data-module="4"]'));
  doc.querySelector('[data-sound-category="favorites"]').click();
  player.onRootContextMenu({ target: doc.querySelector('[data-module-favorite-id]'), preventDefault() {} });
  doc.querySelector('[data-user-sf2-remove-choice="confirm"]').click();
  assert.deepEqual(Array.from(player.moduleFavorites, f => f.name), ['Rhodes Ballad']);
  assert.equal(doc.querySelector('[data-module-favorite-id] span').textContent, '001 - Rhodes Ballad', 'a numeração segue a ordem que sobrou');
  console.log('MODULE_FAVORITES_OK: save from Settings, Favorites below User, apply keeps volume and ON/OFF, persist and remove');
} finally {
  player.destroy();
  await window.happyDOM.abort();
  await window.close();
}
