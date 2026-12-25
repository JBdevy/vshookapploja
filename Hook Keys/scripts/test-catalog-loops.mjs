// Playlist Loops (R2 23-Loops) no Windows/macOS/Android, igual ao app da loja:
// cadeado sem a biblioteca, tocar baixa, repeat travado, sem Auto/Add-BL, fora do All e do backup.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { build } from 'esbuild';
import { Window } from 'happy-dom';

const catalog = JSON.parse(readFileSync('ios/App/App/BronzeLoops/r2-loops.json', 'utf8'));
const compiled = await build({ entryPoints: ['src/features/tracks/TracksPanelController.ts'], bundle: true,
  write: false, format: 'iife', globalName: 'Tracks', platform: 'browser', loader: { '.json': 'json' } });
const window = new Window({ settings: { enableJavaScriptEvaluation: true, suppressInsecureJavaScriptEnvironmentWarning: true } });
window.eval(compiled.outputFiles[0].text);
const settle = async () => { for (let index = 0; index < 20; index += 1) await new Promise(resolve => setImmediate(resolve)); };

const wave = new window.Blob([new Uint8Array([82, 73, 70, 70, 0, 0, 0, 0, 87, 65, 86, 69, 1, 2, 3, 4])], { type: 'audio/wav' });
const tracks = [{ id: 'song', name: 'Minha música', fileName: 'song.mp3', mimeType: 'audio/mpeg', size: 1, addedAt: '2026-01-01' }];
const loopsList = { id: 'playlist-loops', name: 'Loops', trackIds: [], createdAt: new Date(1).toISOString(), updatedAt: '', kind: 'normal' };
const library = {
  async ensureLoops() { return loopsList; },
  async list() { return [...tracks]; },
  async listPlaylists() { return [{ ...loopsList, trackIds: [...loopsList.trackIds] }]; },
  async listBlocks() { return []; },
  async getListLayout() { return []; },
  async addCatalogLoop(loop, file) {
    assert.equal(file, wave);
    tracks.push({ id: loop.trackId, name: loop.name, fileName: loop.fileName, mimeType: 'audio/wav', size: file.size, addedAt: '2026-01-02' });
    loopsList.trackIds.push(loop.trackId);
  },
  async deleteCatalogLoop(id) {
    tracks.splice(tracks.findIndex(track => track.id === id), 1);
    loopsList.trackIds = loopsList.trackIds.filter(trackId => trackId !== id);
  },
};

let unlocked = false;
const downloads = [];
const selected = [];
const deleting = [];
window.document.body.innerHTML = `<div class="player-screen">${window.Tracks.createTracksSplitPanelMarkup()}</div>`;
const panel = window.document.querySelector('.tracks-split-panel');
const controller = new window.Tracks.TracksPanelController(panel, library, {
  isLibraryUnlocked: () => unlocked,
  downloadCatalogLoop: async (url) => { downloads.push(url); return wave; },
  onTrackSelected: (track) => selected.push(track),
  onTracksDeleting: (list) => { deleting.push(...list.map(({ id }) => id)); },
});
controller.mount();
await settle();

const click = (element) => element.dispatchEvent(new window.MouseEvent('click', { bubbles: true }));
const loopsButton = panel.querySelector('[data-playlist-id="playlist-loops"]');
assert(loopsButton, 'a playlist Loops aparece na lista');
// Rosto do set como o BronzePlaylistSetFace: nome e, ao lado, quantas músicas tem.
assert.equal(loopsButton.querySelector('.tracks-set__name').textContent.trim(), 'Loops');
click(loopsButton);
await settle();

