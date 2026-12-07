import assert from 'node:assert/strict';
import { test } from 'node:test';
import { BlobReader, BlobWriter, TextReader, ZipReader, ZipWriter } from '@zip.js/zip.js';
import {
  backupSoundIDs, portableBackupName, readPortableBackup,
  restoreAvailablePresets, writePortableBackup,
} from '../src/features/account/PortablePlayerBackup.ts';

function preset(name, sound) {
  return { name, colorIndex: 5, modules: sound ? [
    { timbreId: sound, volumeDb: -6.25, settings: { reverb: { mix: 16 } } },
    ...Array.from({ length: 7 }, () => ({})),
  ] : [] };
}

function bank(name, faderMode, ...slots) {
  return { name, faderMode, selectedPreset: 1,
    presets: Array.from({ length: 16 }, (_, i) => slots[i] ?? preset('Empty')) };
}

const state = {
  banks: {
    A: bank('Ao vivo', 'master', preset('Piano', 'fixed:grand'), preset('Meu timbre', 'user:mine')),
    B: bank('Extras', 'bank2', preset('Piano B', 'fixed:grand'), preset('Órgão', 'fixed:organ')),
    C: { ...bank('Remapeado', 'remap2', preset('Teste')), masterVolumes: [-7, -12, 0, 0, 0, 0, 0, 0] },
  },
  activeBank: 'A', activeEffectBank: '2',
  ccMappings: { 'module-bank:C:1:1': 75, 'module-bank:C:2:1': 82 },
  ccMappingSources: { 'module-bank:C:2:1': { channel: 3, device: 'Keys' } },
  ccMappingOptions: { 'module-bank:C:1:1': { minimumPercent: 10, maximumPercent: 82, inverted: true } },
  effectBankNames: { '2': 'Palco' },
  effectPads: { '2': Array.from({ length: 12 }, (_, i) => ({ name: 'Efeito ' + (i + 1), volumeDb: -4 })) },
  organModuleSettings: { organ: { drawbars: [8, 0, 8, 0, 8, 0, 0, 0, 8] } },
};

test('exporta um ZIP portátil com o áudio dos efeitos, o SF2 pessoal e as referências públicas', async () => {
  const fx = new Uint8Array([82, 73, 70, 70, 0, 255]);
  const sf2 = new Uint8Array([115, 102, 98, 107, 255]);
  const sounds = {
    async listUser() { return [{ id: 'mine', fileName: 'Órgão.sf2' }]; },
    async getUserFile(id) { assert.equal(id, 'mine'); return new Blob([sf2]); },
  };
  const effects = {
    async get(bank, slot) { return bank === '2' && slot === 3 ? new Blob([fx]) : null; },
    async getFileName() { return 'Prato.wav'; },
  };
  const zip = await writePortableBackup(state, sounds, effects);
  assert.equal(portableBackupName, 'Bronze Keys.zip');
  assert.deepEqual([...new Uint8Array(await zip.slice(0, 4).arrayBuffer())], [80, 75, 3, 4]);
  const archive = await readPortableBackup(zip);
  try {
    assert.deepEqual(archive.state, { ...state, version: 1 });
    assert.deepEqual([...backupSoundIDs(archive.state)].sort(), ['fixed:grand', 'fixed:organ', 'user:mine']);
    assert.deepEqual([...archive.assets.keys()].sort(), ['fx:2:3', 'user:mine']);
    const file = await archive.extract('fx:2:3');
    assert.equal(file.name, 'Prato.wav');
    assert.deepEqual(new Uint8Array(await file.arrayBuffer()), fx);
    assert.deepEqual(new Uint8Array(await (await archive.extract('user:mine')).arrayBuffer()), sf2);
  } finally { await archive.close(); }
  const container = new ZipReader(new BlobReader(zip));
  try { assert.equal((await container.getEntries()).length, 3); } finally { await container.close(); }
});

