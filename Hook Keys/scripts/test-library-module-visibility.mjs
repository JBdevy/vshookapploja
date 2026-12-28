import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import vm from 'node:vm';
import ts from 'typescript';

function load(path, modules = {}, globals = {}) {
  const context = { exports: {}, URL, ...globals, require: (specifier) => {
    if (specifier === './Vocoder' && !(specifier in modules)) return load('../src/features/player/Vocoder.ts');
    assert(specifier in modules, `Unexpected import: ${specifier}`);
    return modules[specifier];
  } };
  vm.runInNewContext(ts.transpileModule(readFileSync(new URL(path, import.meta.url), 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText, context);
  return context.exports;
}
const catalog = load('../src/features/sound-library/SoundCatalog.ts');
const category = (id, visibleModule) => ({ id, name: id, color: '#118ab2', sounds: [], visibleModule });
const payload = { revision: 2, updatedAt: null, categories: [
  category('legacy', undefined), category('all', null),
  ...Array.from({ length: 8 }, (_, index) => category(`only-${index + 1}`, index + 1)),
] };

test('every catalog sound uses its category color, including old and missing sound colors', () => {
  const input = category('synth', null);
  input.sounds = [{ id: 'hit', name: 'Hit', color: '#564301' }, { id: 'kit', name: 'Kit' }];
  const library = new catalog.SoundCatalog({ categories: [input] });
  assert.equal(library.get('hit').color, input.color);
  assert.equal(library.get('kit').color, input.color);
});

test('categories appear only in their chosen module; old categories and Todos remain unrestricted', () => {
  const sounds = new catalog.SoundCatalog(payload);
  for (let number = 1; number <= 8; ++number) {
    assert.deepEqual(Array.from(sounds.categoriesForModule(number), ({ id }) => id), ['legacy', 'all', `only-${number}`]);
  }
  assert.equal(sounds.categoriesForModule(null).length, 10);
  assert.equal(sounds.getCategory('only-5').color, '#118ab2');
});

test('category module filtering survives the offline catalog cache and a new application session', () => {
  const storage = new Map();
  const { SoundCatalogCache } = load('../src/features/sound-library/SoundCatalogCache.ts', { './SoundCatalog': catalog }, {
    localStorage: { getItem: (key) => storage.get(key), setItem: (key, value) => storage.set(key, value) },
  });
  new SoundCatalogCache('test@example.com').write(payload);
  const restored = new catalog.SoundCatalog(new SoundCatalogCache('test@example.com').read());
  assert.deepEqual(Array.from(restored.categoriesForModule(8), ({ id }) => id), ['legacy', 'all', 'only-8']);
});

test('invalid module restrictions cannot silently become visible in every module', () => {
  for (const visibleModule of [0, 9, -1, 1.5, '5', true, []]) {
    assert.throws(() => catalog.validateSoundCatalog({ categories: [category('invalid', visibleModule)] }), /sound_category_module_invalid/);
  }
});

test('mobile and desktop share the same filtered library and show locked sounds with a lock', () => {
  const player = readFileSync(new URL('../src/features/player/PlayerScreen.ts', import.meta.url), 'utf8');
  assert.match(player, /const categories = this\.soundCatalog\.categoriesForModule\(moduleNumber\);/);
  assert.match(player, /if \(this\.libraryUnlock\.unlocked\) return categories/);
  assert.match(player, /sounds: demo \? \[demo\] : \[\]/);
  // A lista mostra a biblioteca inteira (igual ao iPad); o que está bloqueado vem com cadeado.
  assert.match(player, /const categories = this\.soundCatalog\.categoriesForModule\(moduleNumber\);[\s\S]{0,120}findSoundLibraryFolder\(soundLibraryFolders\(categories\), category\);\s*if \(category !== 'user' && category !== FAVORITES_CATEGORY && !folder\) return;/);
  assert.match(player, /this\.lockedLibrarySoundIds\(moduleNumber\),\n\s*this\.soundLibraryView\(\),\n\s*\);\n\s*} else if \(kind === 'library-unlock'\)/);
  // Tocar num timbre bloqueado abre o desbloqueio, nunca o download nem a seleção.
  assert.match(player, /if \(this\.isLockedLibrarySound\(soundId\)\) \{\n\s*this\.openChildModal\('library-unlock', null, fixedSoundButton\);\n\s*return;/);
  const view = readFileSync(new URL('../src/features/player/SoundSelectionView.ts', import.meta.url), 'utf8');
  assert.match(view, /class="is-locked"[^>]*data-fixed-sound-locked/);
  assert.match(view, /🔒 Desbloquear biblioteca/);
});

test('successful validation persists only the local entitlement and does not call the backend again', async () => {
  const storage = new Map();
  const requests = [];
  class HttpClient {
    async request(path, options) {
      requests.push({ path, ...options });
      return { ok: true, libraryUnlocked: true };
    }
  }
  const { LibraryUnlock } = load('../src/features/account/LibraryUnlock.ts', { '../../shared/api/HttpClient': { HttpClient } }, {
    localStorage: { getItem: key => storage.get(key), setItem: (key, value) => storage.set(key, value) },
  });
  const first = new LibraryUnlock();
  assert.equal(first.unlocked, false);
  await first.activate(' musician@example.test ', ' 529.982.247-25 ');
  assert.equal(first.unlocked, true);
  assert.equal(requests[0].path, '/api/orangekey/library/activate');
  assert.equal(requests[0].body.email, 'musician@example.test');
  assert.equal(requests[0].body.cpf, '529.982.247-25');
  assert.deepEqual([...storage.values()], ['1']);
  const reopened = new LibraryUnlock();
  assert.equal(reopened.unlocked, true);
  await reopened.activate('', '');
  assert.equal(requests.length, 1);
});

test('the device key is checked online and a blocked library is locked again', async () => {
  const storage = new Map();
  const requests = [];
  let status = { ok: true, active: true };
  let offline = false;
  class HttpClient {
    async request(path, options) {
      requests.push({ path, ...options });
      if (path.endsWith('/activate')) return { ok: true, libraryUnlocked: true, accessToken: 'a'.repeat(64), monthlyUnlockLimit: 6 };
      if (offline) throw new Error('offline');
      return status;
    }
  }
  const { LibraryUnlock, libraryTermsText } = load('../src/features/account/LibraryUnlock.ts', { '../../shared/api/HttpClient': { HttpClient } }, {
    localStorage: { getItem: key => storage.get(key) ?? null, setItem: (key, value) => storage.set(key, value), removeItem: key => storage.delete(key) },
  });
  const library = new LibraryUnlock();
  assert.equal(await library.verify(), null, 'nothing to check before an unlock');
  assert.equal(await library.activate('musician@example.test', '52998224725'), 6);
  assert.equal(storage.get('bronze.libraryAccessToken'), 'a'.repeat(64));
  assert.match(libraryTermsText(6), /no máximo 6 vezes por mês.*ReiVsOficial no Instagram/s);
  assert.equal(await library.verify(), null);
  assert.equal(JSON.stringify(requests.at(-1).body), JSON.stringify({ token: 'a'.repeat(64) }));
  offline = true;
  assert.equal(await library.verify(), null, 'offline keeps the unlock');
  assert.equal(library.unlocked, true);
  offline = false;
  status = { ok: true, active: false, reason: 'blocked', message: 'Seu acesso à biblioteca foi bloqueado. Entre em contato com o suporte ReiVsOficial no Instagram.' };
  assert.match(await library.verify(), /ReiVsOficial/);
  assert.equal(library.unlocked, false);
  assert.equal(storage.has('bronze.libraryUnlocked'), false);
  assert.equal(storage.has('bronze.libraryAccessToken'), false);
  assert.equal(new LibraryUnlock().unlocked, false, 'the lock survives reopening the app');
});

test('private R2 object keys and legacy URLs are both accepted by the catalog', () => {
  const privateCatalog = new catalog.SoundCatalog({
    revision: 3,
    categories: [{
      ...category('pianos', null),
      sounds: [{
        id: 'astoria',
        name: 'Astoria Grand',
        color: '#118ab2',
        sf2ObjectKey: 'library/1-Grand Piano/Astoria Grand.sf2',
        previewObjectKey: 'library/previews/Astoria Grand.mp3',
        assetVersion: 2,
      }],
    }],
  });
  assert.equal(privateCatalog.get('astoria').sf2ObjectKey, 'library/1-Grand Piano/Astoria Grand.sf2');
  assert.equal(privateCatalog.get('astoria').previewObjectKey, 'library/previews/Astoria Grand.mp3');

  const legacyCatalog = new catalog.SoundCatalog({
    categories: [{
      ...category('legacy-url', null),
      sounds: [{
        id: 'legacy-sound', name: 'Legacy', color: '#118ab2',
        sf2Url: 'https://cdn.example.com/legacy.sf2', previewUrl: '',
      }],
    }],
  });
  assert.equal(legacyCatalog.get('legacy-sound').sf2ObjectKey, 'https://cdn.example.com/legacy.sf2');
  assert.throws(() => new catalog.SoundCatalog({
    categories: [{
      ...category('unsafe', null),
      sounds: [{ id: 'unsafe-sound', name: 'Unsafe', color: '#118ab2', sf2ObjectKey: '../outside.sf2' }],
    }],
  }), /sound_catalog_object_key_invalid/);
});

test('catalog keeps Global settings and per-sound settings shared by modules 1-6', () => {
  const settings = {
    modules1To6: { attackMs: 3, arpeggiator: { enabled: false }, tranceGate: { enabled: true } },
  };
  const sounds = new catalog.SoundCatalog({
    revision: 4,
    defaultSettings: settings,
    categories: [{
      ...category('configured', null),
      defaultSettings: {
        modules1To6: { attackMs: 7, arpeggiator: { enabled: true } },
      },
      sounds: [{
        id: 'configured-sound', name: 'Configured', color: '#118ab2',
        sf2ObjectKey: 'library/configured.sf2', moduleSettings: settings,
      }],
    }],
  });
  assert.equal(sounds.defaultSettings.modules1To6.attackMs, 3);
  assert.equal(sounds.getCategory('configured').defaultSettings.modules1To6.attackMs, 7);
  assert.equal(sounds.getCategory('configured').defaultSettings.modules1To6.arpeggiator.enabled, true);
  assert.equal(sounds.get('configured-sound').moduleSettings.modules1To6.tranceGate.enabled, true);
});

test('the bundled public library keeps the legacy Synth Hit preset and download identity', () => {
  const data = JSON.parse(readFileSync(new URL('../assets/InstrumentCatalog.json', import.meta.url), 'utf8'));
  const library = new catalog.SoundCatalog(data);
  assert.equal(library.getCategory('category-17'), null);
  assert(!library.categories.some(entry => entry.name === 'Others'));
  const hitId = 'sound-deda9eb0873c92885b04b624';
  const hit = library.get(hitId);
  assert.equal(hit.name, 'Synth Hit');
  assert.equal(library.getCategory(hit.category).name, 'Synth');
  assert.equal(library.sounds.filter(sound => sound.name === hit.name).length, 1);
  assert.equal(decodeURIComponent(new URL(hit.sf2ObjectKey).pathname), '/09-Synth/Synth Hit.sf2');
  const source = data.categories.flatMap(entry => entry.sounds).find(sound => sound.id === hitId);
  assert.equal(source.legacyObjectKey, 'library/17-Others/Synth Hit.sf2');
  for (const sound of library.sounds) {
    assert.equal(new URL(sound.sf2ObjectKey).origin, 'https://pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev');
    assert(sound.byteSize > 12);
  }
});

test('a biblioteca instalada mostra todos os timbres desde a primeira abertura offline', () => {
  const data = JSON.parse(readFileSync(new URL('../assets/InstrumentCatalog.json', import.meta.url), 'utf8'));
  const { bundledSoundCatalog } = load('../src/features/sound-library/BundledSoundCatalog.ts', {
    '../../../assets/InstrumentCatalog.json': { default: data },
    './SoundCatalog': catalog,
  }, { fetch: () => assert.fail('O catálogo instalado não precisa de rede') });
  assert.equal(bundledSoundCatalog.categories.length, data.categories.length);
  assert(data.categories.some(entry => entry.sounds.length > 1));
  for (const { id, sounds } of data.categories) {
    const actual = bundledSoundCatalog.getCategory(id);
    assert.deepEqual(Array.from(actual.sounds, sound => sound.id).sort(), sounds.map(sound => sound.id).sort());
  }
});

test('a biblioteca Premium inclui os novos SF2 nos caminhos do R2', () => {
  const data = JSON.parse(readFileSync(new URL('../assets/InstrumentCatalog.json', import.meta.url), 'utf8'));
  const premium = new catalog.SoundCatalog(data).getCategory('category-20');
  assert.equal(premium.sounds.length, 35); // o Felt saiu: agora é fixo, como o Pedal Noise
  for (const sound of premium.sounds) {
    assert.equal(new Date(sound.publishedAt).toISOString(), sound.publishedAt);
    assert.equal(decodeURIComponent(new URL(sound.sf2ObjectKey).pathname), `/20-Premium/${sound.section}/${sound.name}.sf2`);
  }
});

test('a biblioteca tem as pastas Pro, Premium, Lite e Especiales, com faixas e a cor de cada categoria', () => {
  const data = JSON.parse(readFileSync(new URL('../assets/InstrumentCatalog.json', import.meta.url), 'utf8'));
  const library = new catalog.SoundCatalog(data);
  const view = load('../src/features/player/SoundSelectionView.ts');
  const folders = view.soundLibraryFolders(library.categories);
  assert.deepEqual(Array.from(folders, ({ name }) => name), ['Pro', 'Premium', 'Lite', 'Especiales']);
  const [pro, premium, lite, especiales] = folders;
  // Botões das pastas: cinza escuro, e o Especiales em bronze.
  assert.deepEqual(Array.from(folders, ({ color }) => color), ['#484848', '#484848', '#484848', '#cd7f32']);
  const color = name => library.categories.find(entry => entry.name === name).color;
  assert.deepEqual(Array.from(premium.sections, ({ name }) => name), ['Grand Pianos', 'Upright', 'Eletric', 'Keyboard', 'Bass', 'Mallet']);
  assert.deepEqual(Array.from(premium.sections, entry => entry.color), ['Grand Piano', 'Upright', 'Eletric', 'Keyboard', 'Bass', 'Mallets'].map(color));
  const normal = library.categories.filter(entry => !['Premium', 'Lite'].includes(entry.name));
  assert.deepEqual(Array.from(pro.sections, ({ name }) => name), Array.from(normal, ({ name }) => name));
  for (const section of [...premium.sections, ...pro.sections]) assert(section.sounds.every(sound => sound.color === section.color));
  assert.deepEqual(Array.from(lite.sections, ({ name }) => name), [null]);
  // Especiales fica fora do Premium, depois da Lite, sem faixa.
  assert.deepEqual(Array.from(especiales.sections, ({ name }) => name), [null]);
  assert(especiales.sections[0].sounds.length >= 4 && especiales.sections[0].sounds.every(sound => sound.section === 'Especiales'));
  // Os timbres da Especiales vêm com o cutoff do velocity desligado, menos o Felt Grand Bz.
  for (const sound of especiales.sections[0].sounds) {
    assert.equal(sound.moduleSettings?.modules1To6?.filterVelocityEnabled, sound.name === 'Felt Grand Bz',
      `${sound.name} vem com o cutoff do velocity ${sound.name === 'Felt Grand Bz' ? 'ligado' : 'desligado'}`);
  }
  const shown = folders.flatMap(folder => folder.sections.flatMap(section => section.sounds));
  assert.equal(shown.length, library.sounds.length);
  // O módulo guarda a categoria do catálogo; a biblioteca abre na pasta que a contém.
  const markup = view.createSoundSelectionMarkup('category-03', library.categories);
  assert.match(markup, /is-selected[^>]*data-sound-category="pro"/);
  // As pastas não levam mais o número na frente.
  assert.match(markup, />Premium</);
  assert.doesNotMatch(markup, /\d+ - (Premium|Pro|Lite|Especiales)/);
  // Um timbre do Especiales abre a biblioteca na pasta Especiales.
  const especial = especiales.sections[0].sounds[0];
  assert.match(view.createSoundSelectionMarkup(especial.category, library.categories, false, new Set(), `fixed:${especial.id}`),
    /is-selected[^>]*data-sound-category="especiales"/);
  // As categorias ficam numa segunda coluna (lista) e os timbres da escolhida em grade de 3.
  assert.equal(markup.match(/class="library-section-button/g).length, normal.length);
  assert.doesNotMatch(markup, /fixed-sound-band/);
  const liteMarkup = view.createSoundCategoryContentMarkup(lite.id, library.categories);
  assert.equal(liteMarkup.match(/class="library-section-button/g).length, 1);
  // Escolher outra categoria mostra só os timbres dela.
  const second = view.createSoundCategoryContentMarkup(pro.id, library.categories, false, new Set(), null, new Set(), [], new Set(), { section: 1 });
  assert.match(second, /library-section-button is-selected"[^>]*data-sound-section="1"/);
  assert.equal(second.match(/data-fixed-sound-id=/g).length, pro.sections[1].sounds.length);
  // View amarelo: o jeito antigo, com todas as categorias em faixas e sem a segunda coluna.
  const banded = view.createSoundCategoryContentMarkup(pro.id, library.categories, false, new Set(), null, new Set(), [], new Set(), { layout: 'bands' });
  assert.equal(banded.match(/class="fixed-sound-band"/g).length, normal.length);
  assert.doesNotMatch(banded, /library-section-button/);
  assert.equal(banded.match(/data-fixed-sound-id=/g).length, pro.sections.reduce((total, item) => total + item.sounds.length, 0));

  // Favorites usa as mesmas faixas; Premium e Pro da mesma categoria ficam juntos.
  const pick = (folder, name) => folder.sections.find(section => section.name === name).sounds[0];
  const favorites = [
    { id: 'a', name: '001 - Meu SF2', sound: null },
    { id: 'b', name: '002 - Rhodes', sound: pick(pro, 'Eletric') },
    { id: 'c', name: '003 - Premium', sound: pick(premium, 'Grand Pianos') },
    { id: 'd', name: '004 - Grand', sound: pick(pro, 'Grand Piano') },
    { id: 'e', name: '005 - Especial', sound: pick(especiales, null) },
  ];
  const groups = view.favoriteSections(favorites, library.categories);
  assert.deepEqual(Array.from(groups, group => [group.name, Array.from(group.favorites, ({ id }) => id).join('')].join(':')),
    ['Grand Piano:cd', 'Eletric:b', 'Especiales:e', 'User:a']);
  const favoritesMarkup = view.createSoundCategoryContentMarkup('favorites', library.categories, false, new Set(), null, new Set(), favorites);
  // Favorites tem as categorias Timbres e Presets na segunda coluna.
  assert.deepEqual(Array.from(favoritesMarkup.matchAll(/data-favorites-kind="(\w+)"/g), ([, kind]) => kind), ['timbres', 'timbres', 'presets']);
  assert.equal(favoritesMarkup.match(/data-module-favorite-id=/g).length, 5);
  const presetMarkup = view.createSoundCategoryContentMarkup('favorites', library.categories, false, new Set(), null, new Set(), favorites, new Set(),
    { favoritesKind: 'presets', presetFavorites: [{ id: 'p1', name: '001 - Show', color: '#ff0000' }] });
  assert.match(presetMarkup, /data-preset-favorite-id="p1"[\s\S]*?class="favorite-origin">Preset</);
  assert.doesNotMatch(presetMarkup, /data-module-favorite-id=/);
  // No View amarelo, Favorites volta às faixas e os presets ficam numa faixa Presets no fim.
  const bandedFavorites = view.createSoundCategoryContentMarkup('favorites', library.categories, false, new Set(), null, new Set(), favorites, new Set(),
    { layout: 'bands', presetFavorites: [{ id: 'p1', name: '001 - Show', color: '#ff0000' }] });
  assert.deepEqual(Array.from(bandedFavorites.matchAll(/class="fixed-sound-band"><span>([^<]+)</g), ([, name]) => name),
    ['Grand Piano', 'Eletric', 'Especiales', 'User', 'Presets']);
  assert.match(bandedFavorites, /data-preset-favorite-id="p1"/);
  // Cada favorito leva o selo da pasta de onde o timbre vem.
  const badges = Array.from(favoritesMarkup.matchAll(/data-module-favorite-id="(\w)"[\s\S]*?class="favorite-origin">([^<]+)</g), ([, id, name]) => `${id}:${name}`);
  assert.deepEqual(badges.sort(), ['a:User', 'b:Pro', 'c:Premium', 'd:Pro', 'e:Especiales']);
});

test('baixar novamente aceita outro tamanho e conteúdo no mesmo caminho do R2', async () => {
  const records = new Map();
  const requests = [];
  const progress = [];
  const sound = {
    id: 'premium',
    sf2ObjectKey: 'https://pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev/20-Premium/Premium.sf2',
    catalogVersion: 1,
    byteSize: 16,
    sha256: 'a'.repeat(64),
  };
  const { SoundLibraryEngine } = load('../src/features/sound-library/SoundLibraryEngine.ts', {
    './SoundPreviewPlayer': { SoundPreviewPlayer: class {} },
    '../../platform/native/HookKeysNative': { androidCatalogStorage: { isAvailable: () => false } },
  }, { AbortController, Blob, DOMException });
  const store = {
    getFixed: async id => records.get(id),
    installFixed: async record => records.set(record.soundId, record),
    removeFixed: async id => records.delete(id),
  };
  let payloadBytes = 20;
  const engine = new SoundLibraryEngine({ get: () => sound }, store, {
    async openSoundfont(definition) {
      requests.push(definition.sf2ObjectKey);
      const file = Buffer.alloc(payloadBytes);
      file.write('RIFF');
      file.writeUInt32LE(Math.max(24, payloadBytes) - 8, 4);
      file.write('sfbk', 8);
      return { body: new Blob([file]).stream(), byteSize: payloadBytes === 24 ? payloadBytes : null, mimeType: 'application/octet-stream' };
    },
  });

  await assert.rejects(engine.install(sound.id), /sound_download_incomplete/);
  assert.equal(records.size, 0);
  payloadBytes = 24;
  const first = await engine.install(sound.id, event => progress.push(event));
  assert.equal(first.byteSize, 24);
  assert.equal(progress.at(-1).totalBytes, 24);

  await engine.remove(sound.id);
  payloadBytes = 32;
  const second = await engine.install(sound.id);
  assert.equal(second.byteSize, 32);
  assert.deepEqual(requests, Array(3).fill(sound.sf2ObjectKey));
});