const pending = () => [...panel.querySelectorAll('[data-catalog-loop-key]')];
assert.equal(pending().length, catalog.files.length, 'todos os loops do R2 aparecem para baixar');
assert(pending().every(button => button.classList.contains('is-locked')), 'sem a biblioteca, os loops vêm com cadeado');
const repeat = panel.querySelector('[data-tracks-action="toggle-loop"]');
assert(repeat.classList.contains('is-selected') && repeat.disabled && repeat.classList.contains('is-repeat-locked'), 'repeat armado e travado');
assert(panel.querySelector('[data-tracks-action="toggle-auto"]').hidden, 'Loops não tem Auto');
assert(panel.querySelector('[data-tracks-action="add-bl"]').hidden, 'Loops não tem Add-BL');
assert(!panel.querySelector('[data-tracks-action="toggle-edit"]').disabled, 'Edit continua para mover os baixados');

click(pending()[0]);
await settle();
assert.equal(downloads.length, 0, 'bloqueada: tocar não baixa');
assert.match(panel.querySelector('[data-tracks-message]').textContent, /Desbloqueie a biblioteca para baixar os loops/);

unlocked = true;
controller.refreshLockState();
assert(pending().every(button => !button.classList.contains('is-locked')), 'desbloqueada: some o cadeado');
const first = catalog.files[0];
click(pending()[0]);
await settle();
assert.deepEqual(downloads, [`https://${catalog.host}/23-Loops/${encodeURIComponent(first.key.split('/')[1])}`]);
assert.equal(pending().length, catalog.files.length - 1, 'o baixado sai da lista de download');
const downloaded = panel.querySelector('[data-track-id^="loop-r2-"]');
// Número da faixa com dois dígitos, como a lista do Swift.
assert.equal(downloaded?.textContent.trim().replace(/\s+/g, ' '), `01 ${first.name}`);

click(downloaded);
assert.equal(selected.at(-1).repeatLocked, true, 'o loop toca com o repeat travado');

unlocked = false;
controller.refreshLockState();
assert(panel.querySelector('[data-tracks-library]').classList.contains('is-loops-locked'));
click(downloaded);
assert.equal(selected.length, 1, 'bloqueada: o loop baixado não toca');
assert.match(panel.querySelector('[data-tracks-message]').textContent, /Desbloqueie a biblioteca para tocar os loops/);

// Clique direito no computador: apagar o loop baixado volta para a lista de download.
window.__TAURI_INTERNALS__ = {};
downloaded.dispatchEvent(new window.MouseEvent('contextmenu', { bubbles: true, cancelable: true }));
assert.match(panel.querySelector('[data-playlist-editor]').textContent, /sai deste aparelho e pode ser baixado de novo/);
click(panel.querySelector('[data-tracks-action="loop-delete-confirm"]'));
await settle();
assert.deepEqual(deleting, [downloaded.dataset.trackId]);
assert.equal(pending().length, catalog.files.length, 'apagado, o loop volta para a lista de download');
delete window.__TAURI_INTERNALS__;

// All não mostra os loops baixados.
click(panel.querySelector('[data-tracks-action="show-all"]'));
await settle();
assert(!panel.querySelector('[data-track-id^="loop-r2-"]'), 'loops do R2 ficam fora do All');

// Backup e restauração: Loops e My Record ficam só no aparelho.
const store = readFileSync('src/features/tracks/TrackLibraryStore.ts', 'utf8');
assert.match(store, /list\.id !== MY_RECORD_PLAYLIST_ID && list\.id !== LOOPS_PLAYLIST_ID/);
assert.match(store, /'00000000-0000-0000-0000-000000000003'/);
const transport = readFileSync('src/features/tracks/TrackTransport.ts', 'utf8');
assert.match(transport, /this\.selectedTrack\?\.repeatLocked === true/);
const swiftBackup = readFileSync('ios/App/App/BronzePortableBackup.swift', 'utf8');
assert.match(swiftBackup, /workspace\.playlists\.filter \{ !BronzeUserWorkspace\.isFixed\(\$0\.id\) \}/);
assert.match(readFileSync('src-tauri/src/main.rs', 'utf8'), /desktop_io::fetch_catalog_loop/);
assert.match(readFileSync('android/app/src/main/java/com/hookdeveloper/hookkeys/HookKeysNativePlugin.java', 'utf8'), /public void fetchCatalogLoop/);
console.log('CATALOG_LOOPS_OK');
