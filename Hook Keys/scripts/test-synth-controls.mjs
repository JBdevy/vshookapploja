import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import vm from 'node:vm';
import { Window } from 'happy-dom';
import ts from 'typescript';

function transpile(path, modules = {}) {
  const source = readFileSync(new URL(path, import.meta.url), 'utf8');
  const context = { exports: {}, require(specifier) {
    // StudioWidgets só registra os elementos do visual estúdio (knobs desenhados); no teste não precisa.
    if (specifier === './StudioWidgets' && !(specifier in modules)) return {};
    if (specifier === './Vocoder' && !(specifier in modules)) return transpile('../src/features/player/Vocoder.ts');
    assert(specifier in modules, `Unexpected runtime import: ${specifier}`);
    return modules[specifier];
  } };
  vm.runInNewContext(ts.transpileModule(source, {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText, context);
  return context.exports;
}

const knobView = transpile('../src/features/player/ParameterKnobView.ts');
const audioOutput = transpile('../src/features/audio/AudioOutputService.ts', {
  '../../platform/native/HookKeysNative': { hookKeysNative: {} },
});

test('compressor meters stop requesting analysis and reset immediately when disabled', () => {
  const source = readFileSync(new URL('../src/features/player/PlayerScreen.ts', import.meta.url), 'utf8');
  const ast = ts.createSourceFile('PlayerScreen.ts', source, ts.ScriptTarget.Latest, true);
  const player = ast.statements.find(node => ts.isClassDeclaration(node) && node.name?.text === 'PlayerScreen');
  const names = ['getCompressorAnalysisModuleIndex', 'renderModuleAnalysis'];
  const methods = player.members.filter(node => ts.isMethodDeclaration(node) && names.includes(node.name?.getText(ast)));
  const context = { exports: {}, readModuleCompressorSettings: value => ({ enabled: false, ...value }) };
  vm.runInNewContext(ts.transpileModule(`export class Handler { ${methods.map(node => node.getText(ast)).join('\n')} }`, {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText, context);
  const handler = new context.exports.Handler();
  const state = { enabled: true, settings: { compressor: { enabled: true } } };
  const fills = [{ style: {} }, { style: {} }];
  const outputs = [{}, {}];
  handler.currentModalModuleNumber = 1;
  handler.compressorMeterDb = [-60, -60];
  handler.getActivePresetState = () => ({ modules: [state] });
  handler.modal = { querySelector(selector) {
    const index = selector.includes('output') ? 1 : 0;
    return { querySelector: part => part === 'i > b' ? fills[index] : outputs[index] };
  } };
  assert.equal(handler.getCompressorAnalysisModuleIndex(), 0);
  handler.renderModuleAnalysis([1, 0.5]);
  assert.notEqual(fills[0].style.height, '0%');
  state.settings.compressor.enabled = false;
  assert.equal(handler.getCompressorAnalysisModuleIndex(), null);
  // An in-flight native reply must not resurrect meters after OFF.
  handler.renderModuleAnalysis([1, 1]);
  for (const fill of fills) assert.equal(fill.style.height, '0%');
  for (const output of outputs) assert.equal(output.textContent, '−∞ dB');
  state.settings.compressor.enabled = true;
  handler.renderModuleAnalysis([0.5, 0.25]);
  assert.notEqual(fills[0].style.height, '0%');
  state.enabled = false;
  assert.equal(handler.getCompressorAnalysisModuleIndex(), null);
});
const glideView = transpile('../src/features/player/GlideView.ts', {
  './ParameterKnobView': knobView,
});
const catCatalog = JSON.parse(readFileSync(new URL('../assets/CatSynth.json', import.meta.url)));
const synthView = transpile('../src/features/player/SynthModuleView.ts', {
  '../../../assets/CatSynth.json': { default: catCatalog },
  './ParameterKnobView': knobView,
  './GlideView': glideView,
});
const settingsView = transpile('../src/features/player/ModuleSettingsView.ts', {
  './ParameterKnobView': knobView,
  './ModuleNoiseAmp': { createModuleNoiseButtonsMarkup: () => '' },
  '../../platform/runtime': { isDesktopRuntime: () => false },
  './GlideView': glideView,
  './ModuleEffectsView': {
    createModuleEffectCardsMarkup: () => '',
    createModuleChorusMarkup: () => '', createModuleCompressorMarkup: () => '',
    createModuleDelayMarkup: () => '', createModuleReverbMarkup: () => '',
    createModuleRotaryMarkup: () => '',
    readModuleChorusSettings: () => ({ enabled: false }),
    readModuleCompressorSettings: () => ({ enabled: false }),
    readModuleDelaySettings: () => ({ enabled: false }),
    readModuleReverbSettings: () => ({ enabled: false }),
    readModuleRotarySettings: () => ({ enabled: false }),
    readModuleCutoffEnvelopeSettings: () => ({ enabled: false }),
    readCutoffFilterType: () => 'lowpass2',
  },
  './PatternModulesView': { createArpeggiatorMarkup: () => '', readArpeggiatorSettings: () => ({ enabled: false }) },
  './TranceGateView': { createTranceGateMarkup: () => '', readTranceGateSettings: () => ({ enabled: false }) },
  '../audio/AudioOutputService': { createAudioRouteOptions: () => '' },
  './VelocityCurveView': {
    createVelocityCardMarkup: () => '',
    readVelocityLimit: (value) => Number.isFinite(Number(value)) ? Math.round(Math.min(127, Math.max(0, Number(value)))) : 127,
    readVelocityFloor: (settings) => Math.min(Number.isFinite(Number(settings.velocityLimit)) ? Number(settings.velocityLimit) : 127,
      Number.isFinite(Number(settings.velocityFloor)) ? Number(settings.velocityFloor) : 0),
  },
});
const appSettingsView = transpile('../src/features/player/AppSettingsView.ts', {
  './PlayerLayout': { mobilePlayer: true },
  './Appearance': { phoneAppearance: () => false },
  '../audio/AudioOutputService': audioOutput,
});

test('shared knob generates empty, half-full and full value bars with one common face', () => {
  for (const [value, progress, angle] of [[0, 0, -135], [.5, .5, 0], [1, 1, 135], [-1, 0, -135], [2, 1, 135], [NaN, 0, -135]]) {
    const markup = knobView.createParameterKnobMarkup(value, '<input type="range">');
    assert.match(markup, /class="module-envelope-knob"/);
    assert.match(markup, /class="module-envelope-knob__face" aria-hidden="true"><i><\/i><\/span>/);
    assert(markup.includes(`--knob-progress:${progress}`));
    assert(markup.includes(`--knob-angle:${angle}deg`));
  }
});

test('CatSynth renders each parameter once and uses the same knobs as the timbre editor', () => {
  const editor = new Window().document.createElement('div');
  editor.innerHTML = synthView.createSynthModuleMarkup({});
  for (const [index, spec] of catCatalog.controls.entries()) {
    const card = editor.querySelectorAll('[data-' + (spec.choices ? 'cat-choice' : 'synth-parameter') + '="cat' + index + '"]');
    assert.equal(card.length, 1, spec.name);
    assert.equal(card[0].getAttribute('aria-label'), spec.name);
    if (!spec.choices) assert(card[0].parentElement.querySelector('.module-envelope-knob__face'));
  }
  assert(editor.querySelector('[data-synth-parameter="holdMs"]'));
});

test('each synth section and each control have their own visible panel', () => {
  const editor = new Window().document.createElement('div');
  editor.innerHTML = synthView.createSynthModuleMarkup({});
  assert.deepEqual([...editor.querySelectorAll('.cat-section h3')].map(el => el.textContent), catCatalog.sections.slice(3).map(s => s.name));
  assert.equal(editor.querySelectorAll('.cat-control').length, catCatalog.controls.length + 1);
  assert.equal(editor.querySelectorAll('[data-cat-envelope]').length, 2);
});

test('Glide Sync follows one BPM beat without pattern divisions and preserves manual time', () => {
  const manual = glideView.createGlideCardMarkup({ glideMs: 450 }, 120);
  assert.match(manual, /data-module-glide-card/);
  assert.doesNotMatch(manual, /data-glide-power/, 'sem ON/OFF: 0 ms é o Glide desligado');
  assert.equal(glideView.readGlideMs({}), 0, 'módulos nascem com Glide em 0 ms');
  const order = (markup) => [...markup.matchAll(/<button[^>]*>([^<]+)<\/button>/g)].map(([, label]) => label);
  assert.equal(JSON.stringify(order(manual)), JSON.stringify(['Sync', 'Auto', 'Settings', 'Amp']),
    'nos timbres o antigo No Sens virou Amp, que abre a curva do amplificador');
  assert.equal(JSON.stringify(order(glideView.createGlideCardMarkup({}, 120, 'synth'))), JSON.stringify(['Sync', 'Auto', 'Settings', 'No Sens']),
    'o Synth continua com No Sens');
  assert.match(manual, /data-module-setting-action="open-amp"/, 'Amp abre a curva do amplificador');
  assert.match(glideView.createGlideCardMarkup({}, 120, 'synth'), /data-glide-no-sens aria-pressed="true"/, 'o Synth nasce com No Sens');
  assert.match(manual, /data-glide-sync aria-pressed="false">Sync/);
  assert.match(manual, /value="450" data-glide-time/);
  const synchronized = { glideMs: 450, glideSync: true, glideDivision: '1/8' };
  assert.equal(glideView.effectiveGlideMs(synchronized, 120), 500);
  assert.equal(glideView.effectiveGlideMs(synchronized, 60), 1000);
  const synchronizedMarkup = glideView.createGlideCardMarkup(synchronized, 120);
  assert.match(synchronizedMarkup, /value="120" data-glide-time data-glide-synced="true" disabled/);
  assert.match(synchronizedMarkup, /aria-valuetext="120 BPM"/);
  assert.doesNotMatch(synchronizedMarkup, /1\/8|Divisão/);
  const synth = glideView.createGlideCardMarkup(synchronized, 120, 'synth');
  assert.doesNotMatch(synth, /data-glide-power/);
  assert.match(synth, /data-synth-parameter="glideMs"/);
  assert.equal(glideView.readGlideMs(synchronized), 450, 'manual value remains stored while Sync is on');
});

test('modules 1 through 7 expose equal Velocity, Glide and Mod cards with LFO Pitch at 6.85 Hz by default', () => {
  const markup = settingsView.createModuleSettingsMarkup([], [], null, {}, 120, 2, '1+2');
  assert.match(markup, /data-module-mod-card/);
  assert.match(markup, /data-module-modulation-mode="lfo"\s+class="is-selected"/);
  assert.match(markup, /value="6.85"\s+data-module-modulation-rate/);
  assert.match(markup, /<output data-module-modulation-rate-value>6\.85 Hz<\/output>/);
  assert.doesNotMatch(markup, /<small>[^<]*Hz<\/small>/, 'sem texto solto embaixo de Mod');
  assert.match(markup, /data-module-setting-action="open-filter-velocity"/);
  const user = settingsView.createModuleModulationCardMarkup({ modulationMode: 'user', modulationRateHz: 12 });
  assert.match(user, /data-module-modulation-mode="user"\s+class="is-selected"/);
  assert.match(user, /data-module-modulation-rate[^>]*disabled/);
  // Tremolo: terceiro modo do SF2, com o mesmo Rate do LFO de pitch.
  assert.match(markup, /data-module-modulation-modes="4"/);
  assert.match(markup, /data-module-modulation-mode="tremolo"/);
  const tremolo = settingsView.createModuleModulationCardMarkup({ modulationMode: 'tremolo', modulationRateHz: 4 });
  assert.match(tremolo, /data-module-modulation-mode="tremolo"\s+class="is-selected"/);
  assert.match(tremolo, /<output data-module-modulation-rate-value>4\.00 Hz<\/output>/);
  // O nome inteiro fica dentro do botão: por isso o card perdeu o texto do topo.
  assert.match(tremolo, />Tremolo<\/button>/);
  assert.doesNotMatch(tremolo, /data-module-modulation-rate[^>]*disabled/, 'o Rate vale para o Tremolo');
  assert.equal(settingsView.moduleModulationEngineMode('user'), 0);
  assert.equal(settingsView.moduleModulationEngineMode('lfo'), 1);
  assert.equal(settingsView.moduleModulationEngineMode('tremolo'), 2);
  // O Synth não tem Tremolo próprio da roda: lá o card cai para o LFO.
  const synth = settingsView.createModuleModulationCardMarkup({ modulationMode: 'tremolo' }, 'synth');
  assert.match(synth, /data-module-modulation-modes="2"/);
  assert.doesNotMatch(synth, /tremolo/);
  assert.match(synth, /data-module-modulation-mode="lfo"\s+class="is-selected"/);
  const css = readFileSync(new URL('../src/styles.css', import.meta.url), 'utf8');
  assert.match(css, /\.module-settings-bottom-row:has\(\.module-mod-card\)[^{]*\{[^}]*repeat\(3, minmax\(0, 1fr\)\)/s);
});

test('A troca sem corte continua disponível no mobile, inclusive com uma preferência Lite antiga', () => {
  const app = appSettingsView.createAppSettingsMarkup(0, true, 'presets', false, 1, 'standard', true, false, true);
  assert.match(app, /data-setting="lite-mode"/);
  assert.match(app, /data-setting="seamless-preset-switching" checked/);
  assert.doesNotMatch(app, /data-setting="seamless-preset-switching"[^>]*disabled/);
  const lite = appSettingsView.createAppSettingsMarkup(0, false, 'presets', false, 1, 'standard', true, true, true);
  assert.match(lite, /data-setting="lite-mode" checked/);
  assert.doesNotMatch(lite, /data-setting="seamless-preset-switching"[^>]*disabled/);
  assert.doesNotMatch(app, /data-desktop-keyboard-midi-slot|data-keyboard-style/);
});

test('Buffer Size mostra o buffer em uso como o Mac (amostras e ms), sem detalhes do driver', () => {
  assert.deepEqual(Array.from(appSettingsView.BUFFER_SIZES), [64, 128, 256, 512]);
  const markup = appSettingsView.createAudioSettingsMarkup([], '', { pads: '1+2', effects: '1+2' }, 128, 48_000);
  assert.match(markup, /<option value="128" selected>128<\/option>/);
  assert.doesNotMatch(markup, /value="32"/);
  assert.match(markup, /Em uso: 128 amostras · 2\.67 ms/);
  assert.doesNotMatch(markup, /samples|latência/i);
});

test('Settings de áudio permite escolher as saídas de Metrônomo e Playlist', () => {
  const routing = { timbres: 'stereo:0', music: 'stereo:4', pads: 'stereo:0', effects: 'stereo:0', metronome: 'stereo:0' };
  const markup = appSettingsView.createAudioSettingsMarkup([{ id: 'x', name: 'Interface', channels: 8 }], 'x', routing, 256, 48_000);
  assert.match(markup, /data-audio-bus="metronome"/);
  assert.match(markup, /Saídas - Metrônomo/);
  assert.match(markup, /Saídas - Playlist/);
  const document = new Window().document;
  document.body.innerHTML = markup;
  const music = document.querySelector('[data-setting="audio-route"][data-audio-bus="music"]');
  assert(music && !music.disabled, 'a saída da Playlist pode ser alterada');
  assert.equal(music.querySelector('option[selected]')?.value, 'stereo:4', 'a Playlist exibe a saída 5+6 salva');
  assert([...music.options].some(option => option.value === 'mono:7'), 'a última saída mono está disponível');

  // Saídas - Módulos: mesmas opções das outras saídas, e a ordem da tela é a
  // mesma do HTML (Dispositivo/Buffer, Módulos/Playlist, Pads/Effects,
  // Metrônomo/Sample Rate).
  const timbres = /<select data-setting="audio-route" data-audio-bus="timbres">([\s\S]*?)<\/select>/.exec(markup);
  assert(timbres, 'Saídas - Módulos aparece');
  assert.match(markup, /Saídas - Módulos/);
  const pads = /<select data-setting="audio-route" data-audio-bus="pads">([\s\S]*?)<\/select>/.exec(markup);
  assert.equal(timbres[1].match(/<option/g).length, pads[1].match(/<option/g).length);
  const order = [...markup.matchAll(/data-(?:audio-route-field|setting)="([a-z-]+)"/g)]
    .map(([, name]) => name).filter((name) => name !== 'audio-route');
  assert.deepEqual(order, ['audio-input', 'audio-device', 'audio-input-channel', 'buffer-size', 'timbres', 'music', 'pads', 'effects', 'metronome', 'sample-rate']);

  const css = readFileSync(new URL('../src/styles.css', import.meta.url), 'utf8');
  assert.match(css, /\[data-audio-route-field="timbres"\] \{\s*grid-column: 1;\s*grid-row: 3;/);
  assert.match(css, /\[data-audio-route-field="metronome"\] \{\s*grid-column: 1;\s*grid-row: 5;/);
  assert.match(css, /--sample-rate \{\s*grid-column: 2;\s*grid-row: 5;/);
  assert.doesNotMatch(css, /audio-route-diagnostics/, 'o diagnóstico da rota saiu da tela');
});

test('a saída do módulo tem Padrão, que segue Saídas - Módulos', () => {
  const padrao = settingsView.createModuleSettingsMarkup([], [], null, {}, 120, 8, 'default');
  const select = /<select data-module-setting="audio-route">([\s\S]*?)<\/select>/.exec(padrao);
  assert(select, 'o módulo tem seletor de saída');
  assert.match(select[1], /<option value="default" selected>Padrão<\/option>/);
  // Padrão vem antes das saídas fixas, que continuam todas lá.
  const fonte = readFileSync(new URL('../src/features/player/ModuleSettingsView.ts', import.meta.url), 'utf8');
  const bloco = /<select data-module-setting="audio-route">([\s\S]*?)<\/select>/.exec(fonte)[1];
  assert(bloco.indexOf('value="default"') < bloco.indexOf('createAudioRouteOptions'));
  const saidas = audioOutput.createAudioRouteOptions(8, 'default');
  assert.equal(saidas.match(/<option/g).length, 12, 'as 12 saídas de uma placa de 8 canais');
  assert.doesNotMatch(saidas, /selected/, 'no Padrão nenhuma saída fixa fica marcada');
  assert.match(audioOutput.createAudioRouteOptions(8, 'mono:2'), /<option value="mono:2" selected>/);
  const fixa = /<select data-module-setting="audio-route">([\s\S]*?)<\/select>/
    .exec(settingsView.createModuleSettingsMarkup([], [], null, {}, 120, 8, 'mono:2'))[1];
  assert.doesNotMatch(fixa, /value="default" selected/);

  // Sem saída própria guardada, o módulo sai por onde Saídas - Módulos estiver.
  const player = readFileSync(new URL('../src/features/player/PlayerScreen.ts', import.meta.url), 'utf8');
  assert.match(player, /: this\.audioRouting\.timbres;/);
  assert.match(player, /if \(select\.value === 'default'\) \{[\s\S]{0,90}delete moduleState\.settings\.outputRoute;/);
  assert.match(player, /if \(bus === 'timbres'\) void this\.syncNativeEngine\(\);/);
  assert.doesNotMatch(player, /audio-route-diagnostics|audioRouteLog/, 'o diagnóstico da rota saiu da tela');
});

test('EQ starts with Low Shelf and High Shelf while preserving five bands', () => {
  const bands = settingsView.readModuleEqBands(undefined);
  assert.equal(bands.length, 5);
  assert.equal(bands[0].type, 'low-shelf');
  assert.equal(bands[4].type, 'high-shelf');
});

test('Velocity do filtro: nasce desligado em 100 Hz e trabalha do Cutoff dele até o Cutoff do Config', () => {
  assert.equal(settingsView.readFilterVelocityEnabled({}), false);
  assert.equal(settingsView.readFilterVelocityCutoffHz({}), 100);
  const column = settingsView.createFilterVelocityCutoffMarkup({});
  assert.match(column, /data-filter-velocity-power[^>]*aria-pressed="false"[^>]*>OFF<\/button>/);
  assert.match(column, /<output data-filter-velocity-cutoff-value>100 Hz<\/output>/);
  // O motor faz 20 Hz × (Cutoff/20)^(ponto/127): os pontos Soft viram expoentes
  // que começam em 100 Hz e terminam no Cutoff do Config (20 kHz).
  const engine = settingsView.filterVelocityEnginePoints([0, 16, 44, 84, 127], 100, 20_000);
  assert.deepEqual([...engine], [30, 42, 63, 94, 127]);
  const engineHz = (point, cutoff) => 20 * (cutoff / 20) ** (point / 127);
  assert(Math.abs(engineHz(engine[0], 20_000) / 100 - 1) < 0.05, 'a nota mais fraca fecha perto de 100 Hz');
  assert.equal(engineHz(engine[4], 20_000), 20_000, 'a mais forte abre até o Cutoff do Config');
  const at400 = settingsView.filterVelocityEnginePoints([0, 32, 64, 96, 127], 400, 2_000);
  assert(Math.abs(engineHz(at400[0], 2_000) / 400 - 1) < 0.05, 'com 400 Hz a curva começa em 400 Hz');
  assert.deepEqual([...settingsView.filterVelocityEnginePoints([0, 16, 44, 84, 127], 5_000, 2_000)], [127, 127, 127, 127, 127],
    'Cutoff do Velocity acima do Cutoff do Config: fica no Cutoff do Config');
  assert.match(settingsView.createModuleSettingsMarkup([], [], null, { filterVelocityEnabled: true }, 120, 2, '1+2'),
    /class="is-active" data-module-setting-action="open-filter-velocity"/, 'ligado, o botão Velocity do Cutoff acende');
});

test('EQ: a curva do shelf acompanha inclinação e ressonância', () => {
  const bands = settingsView.readModuleEqBands(undefined);
  assert.equal(bands[0].q, 1);
  assert.equal(bands[4].q, 1);
  bands[4].gain = 12;
  const standard = settingsView.createEqCurve(bands, 420, 170);
  bands[4].q = 0.5;
  assert.notEqual(settingsView.createEqCurve(bands, 420, 170), standard, 'Q abaixo de 1 suaviza o shelf desenhado');
  bands[4].q = 4;
  assert.notEqual(settingsView.createEqCurve(bands, 420, 170), standard, 'Q acima de 1 aumenta a ressonância do shelf');
});

test('Param clips every preview inside its available grid row', () => {
  const css = readFileSync(new URL('../src/styles.css', import.meta.url), 'utf8');
  assert.match(css, /\.player-modal--module-settings \.module-settings-panel\s*\{[^}]*grid-template-rows: auto auto minmax\(0, 1fr\) auto;[^}]*overflow: hidden;/s);
  assert.match(css, /\.module-effect-controls--chorus\s*\{[^}]*grid-template-columns: repeat\(3, minmax\(0, 1fr\)\);/s);
  assert.match(css, /\.module-effect-controls--lofi\s*\{[^}]*grid-template-columns: repeat\(3, minmax\(0, 1fr\)\);/s);
  assert.match(css, /\.module-reverb-page\s*\{[^}]*grid-template-rows: auto minmax\(0, 1fr\);/s);
  assert.match(css, /\.module-delay-page\s*\{[^}]*grid-template-rows: auto minmax\(0, 1fr\);/s);
  assert.match(css, /\.module-delay-editor__divisions\s*\{[^}]*grid-template-columns: repeat\(8, minmax\(0, 1fr\)\);/s);
  // O editor perdeu o cabeçalho interno: o título já está no alto da janela.
  assert.match(css, /\.trance-gate-editor\s*\{[^}]*grid-template-rows: auto minmax\(0, 1fr\) minmax\(0, \.85fr\);/s);
  const tranceGateView = readFileSync(new URL('../src/features/player/TranceGateView.ts', import.meta.url), 'utf8');
  assert.doesNotMatch(tranceGateView, /pattern-editor__header/);
  assert.match(css, /\.trance-gate-editor \.pattern-knob \.module-effect-knob__face\s*\{[^}]*width: min\(52px, 7vh\);[^}]*height: min\(52px, 7vh\);/s);
  assert.match(css, /\.player-modal--module-settings :is\(\s*\.module-eq-preview,[\s\S]*?max-height: 100%;/);
  assert.match(css, /html\[data-runtime="desktop"\] \.player-screen--tablet \.player-presets--combined\s*\{[^}]*grid-template-rows:/s);
});

test('factory modules use the saved instrument and B3 settings, and the Synth starts with the saved Sine moog patch', () => {
  const factory = JSON.parse(readFileSync(new URL('../assets/ModuleFactory.json', import.meta.url)));
  for (const [group, expected] of [[factory.instrument, 270], [factory.organ, 35]]) {
    assert.equal(group.settings.releaseMs, expected);
    assert.equal(group.apple.envelope.releaseMs, expected);
    assert.equal(group.settings.filterVelocityEnabled, false);
    assert.equal(group.apple.tone.velocityEnabled, false);
  }
  const sound = synthView.factorySynthPreset(1);
  assert.deepEqual(Array.from(sound.catPatch), catCatalog.presets[0].values);
  assert.equal(catCatalog.presets[0].name, 'Sine moog');
  assert.equal(sound.voiceMode, 'mono');
  assert.deepEqual([sound.catPatch[2], sound.catPatch[6], sound.catPatch[10]], [-12, 0, 12]);
  assert.equal(sound.holdMs, 15000);
  assert.equal(synthView.readSynthSettings({ catPatch: sound.catPatch }).holdMs, 0);
  assert.equal(synthView.readSynthSettings({}).holdMs, sound.holdMs);
});

test('Reverb preview shows the selected convolution IR and the shared Mix knob', () => {
  const effects = transpile('../src/features/player/ModuleEffectsView.ts', { './ParameterKnobView': knobView, './PlayerLayout': { mobilePlayer: true } });
  const markup = effects.createModuleEffectCardsMarkup({ reverb: { decay: 20, dampen: 0, size: 50, mix: 100 } }, 120);
  const preview = markup.match(/<div class="module-reverb-preview"[^>]*>([\s\S]*?)<\/div>/)[1];
  const knobs = [...preview.matchAll(/class="module-envelope-knob" style="--knob-angle:[^;]*;--knob-progress:([^"]+)"/g)];
  assert.deepEqual(knobs.map(([, progress]) => Number(progress)), [1]);
  assert.equal([...preview.matchAll(/class="module-envelope-knob__face" aria-hidden="true"><i><\/i><\/span>/g)].length, 1);
  assert.doesNotMatch(preview, /<input|<span class="module-effect-preview-knob"[^>]*><i/);
  assert.match(preview, /module-reverb-preview__impulse/);
  assert.match(preview, /<strong>Room 1<\/strong><small>IR<\/small>/);
  assert(preview.includes('<small>Mix</small>'));
  const css = readFileSync(new URL('../src/styles.css', import.meta.url), 'utf8');
  assert(!css.includes('.module-effect-preview-knob > i'));
  assert.match(css, /\.module-effect-preview-knob \.module-envelope-knob\s*\{[^}]*pointer-events: none;/);
});

test('knobs update the common value bar, label and assistive text on input', () => {
  const doc = new Window().document;
  const editor = doc.createElement('div');
  editor.innerHTML = synthView.createSynthModuleMarkup({});
  for (const position of [0, 50, 100]) {
    const input = editor.querySelector('[data-synth-parameter="cat3"]');
    input.value = String(position);
    assert.equal(synthView.updateSynthRangeOutput(input), position);
    const knob = input.closest('.module-envelope-knob');
    assert.equal(Number(knob.style.getPropertyValue('--knob-progress')), (position + 100) / 200);
    // Fine em cents, como o Swift.
    assert.equal(input.closest('article').querySelector('output').value, position + ' cents');
    assert.equal(input.getAttribute('aria-valuetext'), position + ' cents');
  }
});

test('the three oscillator levels and tunings are independent', () => {
  const sound = synthView.factorySynthPreset(1);
  for (const [index, value] of [[1, .25], [5, 0], [9, .5], [2, -12], [6, 12], [10, 24]]) {
    const previous = [...sound.catPatch];
    synthView.writeSynthParameter(sound, 'cat' + index, value);
    previous[index] = value;
    assert.deepEqual(Array.from(sound.catPatch), previous);
  }
});

test('old synth settings open the new first patch and current patches round-trip', () => {
  const sound = synthView.readSynthSettings({ oscillatorMix: 60 });
  assert.deepEqual(Array.from(sound.catPatch), catCatalog.presets[0].values);
  synthView.writeSynthParameter(sound, 'cat2', 12);
  assert.equal(JSON.stringify(synthView.readSynthSettings(JSON.parse(JSON.stringify(sound)))), JSON.stringify(sound));
});

test('changing Release in Config or the Synth changes the same milliseconds', () => {
  const sound = synthView.factorySynthPreset(1);
  synthView.setSynthEnvelopeValue(sound, 'releaseMs', 300);
  assert.equal(sound.catPatch[21], .3);
  const editor = new Window().document.createElement('div');
  editor.innerHTML = synthView.createSynthModuleMarkup(sound);
  const slider = editor.querySelector('[data-synth-parameter="cat21"]');
  assert.equal(slider.value, '300');
  slider.value = '310';
  synthView.writeSynthParameter(sound, 'cat21', synthView.updateSynthRangeOutput(slider));
  assert.equal(synthView.synthEnvelope(sound).releaseMs, 310);
  assert.equal(slider.getAttribute('aria-valuetext'), '310 ms');
  const cutoff = editor.querySelector('[data-synth-parameter="cat13"]');
  cutoff.value = '500';
  assert(Math.abs(synthView.updateSynthRangeOutput(cutoff) - Math.sqrt(20 * 18000)) < .001);
});

test('only the selected CatSynth preset is highlighted', () => {
  const editor = new Window().document.createElement('div');
  for (const i of [1, 4, 8]) {
    editor.innerHTML = synthView.createSynthModuleMarkup({}, [], i);
    const active = editor.querySelectorAll('button[aria-pressed="true"]');
    assert.equal(active.length, 1);
    assert.equal(active[0].querySelector('.synth-preset-button__label').textContent, catCatalog.presets[i - 1].name);
  }
});

test('Vibes has Rate, microtonal Amount and an independently switched vinyl-noise level', () => {
  const effects = transpile('../src/features/player/ModuleEffectsView.ts', { './ParameterKnobView': knobView, './PlayerLayout': { mobilePlayer: true } });
  const settings = effects.readModuleLoFiSettings({ enabled: true, rateHz: 2.5, amountSemitones: 0, vinylEnabled: false, noiseDb: -18 });
  assert.equal(settings.enabled, true);
  assert.equal(settings.rateHz, 2.5);
  assert.equal(settings.amountSemitones, 0);
  assert.equal(settings.vinylEnabled, false);
  assert.equal(settings.noiseDb, -18);
  const markup = effects.createModuleLoFiMarkup({ lofi: settings });
  assert.match(markup, /min="0\.05" max="8"[^>]*data-module-effect-control="rateHz"/);
  assert.match(markup, /min="0" max="1"[^>]*data-module-effect-control="amountSemitones"/);
  assert.match(markup, /min="-36" max="0"[^>]*data-module-effect-control="noiseDb"/);
  assert.match(markup, /data-module-vibes-vinyl[^>]*aria-pressed="false"[^>]*>OFF<\/button>/);
  // Amount em cents com uma casa, como o Swift ("%.1f cents").
  assert.match(markup, />0\.0 cents<\/output>/);
  assert.doesNotMatch(markup, /Bits|bitDepth|sampleRateHz|data-module-effect-control="mix"/);
  assert.equal(effects.formatModuleEffectValue('lofi', 'amountSemitones', 0.37), '37.0 cents');
  assert.equal(effects.formatModuleEffectValue('lofi', 'amountSemitones', 1), '100.0 cents');
  assert.equal(effects.formatModuleEffectValue('lofi', 'noiseDb', -18), '-18.0 dB');
});

test('custom preset names are displayed as text and untouched slots retain their factory names', () => {
  const editor = new Window().document.createElement('div');
  editor.innerHTML = synthView.createSynthModuleMarkup({}, [], 1, 120, ['Lead', '<Azul & Rosa>']);
  const buttons = [...editor.querySelectorAll('[data-synth-preset]')];
  // Visual dos presets da tela principal: número e nome, o nome sempre como texto.
  const label = (button) => button.querySelector('.synth-preset-button__label');
  assert.equal(buttons[1].querySelector('.synth-preset-button__number').textContent, '02');
  assert.equal(label(buttons[1]).textContent, '<Azul & Rosa>');
  assert.equal(label(buttons[1]).childElementCount, 0);
  assert.equal(label(buttons[2]).textContent, catCatalog.presets[2].name);
});

function synthPresetHandler(document, names) {
  const source = readFileSync(new URL('../src/features/player/PlayerScreen.ts', import.meta.url), 'utf8');
  const ast = ts.createSourceFile('PlayerScreen.ts', source, ts.ScriptTarget.Latest, true);
  const player = ast.statements.find(node => ts.isClassDeclaration(node) && node.name?.text === 'PlayerScreen');
  const methods = player.members.filter(node => ts.isMethodDeclaration(node) && names.includes(node.name.getText(ast)));
  const context = { exports: {}, document, ...synthView, mobilePlayer: true, desktopPlayer: false,
    isRecord: value => value !== null && typeof value === 'object',
    boundedNumber: (value, min, max, fallback) => Math.max(min, Math.min(max, value ?? fallback)) };
  vm.runInNewContext(ts.transpileModule('export class Handler {' + methods.map(node => node.getText(ast)).join('\n') + '}', {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText, context);
  return new context.exports.Handler();
}

test('a synth preset color previews before Save and survives rendering the saved session', () => {
  const document = new Window().document;
  const editor = document.createElement('div');
  const { presetColors } = catCatalog;
  const defaults = Array.from(synthView.readSynthPresetColors([null, -1, 99]));
  assert.deepEqual(defaults, catCatalog.presets.map(preset => preset.color));
  const module = { settings: { synthActivePreset: 1, synth: { holdMs: 37 } } };
  const handler = synthPresetHandler(document, ['commitSynthPresetName', 'synthPresetNames']);
  handler.getActivePresetState = () => ({ modules: { 7: module } });
  let saved;
  handler.schedulePlayerStateSave = () => { saved = JSON.stringify(module.settings); };

  const slot = 2;
  const name = catCatalog.presets[slot - 1].name;
  editor.innerHTML = synthView.createSynthPresetAppearance(name, defaults[slot - 1]);
  const swatches = [...editor.querySelectorAll('input[type=radio]')];
  assert.deepEqual(swatches.map(input => input.getAttribute('aria-label')), presetColors.map(color => color.name));
  assert.equal(swatches[slot - 1].checked, true);
  swatches[6].checked = true;
  editor.querySelector('[data-synth-preset-name-input]').value = '<Meu preset>';
  synthView.updateSynthPresetPreview(editor, name);
  assert.equal(editor.querySelector('output').textContent, '<Meu preset>');
  assert.equal(editor.querySelector('output').style.getPropertyValue('--synth-accent'), presetColors[6].hex);
  assert.equal(editor.querySelector('[data-synth-color-name]').textContent, presetColors[6].name);
  assert.equal(saved, undefined);
  handler.commitSynthPresetName(editor, slot);

  const restored = JSON.parse(saved);
  assert.equal(restored.synthActivePreset, 1);
  assert.deepEqual(restored.synth, { holdMs: 37 });
  assert.deepEqual(restored.synthPresetColors, defaults.map((v, i) => i === slot - 1 ? 6 : v));
  editor.innerHTML = synthView.createSynthModuleMarkup({}, [], restored.synthActivePreset, 120, restored.synthPresetNames, 0, restored.synthPresetColors);
  const button = editor.querySelector('[data-synth-preset="2"]');
  assert.equal(button.getAttribute('aria-pressed'), 'false');
  assert.equal(button.style.getPropertyValue('--synth-accent'), presetColors[6].hex);
  assert.equal(button.querySelector('.synth-preset-button__label').textContent, '<Meu preset>');
});

test('saving and confirming a factory reset changes only the chosen Bronze Synth preset', () => {
  const document = new Window().document;
  const modal = document.createElement('div');
  modal.innerHTML = '<div class="player-modal__surface"></div>';
  document.body.append(modal);
  const handler = synthPresetHandler(document, ['commitSynthPresetName', 'persistActiveSynthPreset', 'synthPresetSlots',
    'synthPresetNames', 'showSynthPresetResetConfirmation', 'resetSynthPresetToFactory']);
  const settings = synthView.factorySynthBankSettings();
  const module = { settings };
  handler.getActivePresetState = () => ({ modules: { 7: module } });
  let disk, syncs = 0;
  handler.schedulePlayerStateSave = () => { disk = JSON.stringify(settings); };
  handler.scheduleNativeEngineSync = () => { syncs++; };
  handler.renderSynthEditor = handler.setStatus = () => {};
  settings.synthActivePreset = 2;
  settings.synth = synthView.factorySynthPreset(2);
  settings.synth.catPatch[13] = 2840;
  settings.synth.holdMs = 1234;
  const identity = document.createElement('div');
  identity.innerHTML = synthView.createSynthPresetAppearance('Meu baixo', 7);
  handler.commitSynthPresetName(identity, 2);
  const saved = JSON.parse(disk);
  assert.equal(saved.synthPresets[1].catPatch[13], 2840);
  assert.equal(saved.synthPresets[1].holdMs, 1234);
  assert.equal(saved.synthPresetNames[1], 'Meu baixo');
  assert.equal(saved.synthPresetColors[1], 7);
  settings.synthPresets[2].catPatch[13] = 4321;
  settings.synthPresetNames[2] = 'Outra corda';
  settings.synthPresetColors[2] = 6;
  const before = JSON.stringify(settings);
  const choose = action => modal.querySelector('[data-synth-reset-choice="' + action + '"]').click();
  handler.showSynthPresetResetConfirmation(modal);
  assert.match(modal.querySelector('[role=alertdialog]').textContent, /Meu baixo/);
  choose('cancel');
  assert.equal(JSON.stringify(settings), before);
  assert.equal(syncs, 0);
  handler.showSynthPresetResetConfirmation(modal);
  choose('confirm');
  const restored = JSON.parse(disk);
  const original = JSON.parse(before);
  const factory = JSON.parse(JSON.stringify(synthView.factorySynthBankSettings()));
  for (const key of ['synthPresets', 'synthPresetNames', 'synthPresetColors']) {
    original[key][1] = factory[key][1];
    assert.deepEqual(restored[key], original[key], key);
  }
  assert.deepEqual(restored.synth, factory.synthPresets[1]);
  assert.equal(restored.holdMs, factory.synthPresets[1].holdMs);
  assert.equal(syncs, 1);
  handler.showSynthPresetResetConfirmation(modal);
  settings.synthActivePreset = 3;
  settings.synth = synthView.readSynthSettings(settings.synthPresets[2]);
  const other = JSON.stringify(settings);
  choose('confirm');
  assert.equal(JSON.stringify(settings), other);
  assert.equal(syncs, 1);
});

test('Synth retains its Chorus shortcut and its patch voice-mode selector', () => {
  const editor = new Window().document.createElement('div');
  editor.innerHTML = synthView.createSynthModuleMarkup({});
  const mode = editor.querySelector('[data-cat-choice="cat33"]');
  assert.equal(mode.getAttribute('role'), 'radiogroup');
  assert.deepEqual([...mode.querySelectorAll('label')].map(option => option.textContent), ['Poly', 'Mono']);
  const choices = [...mode.querySelectorAll('input[type="radio"]')];
  assert.deepEqual(choices.map(option => option.value), ['0', '1']);
  assert.equal(choices.filter(option => option.checked).length, 1);
  const effects = transpile('../src/features/player/ModuleEffectsView.ts', { './ParameterKnobView': knobView, './PlayerLayout': { mobilePlayer: true } });
  const shortcuts = effects.createModuleEffectCardsMarkup({}, 120, 'synth');
  // O compressor não tem prévia em lugar nenhum e o Chorus fica abaixo dele.
  assert.doesNotMatch(shortcuts, /module-compressor-preview/);
  assert.doesNotMatch(shortcuts, /open-synth/);
  assert.match(shortcuts, /open-compressor">Compressor<\/button>\s*<button[^>]*open-chorus">Chorus<\/button>/);
});

test('common knobs retain the dynamic fill and synth presets show their color with a distinct selection outline', () => {
  const css = readFileSync(new URL('../src/styles.css', import.meta.url), 'utf8');
  assert.match(css, /\.player-output-knob__face::before,\s*\.module-envelope-knob__face::before,\s*\.module-effect-knob__face::before,\s*\.knob-focus__face::before\s*\{[\s\S]*?conic-gradient\([\s\S]*?var\(--knob-progress, 0\) \* 1turn\)/);
  // Synth-specific layout sizing is allowed, but its knob face must stay shared.
  const selectors = [...css.matchAll(/([^{}]+)\{/g)].map(([, selector]) => selector.trim());
  assert(!selectors.some((selector) => selector.includes('synth') && /knob[^\s,]*__face/.test(selector)));
  assert.match(css, /\.cat-presets button\[data-synth-preset\],[^{}]*\.synth-preset-preview\s*\{[^}]*background:[^}]*var\(--synth-tint\)/);
  assert.match(css, /\.cat-presets button\[aria-pressed="true"\]\s*\{[^}]*box-shadow:[^}]*white/);
  assert.match(css, /\.player-preset-button\.is-selected::after\s*\{[^}]*conic-gradient[^}]*animation: preset-rim-rotation/);
  assert.match(css, /bank-button\[data-action="show-bank"\]\.is-selected\s*\{[^}]*border: 2px solid white/);
  assert.match(css, /@keyframes active-page-selection-pulse\s*\{[\s\S]*?filter: brightness\(1\.32\) saturate\(1\.12\)/);
});

test('both native hosts forward the full CatSynth patch and Hold to the same engine', () => {
  const source = path => readFileSync(new URL(path, import.meta.url), 'utf8');
  assert.match(source('../android/app/src/main/java/com/hookdeveloper/hookkeys/HookKeysNativePlugin.java'), /nativeConfigureSynthOptions\(floatArray\(patch, 34, Float.NaN\), call.getFloat\("holdMs"/);
  assert.match(source('../android/app/src/main/cpp/HookKeysNativeBridge.cpp'), /GetFloatArrayRegion\(patch, 0,[^;]*config.patch.data\(\)/);
  assert.match(source('../ios/App/App/BronzeNativeAppModel.swift'), /configureCatSynth\(sound.catPatch.map[^\n]+holdMs/);
  assert.match(source('../native-engine/src/NativeEngineRuntime.cpp'), /make_unique<CatSynthModule>/);
});

test('time and pitch controls clamp at the CatSynth limits', () => {
  const sound = synthView.factorySynthPreset(1);
  for (const [key, value, result] of [['cat2', 36, 24], ['cat6', -36, -24], ['cat30', 2, .8], ['cat3', -150, -100]]) {
    synthView.writeSynthParameter(sound, key, value);
    assert.equal(sound.catPatch[+key.slice(3)], result);
  }
  assert.equal(sound.glideMs, 800);
});

test('editing one envelope only changes its own graph', () => {
  const editor = new Window().document.createElement('div');
  const sound = synthView.factorySynthPreset(1);
  editor.innerHTML = synthView.createSynthModuleMarkup(sound);
  const [amp, filter] = editor.querySelectorAll('[data-cat-envelope]');
  const ampBefore = amp.getAttribute('points'), filterBefore = filter.getAttribute('points');
  synthView.setSynthEnvelopeValue(sound, 'holdMs', 950);
  synthView.updateSynthEnvelopeGraph(editor, sound);
  assert.notEqual(amp.getAttribute('points'), ampBefore);
  assert.equal(filter.getAttribute('points'), filterBefore);
});

test('eight editable factory patches match the bank without mutating its source', () => {
  assert.equal(synthView.SYNTH_PRESET_COUNT, 8);
  for (const [i, preset] of catCatalog.presets.entries()) {
    const sound = synthView.factorySynthPreset(i + 1);
    assert.deepEqual(Array.from(sound.catPatch), preset.values);
    assert.equal(sound.holdMs, preset.holdMs);
    sound.catPatch[1] = -1;
    assert.equal(synthView.factorySynthPreset(i + 1).catPatch[1], preset.values[1]);
  }
});

test('a previous synth bank is replaced once across active sound, slots and button appearance', () => {
  const old = { synth: synthView.factorySynthPreset(7), synthPresets: [], synthActivePreset: 7,
    synthPresetNames: ['Old sound'], synthPresetColors: [7], outputRoute: '3+4' };
  const settings = { ...old };
  synthView.restoreSynthBank(settings, old);
  assert.deepEqual(Array.from(settings.synth.catPatch), catCatalog.presets[0].values);
  assert.deepEqual(Array.from(settings.synthPresetNames), catCatalog.presets.map(p => p.name));
  assert.deepEqual(Array.from(settings.synthPresetColors), catCatalog.presets.map(p => p.color));
  assert.deepEqual(Array.from(settings.synthPresets, p => Array.from(p.catPatch)), catCatalog.presets.map(p => p.values));
  assert.equal(settings.synthActivePreset, 1);
  assert.equal(settings.outputRoute, '3+4');
  settings.synthPresetNames[2] = 'Meu lead';
  settings.synth = synthView.factorySynthPreset(3);
  settings.synthActivePreset = 3;
  const next = { ...settings };
  synthView.restoreSynthBank(next, settings);
  assert.equal(next.synthPresetNames[2], 'Meu lead');
  assert.equal(next.synthActivePreset, 3);
  assert.deepEqual(Array.from(next.synth.catPatch), catCatalog.presets[2].values);
});

test('Velocity limit remains in Config beside Cutoff for timbres and Synth', () => {
  const markup = settingsView.createModuleSettingsMarkup([], [], null, { velocityLimit: 100 }, 120, 2, '1+2');
  assert.match(markup, /module-envelope-grid[\s\S]*?data-module-cutoff[\s\S]*?data-module-velocity-limit-card/,
    'Limite Velocity fica na página Envelope, logo depois do Cutoff');
  // O Config virou páginas: o topo e o rodapé ficam, o miolo troca.
  assert.match(markup, /data-module-settings-page="envelope"[^>]*class="is-selected"/);
  assert.match(markup, /data-module-settings-page="eq"[\s\S]*?data-module-settings-page="delay"/);
  assert.doesNotMatch(markup, /data-module-setting-action="reset-module"/, 'o Reset do módulo saiu');
  assert.doesNotMatch(markup.slice(markup.indexOf('module-settings-bottom-row')), /data-module-velocity-limit/,
    'a linha do Velocity não tem o Limite');
  assert.match(markup, /value="100"\s+data-module-velocity-limit/);
  // Slider vertical com duas alças: topo (Limite) e piso, que nasce em 0.
  assert.match(markup, /data-velocity-range[\s\S]*?value="0"\s+data-module-velocity-floor/);
  assert.match(settingsView.createModuleSettingsMarkup([], [], null, { velocityLimit: 100, velocityFloor: 30 }, 120, 2, '1+2'),
    /value="30"\s+data-module-velocity-floor/, 'o piso salvo volta no slider');
  assert.match(settingsView.createModuleSettingsMarkup([], [], null, {}, 120, 2, '1+2'), /value="127"\s+data-module-velocity-limit/, 'Limite Velocity nasce em 127');
  const synthParam = settingsView.createModuleSettingsMarkup([], [], null, {}, 120, 2, '1+2', 'synth');
  assert.match(synthParam, /data-module-velocity-limit/);
  assert.match(synthParam, /data-module-settings-page="general"[^>]*class="is-selected"/);
  assert.doesNotMatch(synthParam, /data-module-sustain|data-module-settings-page="envelope"/);
  const normalModule = settingsView.createModuleSettingsMarkup(
    [], [], null, {}, 120, 2, '1+2', 'chorus', 'envelope');
  assert.doesNotMatch(normalModule, /data-module-settings-mode|is-default-mode/);
  assert.match(normalModule, /data-module-setting-action="open-polyphony"/);
});

test('Bronze Synth alterna só os osciladores e mantém os parâmetros comuns no lugar', () => {
  const editor = new Window().document.createElement('div');
  editor.innerHTML = synthView.createSynthModuleMarkup({}, [], 3, 120, [], 2);
  assert.equal(synthView.SYNTH_NAME, 'Bronze Synth');
  assert.deepEqual(Array.from(editor.querySelectorAll('[data-synth-page]'), b => b.textContent), ['OSC 1', 'OSC 2', 'OSC 3']);
  assert.equal(editor.querySelector('[aria-current="page"]').dataset.synthPage, '2');
  const common = [...editor.querySelectorAll('.cat-section h3')].map(title => title.parentElement);
  assert.equal(common.length, 5);
  const filter = common[0].querySelector('[data-synth-parameter]');
  filter.value = '351';
  for (let i = 0; i < 3; i++) {
    assert.equal(synthView.selectSynthPage(editor, i), true);
    assert.ok(common.every(section => editor.contains(section) && !section.closest('[hidden]')));
    assert.equal(common[0].querySelector('[data-synth-parameter]'), filter);
    assert.equal(filter.value, '351');
    const sections = editor.querySelectorAll('[data-synth-section]:not([hidden])');
    assert.equal(sections.length, 1);
    assert.equal(sections[0].dataset.synthSection, String(i));
    assert.equal(sections[0].id, editor.querySelector('[aria-current="page"]').getAttribute('aria-controls'));
    assert.equal(editor.querySelector('[data-synth-preset][aria-pressed="true"]').dataset.synthPreset, '3');
  }
  for (const invalid of [-1, 3, 99]) assert.equal(synthView.selectSynthPage(editor, invalid), false);
  editor.innerHTML = synthView.createSynthModuleMarkup({}, [], 1, 120, [], 7);
  assert.equal(editor.querySelector('[aria-current="page"]').dataset.synthPage, '0');
});
