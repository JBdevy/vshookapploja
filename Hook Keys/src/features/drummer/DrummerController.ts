// Estado do Bronze Drummer no Windows/macOS antigo: kits de cada módulo, kits salvos, presets,
// motor (fila igual à do Mac), caminho rápido do MIDI no Rust, pacote adicional e backup.
// É o que o BronzeNativeAppModel + BronzeDrummerEngineCache fazem no Mac/iPad.
import {
  CHANNEL_COUNT, FACTORY_KITS, HIHAT_INDEX, HIHAT_PEDAL_INDEX, MAPPABLE_INDICES, MASTER_INDEX, PACK, STORAGE_KEYS,
  applyVelocity, channelFamily, channelPiece, channelSample, clone, faderDecibels, firstOpenKit, fromBase64,
  kitChannel, kitVelocityDepth, strikeMode, newUUID, readKitTable, readPresetList, toBase64, writeKitTable,
  DELAY_MULTIPLIERS, type Articulation, type DrummerChannel, type DrummerKit, type DrummerMapping, type ParameterPreset,
  type PresetKind,
} from './DrummerModel';
import { hookKeysNative } from '../../platform/native/HookKeysNative';

type Invoke = (command: string, args?: Record<string, unknown>) => Promise<unknown>;
function tauriInvoke(): Invoke | null {
  return (window as unknown as { __TAURI_INTERNALS__?: { invoke?: Invoke } }).__TAURI_INTERNALS__?.invoke ?? null;
}

export type PedalStage = 'closed' | 'semiOpen' | 'open';
export interface DrummerHit { module: number; channel: number; velocity: number; articulation: Articulation }

export interface DrummerHost {
  libraryUnlocked(): boolean;
  /** Módulo ligado (ou em Solo): só então o MIDI toca o kit dele. */
  moduleReceives(module: number): boolean;
}

const PACK_VERSION_KEY = 'bronze.drummerPackVersion';
const ARTICULATION_CODES: Record<Articulation, number> = { normal: 0, hihatOpen: 1, hihatSemiOpen: 2, hihatClosed: 3 };
const CODE_ARTICULATIONS: Articulation[] = ['normal', 'hihatOpen', 'hihatSemiOpen', 'hihatClosed'];

export class DrummerController {
  kits: Map<number, DrummerKit>;
  savedKits: Map<number, DrummerKit>;
  presets: ParameterPreset[];
  readonly pedal = new Map<number, PedalStage>();
  private readonly hitListeners = new Set<(hit: DrummerHit) => void>();
  private readonly changeListeners = new Set<() => void>();
  private readonly captureListeners = new Set<(map: DrummerMapping | null) => void>();
  private capturing = false;
  captureLast: DrummerMapping | null = null;
  private saveTimer = 0;
  // Fila do motor: uma chamada por vez, na ordem; só a última mudança de cada coisa vai.
  private readonly queue = new Map<string, Record<string, unknown>>();
  private flushing = false;
  private readonly cache = {
    enabled: new Set<number>(), depth: new Map<number, number>(), pieces: new Map<number, string>(),
    envelopes: new Map<number, string>(), monos: new Map<number, number>(), mixes: new Map<number, string>(),
    effects: new Map<number, string>(),
  };
  private realtimeKey = '';
  private engineReady = hookKeysNative.engineInitialized;
  packInstalledCache: boolean | null = null;

  constructor(private readonly host: DrummerHost) {
    this.kits = readKitTable(localStorage.getItem(STORAGE_KEYS.kits));
    this.savedKits = readKitTable(localStorage.getItem(STORAGE_KEYS.savedKits));
    this.presets = readPresetList(localStorage.getItem(STORAGE_KEYS.parameterPresets));
    window.addEventListener('hookkeys:native-engine-ready', () => {
      this.engineReady = true;
      this.resetEngineCache();
      this.sync();
    });
    window.addEventListener('hookkeys:drummer-hits', (event) => this.applyRealtime((event as CustomEvent).detail));
    window.addEventListener('hookkeys:native-midi-note', (event) => {
      const detail = (event as CustomEvent<{ channel: number; noteNumber: number; velocity: number }>).detail;
      if (detail.velocity > 0) this.offerCapture('note', detail.noteNumber, detail.channel);
    });
    window.addEventListener('hookkeys:native-midi-control-change', (event) => {
      const detail = (event as CustomEvent<{ channel: number; controller: number; value: number }>).detail;
      if (detail.value > 0) this.offerCapture('cc', detail.controller, detail.channel);
    });
  }