test('a falta de um timbre preserva as posições afetadas em todos os bancos', () => {
  const before = { ...state, sampleRate: 48000, banks: {
    A: bank('A', 'default', preset('Mantenha A', 'fixed:old-a')),
    B: bank('B', 'default', preset('Mantenha B', 'fixed:old-b')),
  } };
  const { state: merged, skipped } = restoreAvailablePresets(state, before, new Set(['fixed:organ', 'user:mine']));
  assert.deepEqual(skipped, ['Ao vivo · 1 · Piano', 'Extras · 1 · Piano B']);
  assert.deepEqual(merged.banks.A.presets[0], before.banks.A.presets[0]);
  assert.deepEqual(merged.banks.B.presets[0], before.banks.B.presets[0]);
  assert.deepEqual(merged.banks.A.presets[1], state.banks.A.presets[1]);
  assert.deepEqual(merged.banks.B.presets[1], state.banks.B.presets[1]);
  assert.equal(merged.banks.A.faderMode, 'master');
  assert.equal(merged.banks.B.name, 'Extras');
  assert.equal(merged.sampleRate, 48000);
  const complete = restoreAvailablePresets(state, before, backupSoundIDs(state));
  assert.deepEqual(complete.skipped, []);
  assert.deepEqual(complete.state.banks, state.banks);
});

test('recusa um backup com referência a um arquivo de efeito ausente', async () => {
  const writer = new ZipWriter(new BlobWriter(), { useWebWorkers: false });
  await writer.add('manifest.json', new TextReader(JSON.stringify({
    format: 'bronze-keys', version: 1, state, assets: { 'fx:2:3': { name: 'Prato.wav', path: 'assets/0.wav' } },
  })));
  const zip = await writer.close();
  await assert.rejects(() => readPortableBackup(zip), /backup inválido/);
});

test('duas playlists compartilham um único áudio no ZIP e preservam os ajustes de palco', async () => {
  const library = {
    tracks: [{ id: 'musica', name: 'Guia', fileName: 'Guia.wav' }],
    playlists: ['Ensaio', 'Show'].map(name => ({ id: name, name, kind: 'normal', trackIds: ['musica'],
      autoAdvance: true, repeatEnabled: true, numerator: 6, denominator: 8 })),
    blocks: [{ id: 'bloco', name: 'Parte', scopeId: 'Show', sequence: 0 }],
    layouts: { Show: ['bloco', 'musica'] },
  };
  const settings = { ...state, banks: { C: state.banks.C }, activeBank: 'C', effectPads: {},
    tracksActivePlaylistId: 'Show', tracksSelectedId: 'musica', tracksAutoEnabled: true, tracksLoopEnabled: true,
    globalOctaveShift: -1, globalTransposeSemitones: 3, activePadBank: 'B', padLowCutHz: 195, padHighCutHz: 7250,
    outputLevels: { music: -2, pads: -8, effects: -5, master: -4 }, metronome: { volume: 0.75, bpm: 115.5,
      clickSound: 3, accentEnabled: true, doubleTimeEnabled: true, timeSignatureNumerator: 6, timeSignatureDenominator: 8 } };
  const payload = new Uint8Array([82, 73, 70, 70, 44, 0, 0, 0]);
  let reads = 0;
  const tracks = { async backupLibrary() { return library; }, async getFile(id) {
    assert.equal(id, 'musica'); reads++;
    return new Blob([payload]);
  } };
  const sounds = { async listUser() { return []; } };
  const zip = await writePortableBackup(settings, sounds, {}, tracks);
  const archive = await readPortableBackup(zip);
  try {
    assert.equal(reads, 1);
    assert.deepEqual([...archive.assets.keys()], ['track:musica']);
    assert.deepEqual(archive.state, { ...settings, version: 1, playlistLibrary: library });
    assert.deepEqual(new Uint8Array(await (await archive.extract('track:musica')).arrayBuffer()), payload);
  } finally { await archive.close(); }
  await assert.rejects(() => writePortableBackup(settings, sounds, {},
    { ...tracks, async getFile() { return null; } }), /Guia/);
});
