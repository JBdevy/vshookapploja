import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import vm from 'node:vm';
import ts from 'typescript';

function load(path, modules = {}, globals = {}) {
  const context = { exports: {}, URL, ...globals, require: (specifier) => {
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

test('mobile and desktop share the same filtered library and reject selecting a hidden category', () => {
  const player = readFileSync(new URL('../src/features/player/PlayerScreen.ts', import.meta.url), 'utf8');
  assert.match(player, /const categories = this\.soundCatalog\.categoriesForModule\(moduleNumber\);/);
  assert.match(player, /if \(this\.libraryUnlock\.unlocked\) return categories/);
  assert.match(player, /sounds: demo \? \[demo\] : \[\]/);
  assert.match(player, /const categories = this\.soundCategoriesForModule\(moduleNumber\);\s*if \(category !== 'user' && category !== FAVORITES_CATEGORY && !categories\.some/);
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
