import assert from 'node:assert/strict';
import { build } from 'esbuild';
import { readFileSync } from 'node:fs';
import { Window } from 'happy-dom';

const compiled = await build({ entryPoints: ['src/app/HookKeysApp.ts'], bundle: true, write: false,
  format: 'iife', globalName: 'HookApp', platform: 'browser' });
const window = new Window({ url: 'http://localhost', settings: { enableJavaScriptEvaluation: true } });
window.eval(compiled.outputFiles[0].text);
const root = window.document.createElement('div');
window.document.body.append(root);
const app = new window.HookApp.HookKeysApp(root);
const frames = [], timers = [];
window.requestAnimationFrame = callback => { frames.push(callback); return frames.length; };
window.setTimeout = (callback, delay) => { timers.push({ callback, delay }); return timers.length; };
const flush = () => new Promise(resolve => setImmediate(resolve));
try {
  for (const reduced of [false, true]) {
    window.matchMedia = () => ({ matches: reduced });
    let ready;
    let finished = false;
    const loading = app.playOctaveTransition('enter', undefined, new Promise(resolve => { ready = resolve; })).then(() => { finished = true; });
    frames.shift()(0);
    assert.equal(timers[0].delay, 3000, 'minimum 3 seconds, including reduced motion');
    timers.shift().callback();
    await flush();
    assert(!finished && window.document.querySelector('[data-octave-transition]'), 'slow loading remains covered beyond 3 seconds');
    ready(); await flush();
    timers.shift().callback(); await loading;
    assert(!window.document.querySelector('[data-octave-transition]'));
    const exit = app.playOctaveTransition('exit');
    frames.shift()(0);
    assert.equal(timers[0].delay, 6000, 'logout also lasts 6 seconds');
    timers.shift().callback(); await exit;
  }
  const stubs = new Map([
    ['PlayerScreen.ts', `export class PlayerScreen {
      constructor(root, account, logout, remote, state, backup, owner) {
        this.root = root; window.loadedOwner = owner;
      }
      mount() { window.startupSteps.push('mount'); this.root.textContent = 'PLAYER'; }
      waitUntilReady() { return window.engineReady; }
      async activateLiveMidi() {
        window.startupSteps.push('midi'); await window.midiReady;
        window.startupSteps.push('midi-ready');
      }
      destroy() {}
    }`],
    ['PlayerStateService.ts', 'export class PlayerStateService {}'],
    ['PlayerBackupService.ts', 'export class PlayerBackupService {}'],
    ['orientationTransition.ts', `export function coverOrientationChange() {
      const cover = document.createElement('div');
      cover.className = 'orientation-transition-cover';
      document.body.append(cover); return cover;
    }
    export async function prepareScreenOrientation(mode) { window.startupSteps.push(mode); }
    export async function nextPaint() {}`],
  ]);
  const sequenced = await build({ entryPoints: ['src/app/HookKeysApp.ts'], bundle: true, write: false,
    format: 'iife', globalName: 'SequencedHookApp', platform: 'browser', plugins: [{
      name: 'startup-dependencies', setup(builder) {
        builder.onLoad({ filter: /\.ts$/ }, args => {
          const contents = stubs.get(args.path.split(/[\\/]/).pop());
          return contents === undefined ? undefined : { contents, loader: 'ts' };
        });
      },
    }] });
  window.eval(sequenced.outputFiles[0].text);
  window.fetch = async () => assert.fail('A inicialização deve funcionar sem rede');
  const barrier = () => {
    let resolve, reject;
    const promise = new Promise((done, fail) => { resolve = done; reject = fail; });
    return { promise, resolve, reject };
  };
  for (const scenario of ['existing', 'legacy', 'error']) {
    window.startupSteps = [];
    const engine = barrier(), loading = barrier(), midi = barrier();
    window.engineReady = engine.promise;
    window.midiReady = midi.promise;
    window.localStorage.clear();
    const expectedOwner = scenario === 'error' ? 'device-local' : 'local-user@example.invalid';
    if (scenario === 'existing') window.localStorage.setItem('bronze.mobile.storageOwner', expectedOwner);
    if (scenario === 'legacy') window.localStorage.setItem('orangekey.session', JSON.stringify({
      token: 'cached', account: { email: expectedOwner },
    }));
    const sequenceApp = new window.SequencedHookApp.HookKeysApp(root);
    sequenceApp.playOctaveTransition = async (_direction, swap, readiness) => {
      window.startupSteps.push('loading');
      const overlay = window.document.createElement('div');
      overlay.dataset.octaveTransition = '';
      window.document.body.append(overlay);
      sequenceApp.octaveTransition = overlay;
      await readiness; await loading.promise;
      assert(window.document.querySelector('.orientation-transition-cover--startup'),
        'black cover survives until the loading hands over to the player');
      swap?.();
      window.startupSteps.push('player');
      assert(overlay.isConnected, 'loading fades over the player, never over a black frame');
      overlay.remove();
      window.startupSteps.push('loading-finished');
    };
    const startup = sequenceApp.start();
    await flush();
    const screen = root.querySelector('#screen-root');
    const cover = window.document.querySelector('.orientation-transition-cover--startup');
    assert(cover?.isConnected, 'player stays behind the black cover during loading');
    assert.equal(screen.inert, true, 'hidden player cannot receive focus or touches');
    assert.equal(screen.textContent, 'PLAYER', 'player can prepare its layout behind the cover');
    assert.equal(window.loadedOwner, expectedOwner);
    assert.equal(window.localStorage.getItem('bronze.mobile.storageOwner'), expectedOwner);
    if (scenario === 'error') {
      engine.reject(new Error('Engine failed'));
      await startup;
      assert(window.document.querySelector('.startup-error'), 'failure shows the error instead of the player');
      assert(!cover.isConnected);
      assert.equal(screen.inert, false);
      sequenceApp.octaveTransition.remove();
      continue;
    }
    engine.resolve(); loading.resolve(); await flush();
    // Igual ao app da loja: sem "Bem Vindo", o carregamento mostra o player direto.
    assert(!cover.isConnected, 'loading reveals the prepared player directly, without a black frame');
    assert.equal(screen.inert, false, 'the visible player is ready while native MIDI finishes activating');
    assert(window.startupSteps.includes('midi'), 'MIDI activation starts after the loading transition');
    assert(!window.document.querySelector('[data-welcome-transition]'), 'no welcome screen, like the Mac/iPad');
    midi.resolve(); await startup;
    assert.equal(screen.inert, false);
    assert.deepEqual(window.startupSteps, ['tablet', 'mount', 'loading', 'player',
      'loading-finished', 'midi', 'midi-ready']);
    assert(!cover.isConnected, 'the startup cover cannot return after the loading fade');
  }
  const css = readFileSync(new URL('../src/styles.css', import.meta.url), 'utf8');
  assert.match(css, /\.orientation-transition-cover--startup\s*\{\s*z-index:\s*9999;/);
  for (const selector of ['octave-transition']) {
    assert.match(css, new RegExp(`\\.${selector}\\s*\\{[^}]*z-index:\\s*10000;`));
  }
  console.log('LOADING_TRANSITION_OK: readiness and logout reveal the player without an intermediate black frame (no welcome, like the Mac).');
} finally { await window.happyDOM.abort(); }