  static available(): boolean { return tauriInvoke() !== null; }

  // ---- Kits ----------------------------------------------------------------

  /** O Bronze Drummer só funciona com a biblioteca desbloqueada; bloqueada, o kit fica guardado mas não toca. */
  isDrummer(module: number): boolean { return this.host.libraryUnlocked() && this.kits.has(module); }

  select(module: number): void {
    if (!this.host.libraryUnlocked() || this.kits.has(module)) return;
    // Volta no último kit salvo deste módulo; na primeira vez, abre no kit Bronze de fábrica.
    const kit = clone(this.savedKits.get(module) ?? firstOpenKit());
    this.kits.set(module, kit);
    if (!this.savedKits.has(module)) this.savedKits.set(module, clone(kit));
    this.persistNow();
    this.sync();
  }

  remove(module: number): void {
    if (!this.kits.delete(module)) return;
    this.persistNow();
    this.sync();
  }

  hasChanges(module: number): boolean {
    const kit = this.kits.get(module);
    return kit !== undefined && JSON.stringify(kit) !== JSON.stringify(this.savedKits.get(module));
  }

  saveKit(module: number): void {
    const kit = this.kits.get(module);
    if (!kit) return;
    this.savedKits.set(module, clone(kit));
    this.persistNow();
  }

  /** Depois de qualquer mudança num kit: grava quando a mão para e manda ao motor. */
  changed(): void {
    window.clearTimeout(this.saveTimer);
    this.saveTimer = window.setTimeout(() => this.persistNow(), 400);
    this.sync();
    for (const listener of this.changeListeners) listener();
  }

  onChange(listener: () => void): () => void { this.changeListeners.add(listener); return () => this.changeListeners.delete(listener); }

  persistNow(): void {
    window.clearTimeout(this.saveTimer);
    const write = (key: string, text: string | null) => (text === null ? localStorage.removeItem(key) : localStorage.setItem(key, text));
    write(STORAGE_KEYS.kits, writeKitTable(this.kits));
    write(STORAGE_KEYS.savedKits, writeKitTable(this.savedKits));
    write(STORAGE_KEYS.parameterPresets, this.presets.length ? JSON.stringify(this.presets) : null);
  }

  // ---- Presets -------------------------------------------------------------

