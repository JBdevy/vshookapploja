import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import vm from 'node:vm';
import ts from 'typescript';

function load(path, modules = {}) {
  const context = { exports: {}, require(specifier) {
    assert(specifier in modules, `Unexpected import: ${specifier}`);
    return modules[specifier];
  } };
  vm.runInNewContext(ts.transpileModule(readFileSync(new URL(path, import.meta.url), 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText, context);
  return context.exports;
}

const noise = load('../src/features/player/ModuleNoiseAmp.ts', {
  './VelocityCurveView': { readVelocityCurveSettings: () => ({}), velocityCurvePreset: () => ({ points: [0, 32, 64, 96, 127] }) },
});

test('Felt vale em Grand Piano e Upright (Pro e Premium) e nos Especiales da Premium', () => {
  assert(noise.feltAcceptsSound('category-01', 'Grand Piano', null));
  assert(noise.feltAcceptsSound('category-02', 'Upright', null));
  assert(noise.feltAcceptsSound('category-20', 'Premium', 'Grand Pianos'));
  assert(noise.feltAcceptsSound('category-20', 'Premium', 'Upright'));
  assert(noise.feltAcceptsSound('category-20', 'Premium', 'Especiales'));
  assert(!noise.feltAcceptsSound('category-20', 'Premium', 'Eletric'));
  assert(!noise.feltAcceptsSound('category-03', 'Eletric', null));
  assert(!noise.feltAcceptsSound('category-19', 'Lite', null));
  // Pedal e Release Noise continuam fora dos Especiales.
  assert(!noise.noiseAcceptsSound('category-20', 'Premium', 'Especiales'));
});

test('o Felt segue o mesmo contrato dos ruídos: ON/OFF, volume e padrão de -14 dB', () => {
  assert(noise.isModuleNoiseKind('felt'));
  const settings = {};
  assert.deepEqual({ ...noise.readModuleNoise(settings, 'felt') }, { on: true, db: -14 }, 'vem ligado');
  assert.equal(noise.setModuleNoiseDb(settings, 'felt', -6), -6);
  assert(!('felt' in settings), 'ligado é o padrão e não é guardado');
  assert.equal(settings.feltDb, -6);
  const config = noise.moduleNoiseEngineConfig(settings, { pedal: false, release: false, felt: true });
  assert(config.felt && config.feltDb === -6 && !config.pedal && !config.release);
  assert(!noise.moduleNoiseEngineConfig(settings, { pedal: true, release: true, felt: false }).felt,
    'fora dos timbres que aceitam, o Felt fica desligado mesmo salvo ligado');
  noise.setModuleNoiseDb(settings, 'felt', -14);
  assert(!('feltDb' in settings), 'o volume padrão não é guardado');
});

test('Pedal Noise, Release Noise e Felt vêm ligados; só o desligado fica salvo', () => {
  for (const [kind, key] of [['pedal', 'pedalNoise'], ['release', 'releaseNoise'], ['felt', 'felt']]) {
    const settings = {};
    assert.equal(noise.readModuleNoise(settings, kind).on, true, `${key} nasce ligado`);
    noise.toggleModuleNoise(settings, kind);
    assert.equal(settings[key], false, `${key} desligado fica salvo`);
    assert.equal(noise.readModuleNoise(settings, kind).on, false);
    noise.toggleModuleNoise(settings, kind);
    assert(!(key in settings), `${key} religado volta ao padrão`);
    assert.equal(noise.readModuleNoise({ [key]: true }, kind).on, true, 'presets antigos salvos ligados continuam ligados');
  }
  const config = noise.moduleNoiseEngineConfig({}, { pedal: true, release: true, felt: true });
  assert(config.pedal && config.release && config.felt && config.rePedaling, 'os quatro chegam ligados ao motor');
});

test('quatro botões na tela do módulo: Re Pedaling, Pedal, Release e Felt', () => {
  const html = noise.createModuleNoiseButtonsMarkup({ felt: true }, { pedal: true, release: true, felt: true });
  assert.equal((html.match(/<button/g) ?? []).length, 4);
  assert(html.includes('data-module-noise="felt"') && html.includes('aria-label="Felt ligado"'));
  const off = noise.createModuleNoiseButtonsMarkup({ felt: true }, { pedal: true, release: true, felt: false });
  assert(/data-module-noise="felt"[^>]*disabled/.test(off), 'apagado fora dos timbres que aceitam o Felt');
});

test('mesma tecla de novo: só o módulo Organ usa o modo 1; todos os timbres, inclusive Organ, usam o modo 2', () => {
  assert.equal(noise.SAME_KEY_ORGAN_MODULE, 1);
  assert.equal(noise.SAME_KEY_MONO_ON_ITSELF, 2);
});

test('Re Pedaling: botão à esquerda do Pedal Noise, ligado por padrão e salvo só desligado', () => {
  const html = noise.createModuleNoiseButtonsMarkup({}, { pedal: true, release: true, felt: true });
  assert(html.indexOf('data-module-repedal') < html.indexOf('data-module-noise="pedal"'), 'fica antes do Pedal Noise');
  assert(html.includes('<span>Re</span><span>Pedaling</span><strong>ON</strong>'));
  const settings = {};
  noise.toggleRePedaling(settings);
  assert.equal(settings.rePedaling, false);
  assert.equal(noise.readRePedaling(settings), false);
  assert.equal(noise.moduleNoiseEngineConfig(settings, { pedal: true, release: true, felt: true }).rePedaling, false);
  assert(!('rePedaling' in noise.moduleNoiseSettings(settings)), 'o timbre novo volta ao padrão (ligado)');
  noise.toggleRePedaling(settings);
  assert(!('rePedaling' in settings));
  assert.equal(noise.readRePedaling({}), true);
});

test('trocar de timbre mantém o volume; o ON/OFF volta ao padrão como o resto do Settings', () => {
  const kept = noise.moduleNoiseSettings({ pedalNoise: false, pedalNoiseDb: -3, releaseNoiseDb: -9, felt: false, rePedaling: false, polyphony: 50, attack: 3 });
  assert.deepEqual({ ...kept }, { pedalNoiseDb: -3, releaseNoiseDb: -9 });
  assert.equal(noise.noiseDbDefault('pedal'), -21);
  assert.equal(noise.noiseDbDefault('release'), -33);
  assert.equal(noise.noiseDbDefault('felt'), -14);
});