  userPresets(kind: PresetKind): ParameterPreset[] {
    return this.presets.filter((preset) => preset.kind === kind).sort((a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: 'base' }));
  }
  presetExists(name: string, kind: PresetKind): boolean {
    return this.presets.some((preset) => preset.kind === kind && preset.name.toLowerCase() === name.toLowerCase());
  }
  nextPresetName(name: string, kind: PresetKind): string {
    let base = name, number = 1;
    const match = /\s(\d{3,})$/.exec(name);
    if (match) { base = name.slice(0, match.index); number = Number(match[1]); }
    do number += 1; while (this.presetExists(`${base} ${String(number).padStart(3, '0')}`, kind));
    return `${base} ${String(number).padStart(3, '0')}`;
  }
  storePreset(preset: Omit<ParameterPreset, 'id'>): void {
    this.presets = this.presets.filter((item) => !(item.kind === preset.kind && item.name.toLowerCase() === preset.name.toLowerCase()));
    this.presets.push({ id: newUUID(), ...clone(preset) });
    this.persistNow();
  }
  removePreset(id: string): void {
    this.presets = this.presets.filter((preset) => preset.id !== id);
    this.persistNow();
  }
  factoryKitNamed(name: string): boolean { return FACTORY_KITS.some((preset) => preset.name === name); }

  // ---- Tocar pela tela -----------------------------------------------------

  onHit(listener: (hit: DrummerHit) => void): () => void { this.hitListeners.add(listener); return () => this.hitListeners.delete(listener); }
  private postHit(hit: DrummerHit): void { for (const listener of this.hitListeners) listener(hit); }

  /** Tecla do hihat no próximo toque. Sem pedal mapeado, o hihat toca fechado. */
  hihatArticulation(module: number): Articulation {
    const pedal = this.kits.get(module)?.hihatPedal;
    if (!pedal || !pedal.enabled || !(pedal.mappings?.length)) return 'hihatClosed';
    const stage = this.pedal.get(module) ?? 'open';
    return stage === 'closed' ? 'hihatClosed' : stage === 'semiOpen' ? 'hihatSemiOpen' : 'hihatOpen';
  }

  play(module: number, channel: number, velocity = 100, fixed?: Articulation): void {
    const kit = this.kits.get(module);
    if (!kit || channel < 0 || channel >= CHANNEL_COUNT) return;
    const piece = kit.channels[channel]!;
    if (!piece.enabled) return;
    const hihat = channelFamily(piece) === 'hihat';
    const articulation: Articulation = hihat ? fixed ?? this.hihatArticulation(module) : 'normal';
    this.postHit({ module, channel, velocity, articulation });
    const sample = channelSample(piece, articulation);
    const invoke = tauriInvoke();
    if (!sample || !invoke || !this.isDrummer(module)) return;
    void invoke('drummer_trigger', {
      module, channel, key: sample.key ?? 60, velocity: Math.min(127, Math.max(1, velocity)),
      chokeOpen: hihat && (articulation === 'hihatClosed' || articulation === 'hihatSemiOpen'),
      chokeSemiOpen: hihat && articulation === 'hihatClosed',
    }).catch(() => undefined);
  }

  private applyRealtime(detail: unknown): void {
    const value = detail as { hits?: { module: number; channel: number; velocity: number; articulation: number }[]; stages?: [number, number][] };
    for (const [module, stage] of value.stages ?? []) this.pedal.set(module, stage === 0 ? 'closed' : stage === 1 ? 'semiOpen' : 'open');
    for (const hit of value.hits ?? []) {
      this.postHit({ module: hit.module, channel: hit.channel, velocity: hit.velocity, articulation: CODE_ARTICULATIONS[hit.articulation] ?? 'normal' });
    }
    if (value.stages?.length) for (const listener of this.changeListeners) listener();
  }

  // ---- Captura do Edit Map -------------------------------------------------

  startCapture(): void { this.captureLast = null; this.capturing = true; this.notifyCapture(); }
  stopCapture(): void { this.capturing = false; this.captureLast = null; this.notifyCapture(); }
  onCapture(listener: (map: DrummerMapping | null) => void): () => void { this.captureListeners.add(listener); return () => this.captureListeners.delete(listener); }
  private notifyCapture(): void { for (const listener of this.captureListeners) listener(this.captureLast); }
  private offerCapture(kind: 'note' | 'cc', number: number, channel: number): void {
    if (!this.capturing || this.kits.size === 0) return;
    this.captureLast = { id: newUUID(), kind, number, channel, velocity: { mode: 1, userCurve: [0, 32, 64, 96, 127], userInputs: [0, 32, 64, 96, 127], fixed: 100, ceiling: 127 } };
    this.notifyCapture();
  }

  // ---- Motor ---------------------------------------------------------------

  private resetEngineCache(): void {
    this.cache.enabled.clear(); this.cache.depth.clear(); this.cache.pieces.clear(); this.cache.envelopes.clear();
    this.cache.monos.clear(); this.cache.mixes.clear(); this.cache.effects.clear();
    this.queue.clear();
    this.realtimeKey = '';
  }

  /** O pacote chegou ou a tela abriu: confere de novo se os arquivos das peças estão no aparelho. */
  forgetSources(): void { this.cache.pieces.clear(); }

  /** Manda ao motor o que mudou: liga/desliga o kit do módulo, peças, volume, Pan, Tuner, envelope e efeitos. */
  sync(): void {
    this.refreshRealtime();
    const invoke = tauriInvoke();
    if (!invoke || !this.engineReady) return;
    const active = new Set([...this.kits.keys()].filter((module) => this.isDrummer(module)));
    for (const module of [...this.cache.enabled]) {
      if (active.has(module)) continue;
      this.forgetModule(module);
      this.enqueue(`en:${module}`, { op: 'disable', module });
    }
    for (const module of [...active].sort((a, b) => a - b)) this.syncModule(module, this.kits.get(module)!, invoke);
    void this.flush();
  }

  private forgetModule(module: number): void {
    this.cache.enabled.delete(module);
    this.cache.depth.delete(module);
    for (let channel = 0; channel <= MASTER_INDEX; channel++) {
      const id = module * 100 + channel;
      this.cache.pieces.delete(id); this.cache.envelopes.delete(id); this.cache.monos.delete(id);
      this.cache.mixes.delete(id); this.cache.effects.delete(id);
    }
  }

  private syncModule(module: number, kit: DrummerKit, invoke: Invoke): void {
    if (!this.cache.enabled.has(module)) {
      this.cache.enabled.add(module);
      this.enqueue(`en:${module}`, { op: 'enable', module });
    }
    const depth = kitVelocityDepth(kit) / 100;
    if (this.cache.depth.get(module) !== depth) {
      this.cache.depth.set(module, depth);
      this.enqueue(`vd:${module}`, { op: 'velocityDepth', module, depth });
    }
    for (let index = 0; index <= CHANNEL_COUNT; index++) {
      const channel = index === CHANNEL_COUNT ? kit.master : kit.channels[index]!;
      const target = index === CHANNEL_COUNT ? MASTER_INDEX : index;
      const id = module * 100 + target;
      if (index < CHANNEL_COUNT) {
        const piece = channelPiece(channel);
        const pieceId = piece ? `${piece.key}|${piece.wave}` : '';
        if (this.cache.pieces.get(id) !== pieceId) {
          this.cache.pieces.set(id, pieceId);
          this.enqueue(`pc:${id}`, { op: 'piece', module, channel: target, key: piece?.key ?? null, wave: piece?.wave ?? false });
        }
        const envelope = channel.envelope;
        const envelopeKey = JSON.stringify([envelope.enabled, envelope.attackMs, envelope.decayMs, envelope.sustainDb, envelope.sustainTimeMs, envelope.releaseMs]);
        if (this.cache.envelopes.get(id) !== envelopeKey) {
          this.cache.envelopes.set(id, envelopeKey);
          this.enqueue(`ev:${id}`, {
            op: 'envelope', module, channel: target, enabled: envelope.enabled, attackMs: envelope.attackMs, decayMs: envelope.decayMs,
            sustainDb: envelope.sustainDb, sustainMs: envelope.sustainTimeMs, releaseMs: envelope.releaseMs,
          });
        }
        // Kick, Snare e Toms são mono; FX Percussion fica com quatro vozes por nota; pratos e hihat livres.
        const mode = strikeMode(channel);
        if (this.cache.monos.get(id) !== mode) {
          this.cache.monos.set(id, mode);
          this.enqueue(`mo:${id}`, { op: 'mono', module, channel: target, mode });
        }
      }
      const gain = channel.enabled && channel.volume > 0 ? 10 ** (faderDecibels(channel.volume) / 20) : 0;
      const mix = [gain, channel.pan ?? 0, channel.envelope.pitch ?? 0];
      const mixKey = mix.join('|');
      if (this.cache.mixes.get(id) !== mixKey) {
        this.cache.mixes.set(id, mixKey);
        // Volume e Pan vão direto (sem fila): o fader responde na hora.
        void invoke('drummer_mix', { module, channel: target, gain: mix[0], pan: mix[1], tuning: mix[2] }).catch(() => undefined);
      }
      const effects = this.effectsOp(module, target, channel, index === CHANNEL_COUNT);
      const effectsKey = JSON.stringify(effects);
      if (this.cache.effects.get(id) !== effectsKey) {
        this.cache.effects.set(id, effectsKey);
        this.enqueue(`fx:${id}`, effects);
      }
    }
  }

  private effectsOp(module: number, channel: number, value: DrummerChannel, master: boolean): Record<string, unknown> {
    const eq = value.equalizer, compressor = value.compressor, reverb = value.reverb;
    // O Master não tem Delay.
    const delay = master ? { enabled: false, sync: false, division: 2, milliseconds: 500, feedback: 0.35, mix: 0.25 } : value.delay;
    return {
      op: 'effects', module, channel, eqEnabled: eq.enabled,
      types: eq.bands.map((band) => band.type), frequencies: eq.bands.map((band) => band.frequency),
      gains: eq.bands.map((band) => band.gain), qualities: eq.bands.map((band) => band.quality),
      cutStages: eq.bands.map((band) => band.cutStages),
      compressorEnabled: compressor.enabled, compressor: compressor.values,
      reverbEnabled: reverb.enabled, impulse: reverb.impulse, reverbMix: reverb.mixes[reverb.impulse] ?? 0.2,
      reverbDecay: reverb.decays[reverb.impulse] ?? 1, reverbLowCut: reverb.lowCutHz ?? 20, reverbMod: reverb.modulation ?? 0,
      delayEnabled: delay.enabled, delaySync: delay.sync, delayMs: delay.milliseconds,
      beatMultiplier: DELAY_MULTIPLIERS[delay.division] ?? 1, feedback: delay.feedback, delayMix: delay.mix,
    };
  }

  private enqueue(key: string, op: Record<string, unknown>): void {
    this.queue.delete(key);
    this.queue.set(key, op);
  }

  private async flush(): Promise<void> {
    const invoke = tauriInvoke();
    if (this.flushing || !invoke || this.queue.size === 0) return;
    this.flushing = true;
    try {
      while (this.queue.size > 0) {
        const ops = [...this.queue.values()];
        this.queue.clear();
        try {
          await invoke('drummer_sync', { ops });
        } catch (error) {
          console.warn('[BronzeDrummer]', error);
        }
      }
    } finally {
      this.flushing = false;
    }
  }

  /** Retrato dos kits para o caminho rápido do MIDI (Rust): mapas, teclas de cada peça e se o módulo recebe notas. */
  refreshRealtime(): void {
    const invoke = tauriInvoke();
    if (!invoke) return;
    const modules = [...this.kits].filter(([module]) => this.isDrummer(module)).map(([module, kit]) => {
      const pieces = [];
      for (const index of MAPPABLE_INDICES) {
        if (index === HIHAT_PEDAL_INDEX) continue;
        const channel = kitChannel(kit, index);
        if (!channel.enabled || !channel.mappings?.length) continue;
        const hihat = channelFamily(channel) === 'hihat';
        const keys = [-1, -1, -1, -1];
        const articulations: Articulation[] = hihat ? ['hihatClosed', 'hihatSemiOpen', 'hihatOpen'] : ['normal'];
        for (const articulation of articulations) {
          const sample = channelSample(channel, articulation);
          if (sample) keys[ARTICULATION_CODES[articulation]] = sample.key ?? 60;
        }
        for (const map of channel.mappings) pieces.push({ channel: index, map: realtimeMap(map), hihat, keys });
      }
      const pedal = kitChannel(kit, HIHAT_PEDAL_INDEX);
      return {
        module, receives: this.host.moduleReceives(module), pieces,
        pedal: pedal.enabled ? (pedal.mappings ?? []).map(realtimeMap) : [],
        hihatChannels: kit.channels.map((channel, index) => (channelFamily(channel) === 'hihat' ? index : -1)).filter((index) => index >= 0),
      };
    });
    const key = JSON.stringify(modules);
    if (key === this.realtimeKey) return;
    this.realtimeKey = key;
    void invoke('drummer_realtime', { modules }).catch(() => { this.realtimeKey = ''; });
  }

  async peaks(module: number): Promise<number[]> {
    const invoke = tauriInvoke();
    if (!invoke || !this.engineReady) return [];
    try { return await invoke('drummer_peaks', { module }) as number[]; } catch { return []; }
  }

  async eqSpectrum(module: number, channel: number): Promise<number[]> {
    const invoke = tauriInvoke();
    if (!invoke || !this.engineReady) return [];
    try { return await invoke('drummer_eq_spectrum', { module, channel }) as number[]; } catch { return []; }
  }

  // ---- Pacote adicional ----------------------------------------------------

  /** Instalado = a versão baixada é a do app e todos os arquivos estão no aparelho com o tamanho certo. */
  async packInstalled(): Promise<boolean> {
    if (Number(localStorage.getItem(PACK_VERSION_KEY)) !== PACK.version) return (this.packInstalledCache = false);
    return (this.packInstalledCache = (await this.missingBytes()) === 0);
  }

  async missingBytes(): Promise<number> {
    const invoke = tauriInvoke();
    if (!invoke) return PACK.files.reduce((sum, file) => sum + file.size, 0);
    return await invoke('drummer_pack_missing', { files: PACK.files }) as number;
  }

  async downloadPack(progress: (done: number, total: number) => void): Promise<boolean> {
    const invoke = tauriInvoke();
    if (!invoke) throw new Error('O pacote do Bronze Drummer ainda não está disponível.');
    const { listen } = await import('@tauri-apps/api/event');
    const unlisten = await listen<{ done: number; total: number }>('drummerPackProgress', ({ payload }) => progress(payload.done, payload.total));
    try {
      const finished = await invoke('drummer_pack_download', { files: PACK.files }) as boolean;
      if (finished) {
        localStorage.setItem(PACK_VERSION_KEY, String(PACK.version));
        this.packInstalledCache = true;
        this.forgetSources();
        this.sync();
      }
      return finished;
    } finally {
      unlisten();
    }
  }

  cancelPack(): void { void tauriInvoke()?.('drummer_pack_cancel').catch(() => undefined); }

  // ---- Backup (mesmo formato do Mac: base64 do JSON de cada chave) ---------

  backupPayload(): Record<string, string> | undefined {
    this.persistNow();
    const payload: Record<string, string> = {};
    for (const [name, key] of Object.entries(STORAGE_KEYS)) {
      const text = localStorage.getItem(key);
      if (text) payload[name] = toBase64(text);
    }
    return Object.keys(payload).length ? payload : undefined;
  }

  restoreBackup(value: unknown): boolean {
    if (!value || typeof value !== 'object') return false;
    const record = value as Record<string, unknown>;
    // Igual ao Mac: o que não veio no backup sai do aparelho.
    for (const [name, key] of Object.entries(STORAGE_KEYS)) {
      const encoded = record[name];
      const text = typeof encoded === 'string' ? fromBase64(encoded) : null;
      if (text === null) localStorage.removeItem(key);
      else localStorage.setItem(key, text);
    }
    this.kits = readKitTable(localStorage.getItem(STORAGE_KEYS.kits));
    this.savedKits = readKitTable(localStorage.getItem(STORAGE_KEYS.savedKits));
    this.presets = readPresetList(localStorage.getItem(STORAGE_KEYS.parameterPresets));
    this.forgetSources();
    this.sync();
    for (const listener of this.changeListeners) listener();
    return true;
  }
}

function realtimeMap(map: DrummerMapping) {
  return {
    cc: map.kind === 'cc', number: map.number, channel: map.channel,
    curve: Array.from({ length: 128 }, (_, velocity) => (velocity === 0 ? 0 : applyVelocity(map.velocity, velocity))),
    articulation: ARTICULATION_CODES[map.articulation ?? 'normal'], inverted: map.velocity.inverted === true,
  };
}

export { HIHAT_INDEX };
