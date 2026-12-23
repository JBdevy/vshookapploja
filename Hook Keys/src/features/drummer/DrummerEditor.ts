// Tela do Bronze Drummer no Windows/macOS antigo: a mesma do BronzeDrummerEditor (Mac/iPad).
// Cabeçalho com logo, preset + Save + Save As e seletor de tela (Kit, Mixer, Edit Map, Amp); peça à esquerda,
// efeitos ou Edit Map à direita e o mixer dos 13 canais + Master embaixo.
import {
  createEqCurve, eqFrequencyFromRatio, eqGainFromRatio, eqSpectrumPath, eqXFromFrequency, eqYFromGain,
  formatEqCutSlope, formatEqFrequency, formatEqGain, MODULE_EQ_HEIGHT, MODULE_EQ_WIDTH, type ModuleEqBand,
} from '../player/ModuleSettingsView';
import {
  BRONZE_MAPS, CHANNEL_COUNT, COMPRESSOR_PARAMETERS, DELAY_DIVISIONS, ENVELOPE_RANGES, FACTORY_KITS,
  GM_MAP_NAME, HIHAT_INDEX, HIHAT_PEDAL_INDEX, MAPPABLE_INDICES, MAPPING_LIMIT, MASTER_INDEX, PRESET_KIND_TITLES,
  REVERB_NAMES, VELOCITY_MODES, applyVelocity, builtIns, channelFamily, channelPieceImage, channelPieces,
  channelPieceTitle, channelPieceType, clone, defaultPresetName, envelopeText, faderDecibels, isBuiltIn,
  isReservedName, kitChannel, kitMappings, kitPhoto, kitVelocityDepth, mappingChannelText, mappingTitle, migrateKit,
  newKit, newUUID, pieceTypes, pitchText, randomPhoto, refreshPieceKey, sameSource, setKitMappings, velocityInputs,
  velocityPoints, type DrummerCategory, type DrummerChannel, type DrummerEnvelope, type DrummerKit,
  type DrummerVelocity, type ParameterPreset, type PresetKind,
} from './DrummerModel';
import type { DrummerController, DrummerHit } from './DrummerController';

export interface DrummerEditorHost {
  controller: DrummerController;
  module: number;
  /** Onde a tela entra (dentro da tela do app, abaixo do knob ampliado). */
  parent: HTMLElement;
  showKnobFocus(input: HTMLInputElement): void;
  bpm(): number;
  onClose(): void;
}

type Tab = 'Kit' | 'Mixer' | 'Edit Map' | 'Amp';
type Effect = 'Envelope' | 'EQ' | 'Compressor' | 'Reverb' | 'Delay';
const TABS: Tab[] = ['Kit', 'Mixer', 'Edit Map', 'Amp'];
const EFFECTS: Effect[] = ['Envelope', 'EQ', 'Compressor', 'Reverb', 'Delay'];
const MASTER_EFFECTS: Effect[] = ['EQ', 'Compressor', 'Reverb'];
const EFFECT_KIND: Record<Effect, PresetKind> = { Envelope: 'envelope', EQ: 'equalizer', Compressor: 'compressor', Reverb: 'reverb', Delay: 'delay' };
const EFFECT_COLOR: Record<Effect, string> = { Envelope: '#cd7f32', EQ: '#25b9ff', Compressor: '#ffd23f', Reverb: '#29d37d', Delay: '#a855f7' };
const EQ_COLORS = ['#62dc6f', '#4da7f4', '#d95cef', '#ff5757', '#8d63f6'];

// Onde cada canal fica na foto do kit (kit.png, 1942 × 809), em fração da imagem.
const KIT_SPOTS: Partial<Record<DrummerCategory, [number, number, number, number]>> = (() => {
  const spot = (x: number, y: number, rx: number, ry: number): [number, number, number, number] =>
    [(x - rx) / 1942, (y - ry) / 809, (rx * 2) / 1942, (ry * 2) / 809];
  return {
    Kick: spot(967, 495, 158, 155), 'Snare 1': spot(719, 405, 123, 75), 'FX 2': spot(335, 405, 103, 53),
    Hihat: spot(482, 257, 124, 28), 'Tom 1': spot(785, 265, 88, 79), 'Tom 2': spot(961, 259, 77, 71),
    'Tom 3': spot(1134, 260, 87, 80), 'Surdo 1': spot(1256, 459, 128, 141), 'Surdo 2': spot(1511, 473, 128, 139),
    'Extra 1': spot(609, 90, 163, 37), 'Extra 2': spot(945, 68, 115, 22), 'FX 3': spot(1434, 115, 186, 58),
  };
})();
// Os de trás primeiro: bumbo e surdos embaixo, pratos por cima.
const KIT_ORDER: DrummerCategory[] = ['Kick', 'Surdo 1', 'Surdo 2', 'Tom 1', 'Tom 2', 'Tom 3', 'FX 2', 'Snare 1', 'Hihat', 'Extra 1', 'Extra 2', 'FX 3'];

const imageUrls = new Map<string, Promise<string | null>>();
type Invoke = (command: string, args?: Record<string, unknown>) => Promise<unknown>;
/** Imagens das peças e fotos da bateria (recursos do instalador, lidas pelo Rust). */
export function drummerImage(name: string): Promise<string | null> {
  let url = imageUrls.get(name);
  if (!url) {
    const invoke = (window as unknown as { __TAURI_INTERNALS__?: { invoke?: Invoke } }).__TAURI_INTERNALS__?.invoke;
    url = invoke
      ? invoke('drummer_image', { name }).then((bytes) => URL.createObjectURL(new Blob([bytes as ArrayBuffer]))).catch(() => null)
      : Promise.resolve(null);
    imageUrls.set(name, url);
  }
  return url;
}

function escape(value: string): string {
  return value.replace(/[&<>"']/g, (character) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[character] ?? character);
}
const clamp = (value: number, low: number, high: number) => Math.min(high, Math.max(low, value));
const logFraction = (value: number, [low, high]: readonly [number, number]) => Math.log(1 + value - low) / Math.log(1 + high - low);
const logValue = (fraction: number, [low, high]: readonly [number, number]) => low + Math.exp(clamp(fraction, 0, 1) * Math.log(1 + high - low)) - 1;
export function panText(pan: number): string {
  const value = Math.round(clamp(pan, -1, 1) * 50);
  return value === 0 ? 'C' : value < 0 ? `L${-value}` : `R${value}`;
}
function toModuleBand(band: { type: number; frequency: number; gain: number; quality: number; cutStages: number }): ModuleEqBand {
  const types = ['low-cut', 'low-shelf', 'band', 'high-shelf', 'high-cut'] as const;
  return { type: types[band.type] ?? 'band', frequency: band.frequency, gain: band.gain, q: band.quality, cutSlope: band.cutStages };
}

export const DRUMMER_LOGO = `
  <span class="drummer-logo" aria-label="Bronze Drummer">
    <svg viewBox="0 0 38 38" aria-hidden="true">
      <defs><linearGradient id="drummer-logo-gradient" x1="0" y1="0" x2="1" y2="1">
        <stop offset="0" stop-color="#f4c98a"/><stop offset=".5" stop-color="#cd7f32"/><stop offset="1" stop-color="#6f3518"/>
      </linearGradient></defs>
      <circle cx="19" cy="19" r="13.7" fill="url(#drummer-logo-gradient)"/>
      <circle cx="19" cy="19" r="10.6" fill="#17120d"/>
      <circle cx="19" cy="19" r="8" fill="none" stroke="rgba(205,127,50,.6)" stroke-width="1"/>
      <path d="M0 35 L35 0 M38 35 L3 0" stroke="#f6e3c6" stroke-width="2.7" stroke-linecap="round"/>
      <circle cx="35" cy="0" r="2.3" fill="#f6e3c6"/><circle cx="3" cy="0" r="2.3" fill="#f6e3c6"/>
    </svg>
    <span><strong>BRONZE</strong><small>DRUMMER</small></span>
  </span>`;

interface Overlay {
  kind: 'pieces' | 'presets' | 'save' | 'conflict' | 'delete' | 'velocity' | 'screens' | 'map-delete';
  presetKind?: PresetKind;
  name?: string;
  preset?: ParameterPreset;
  mappingId?: string;
}

export class DrummerEditor {
  private readonly controller: DrummerController;
  private readonly module: number;
  private readonly element: HTMLElement;
  private readonly knob: HTMLElement;
  private knobInput!: (value: number) => void;
  private tab: Tab = 'Mixer';
  private selected = 0;
  private effect: Effect = 'Envelope';
  private overlay: Overlay | null = null;
  private kitCategory: 'User' | 'Bronze' = 'User';
  private mapCategory: 'User' | 'Bronze' = 'User';
  private presetHeld: string | null = null;
  private saveName = '';
  private capturing = false;
  private readonly cleanups: (() => void)[] = [];
  private meterTimer = 0;
  private spectrumTimer = 0;
  private readonly meters: { left: number; right: number }[] = Array.from({ length: CHANNEL_COUNT + 1 }, () => ({ left: 0, right: 0 }));
  private resizeObserver: ResizeObserver | null = null;
  private holdTimer = 0;

  constructor(private readonly host: DrummerEditorHost) {
    this.controller = host.controller;
    this.module = host.module;
    this.element = document.createElement('section');
    this.element.className = 'drummer-screen';
    this.element.setAttribute('role', 'dialog');
    this.element.setAttribute('aria-label', 'Bronze Drummer');
    // Knob escondido: o knob ampliado do app (o mesmo dos módulos) edita Pan, Tuner e os parâmetros dos efeitos.
    this.knob = document.createElement('label');
    this.knob.className = 'module-effect-knob drummer-hidden-knob';
    this.knob.innerHTML = '<span></span><span class="module-effect-knob__face"><i></i></span><input type="range"><output></output>';
    this.element.addEventListener('click', (event) => this.handleClick(event));
    this.element.addEventListener('pointerdown', (event) => this.handlePointerDown(event));
    this.element.addEventListener('contextmenu', (event) => this.handleContextMenu(event));
    this.element.addEventListener('input', (event) => { event.stopPropagation(); this.handleInput(event); });
    this.element.addEventListener('change', (event) => { event.stopPropagation(); this.handleChange(event); });
    this.element.addEventListener('keydown', (event) => this.handleKey(event));
    this.knob.querySelector('input')!.addEventListener('input', (event) => {
      event.stopPropagation();
      this.knobInput(Number((event.target as HTMLInputElement).value));
    });
  }

  private get kit(): DrummerKit {
    return this.controller.kits.get(this.module) ?? newKit();
  }
  private channel(index = this.selected): DrummerChannel { return kitChannel(this.kit, index); }
  /** Peça mostrada à esquerda: o HiHat Pedal mostra o Hihat. */
  private get pieceIndex(): number { return this.selected === HIHAT_PEDAL_INDEX ? HIHAT_INDEX : this.selected; }
  private get effects(): Effect[] { return this.selected === MASTER_INDEX ? MASTER_EFFECTS : EFFECTS; }

  open(): void {
    this.host.parent.append(this.element);
    this.element.append(this.knob);
    // Tela aberta: as peças são conferidas de novo e os medidores seguem este módulo.
    this.controller.forgetSources();
    this.controller.sync();
    this.cleanups.push(this.controller.onHit((hit) => this.lightHit(hit)));
    this.cleanups.push(this.controller.onChange(() => this.renderPedalLamps()));
    this.cleanups.push(this.controller.onCapture(() => { if (this.tab === 'Edit Map') this.renderBody(); }));
    this.resizeObserver = new ResizeObserver(() => this.layoutKit());
    this.render();
    this.startMeters();
    // Pacote de uma versão anterior: os arquivos novos (até 100 MB) baixam sozinhos e entram no kit.
    void this.controller.missingBytes().then((missing) => {
      if (missing > 0 && missing <= 100 * 1_048_576) void this.controller.downloadPack(() => undefined).catch(() => undefined);
    }).catch(() => undefined);
  }

  close(): void {
    window.clearTimeout(this.meterTimer);
    window.clearTimeout(this.spectrumTimer);
    this.resizeObserver?.disconnect();
    for (const cleanup of this.cleanups.splice(0)) cleanup();
    if (this.capturing) this.controller.stopCapture();
    this.controller.persistNow();
    this.element.remove();
    this.host.onClose();
  }

  private edit(change: (kit: DrummerKit) => void, rerender = true): void {
    const kit = this.controller.kits.get(this.module);
    if (!kit) return;
    change(kit);
    this.controller.changed();
    if (rerender) this.render();
    else this.renderHeader();
  }

  // ---- Render ----------------------------------------------------------------

  private render(): void {
    if (this.tab !== 'Edit Map' && this.selected > MASTER_INDEX) this.selected = this.pieceIndex;
    if (this.selected === MASTER_INDEX && !MASTER_EFFECTS.includes(this.effect)) this.effect = 'EQ';
    this.element.innerHTML = `
      <header class="drummer-header" data-drummer-header></header>
      <div class="drummer-body" data-drummer-body></div>
      <div class="drummer-mixer${this.tab === 'Edit Map' ? ' is-edit-map' : ''}" data-drummer-mixer></div>
      <div class="drummer-overlay" data-drummer-overlay hidden></div>`;
    this.element.append(this.knob);
    this.renderHeader();
    this.renderBody();
    this.renderMixer();
    this.renderOverlay();
  }

  private renderHeader(): void {
    const header = this.element.querySelector<HTMLElement>('[data-drummer-header]');
    if (!header) return;
    const changed = this.controller.hasChanges(this.module);
    const name = this.kit.presetName;
    // Preset de fábrica (Bronze) não pode ser salvo por cima: o Save fica apagado e só vale o Save As.
    const factory = isReservedName(name, 'kit');
    header.innerHTML = `
      ${DRUMMER_LOGO}
      <div class="drummer-header__preset">
        <button type="button" class="drummer-preset-button" data-dr="kit-presets" aria-label="Preset ${escape(name)}">
          <span class="${changed ? 'is-changed' : 'is-saved'}">${escape(changed ? `${name}*` : name)}</span><i aria-hidden="true">▾</i>
        </button>
        <button type="button" class="drummer-button ${changed && !factory ? 'is-green is-selected' : 'is-grey'}${factory ? ' is-factory' : ''}" data-dr="kit-save" ${factory || !name ? 'disabled' : ''} title="${factory ? 'Preset de fábrica: use o Save As' : `Salva por cima de ${escape(name)}`}">Save</button>
        <button type="button" class="drummer-button is-grey drummer-save-as" data-dr="save" data-kind="kit">Save As</button>
      </div>
      <button type="button" class="drummer-screen-menu" data-dr="screens" aria-label="Tela do Bronze Drummer">${this.tab}<i aria-hidden="true">▾</i></button>
      <button type="button" class="drummer-back" data-dr="close">Voltar</button>`;
  }

  private renderBody(): void {
    const body = this.element.querySelector<HTMLElement>('[data-drummer-body]');
    if (!body) return;
    this.resizeObserver?.disconnect();
    window.clearTimeout(this.spectrumTimer);
    if (this.tab === 'Kit') {
      body.innerHTML = this.kitMarkup();
      const area = body.querySelector<HTMLElement>('[data-kit-area]');
      if (area) this.resizeObserver?.observe(area);
      const photo = body.querySelector<HTMLImageElement>('[data-kit-photo]');
      void drummerImage(kitPhoto(this.kit)).then(async (url) => url ?? drummerImage('kit')).then((url) => {
        if (!photo || !url) return;
        photo.onload = () => this.layoutKit();
        photo.src = url;
      });
      return;
    }
    if (this.tab === 'Amp') {
      body.innerHTML = this.ampMarkup();
      return;
    }
    body.innerHTML = `
      <div class="drummer-split">
        ${this.piecePanelMarkup()}
        ${this.tab === 'Edit Map' ? `<div class="drummer-right">${this.mapPresetStrip()}${this.editMapMarkup()}</div>` : this.effectsPanelMarkup()}
      </div>`;
    this.fillImages(body);
    if (this.tab === 'Mixer' && this.effect === 'EQ') this.startSpectrum();
  }

  private fillImages(container: ParentNode): void {
    for (const image of container.querySelectorAll<HTMLImageElement>('img[data-drummer-image]')) {
      const name = image.dataset.drummerImage!;
      void drummerImage(name).then((url) => { if (url) image.src = url; else image.classList.add('is-missing'); });
    }
  }

  // ---- Kit (foto da bateria) -------------------------------------------------

  private kitMarkup(): string {
    const kit = this.kit;
    return `
      <div class="drummer-kit" data-kit-area>
        <img class="drummer-kit__photo" data-kit-photo alt="" draggable="false">
        ${KIT_ORDER.map((category) => {
          const index = kit.channels.findIndex((channel) => channel.category === category);
          if (index < 0 || !KIT_SPOTS[category]) return '';
          const channel = kit.channels[index]!;
          return `<button type="button" class="drummer-kit__spot${channel.enabled ? '' : ' is-off'}" data-kit-spot="${index}"
            data-category="${escape(category)}" aria-label="Tocar ${escape(channel.name)}"></button>`;
        }).join('')}
      </div>`;
  }

  /** A foto preenche a área toda (como object-fit: cover) e as peças acompanham. */
  private layoutKit(): void {
    const area = this.element.querySelector<HTMLElement>('[data-kit-area]');
    const photo = area?.querySelector<HTMLImageElement>('[data-kit-photo]');
    if (!area || !photo) return;
    const width = area.clientWidth, height = area.clientHeight;
    const natural = photo.naturalWidth ? [photo.naturalWidth, photo.naturalHeight] : [1942, 809];
    const scale = Math.max(width / natural[0]!, height / natural[1]!);
    const drawnWidth = natural[0]! * scale, drawnHeight = natural[1]! * scale;
    const originX = (width - drawnWidth) / 2, originY = (height - drawnHeight) / 2;
    Object.assign(photo.style, { width: `${drawnWidth}px`, height: `${drawnHeight}px`, left: `${originX}px`, top: `${originY}px` });
    for (const spot of area.querySelectorAll<HTMLElement>('[data-kit-spot]')) {
      const rect = KIT_SPOTS[spot.dataset.category as DrummerCategory];
      if (!rect) continue;
      Object.assign(spot.style, {
        left: `${originX + rect[0] * drawnWidth}px`, top: `${originY + rect[1] * drawnHeight}px`,
        width: `${rect[2] * drawnWidth}px`, height: `${rect[3] * drawnHeight}px`,
      });
    }
  }

  private lightHit(hit: DrummerHit): void {
    if (hit.module !== this.module) return;
    const targets = this.element.querySelectorAll<HTMLElement>(`[data-kit-spot="${hit.channel}"], [data-drum-pad="${hit.channel}"]`);
    for (const target of targets) {
      target.classList.remove('is-lit');
      void target.offsetWidth;
      target.classList.add('is-lit');
      window.setTimeout(() => target.classList.remove('is-lit'), 180);
    }
  }

  // ---- Peça (esquerda) -------------------------------------------------------

  private piecePanelMarkup(): string {
    const pedal = this.selected === HIHAT_PEDAL_INDEX;
    const current = this.channel(this.pieceIndex);
    const pieces = channelPieces(current);
    const types = pedal || !current.category ? [] : pieceTypes(current.category);
    const free = types.length > 1;
    const type = channelPieceType(current);
    const image = channelPieceImage(current, Math.min(current.piece, Math.max(0, pieces.length - 1)));
    const pieceIndex = pedal ? this.pieceIndex : this.selected;
    return `
      <section class="drummer-piece">
        <div class="drummer-type${free ? '' : ' is-locked'}">
          <button type="button" class="drummer-type__button" data-dr="type-menu" ${free ? '' : 'disabled'} aria-label="Tipo da peça">
            ${escape(pedal ? 'Pedal · Hihat' : type?.title ?? 'Master')}<i aria-hidden="true">${free ? '▾' : '🔒'}</i>
          </button>
          ${free ? `<select class="drummer-type__select" data-dr-select="type" aria-label="Tipo da peça">
            ${types.map((item) => `<option value="${escape(item.id)}" ${type?.id === item.id ? 'selected' : ''}>${escape(item.title)}</option>`).join('')}
          </select>` : ''}
        </div>
        <button type="button" class="drummer-pad" data-drum-pad="${pieceIndex}" aria-label="Tocar ${escape(current.name)}">
          ${image ? `<img data-drummer-image="${escape(image)}" alt="" draggable="false">` : `<span class="drummer-pad__master">${escape(current.name)}</span>`}
          <i class="drummer-pad__ruler" aria-hidden="true"></i>
          <b class="drummer-pad__velocity" aria-hidden="true"></b>
        </button>
        <div class="drummer-piece__nav">
          <button type="button" class="drummer-button is-grey" data-dr="step" data-direction="-1" ${pieces.length ? '' : 'disabled'} aria-label="Peça anterior">‹</button>
          <button type="button" class="drummer-piece__name" data-dr="pieces" ${pieces.length ? '' : 'disabled'} aria-label="Abre a lista de peças">
            <strong>${escape(pieces[current.piece] ? channelPieceTitle(current, current.piece) : current.name)}</strong>
            <small>${pieces.length ? `${Math.min(current.piece, pieces.length - 1) + 1} de ${pieces.length}` : 'Saída geral'}</small>
          </button>
          <button type="button" class="drummer-button is-grey" data-dr="step" data-direction="1" ${pieces.length ? '' : 'disabled'} aria-label="Próxima peça">›</button>
        </div>
      </section>`;
  }

  private piecesOverlay(): string {
    const current = this.channel(this.pieceIndex);
    const pieces = channelPieces(current);
    return `
      <div class="drummer-dialog drummer-dialog--wide">
        <header><strong>${escape(`${channelPieceType(current)?.title ?? current.name} · ${current.name}`)}</strong>
          <button type="button" class="drummer-back" data-dr="overlay-close">Fechar</button></header>
        <div class="drummer-piece-grid">
          ${pieces.map((_, index) => {
            const image = channelPieceImage(current, index);
            return `<button type="button" class="${index === current.piece ? 'is-chosen' : ''}" data-dr="piece" data-index="${index}">
              ${image ? `<img data-drummer-image="${escape(image)}" alt="" draggable="false">` : ''}
              <span>${escape(channelPieceTitle(current, index))}</span></button>`;
          }).join('')}
        </div>
      </div>`;
  }

  // ---- Efeitos (direita) -----------------------------------------------------

  private effectEnabled(channel: DrummerChannel): boolean {
    switch (this.effect) {
      case 'Envelope': return channel.envelope.enabled;
      case 'EQ': return channel.equalizer.enabled;
      case 'Compressor': return channel.compressor.enabled;
      case 'Reverb': return channel.reverb.enabled;
      case 'Delay': return channel.delay.enabled;
    }
  }

  private effectsPanelMarkup(): string {
    const channel = this.channel();
    const enabled = this.effectEnabled(channel);
    return `
      <section class="drummer-right drummer-effects">
        <div class="drummer-effects__tabs">
          <strong>${escape(channel.name.toUpperCase())}</strong>
          ${this.effects.map((effect) => `<button type="button" class="drummer-tab${effect === this.effect ? ' is-selected' : ''}"
            style="--tab-color:${EFFECT_COLOR[effect]}" data-dr="effect" data-effect="${effect}">${effect}</button>`).join('')}
          <button type="button" class="drummer-power ${enabled ? 'is-on' : 'is-off'}" data-dr="effect-power">${enabled ? 'ON' : 'OFF'}</button>
        </div>
        ${this.presetStrip(EFFECT_KIND[this.effect], channel.presetNames?.[EFFECT_KIND[this.effect]])}
        <div class="drummer-effects__editor${enabled ? '' : ' is-off'}">${this.effectEditorMarkup(channel)}</div>
      </section>`;
  }

  private presetStrip(kind: PresetKind, name: string | undefined): string {
    return `
      <div class="drummer-preset-strip">
        <button type="button" data-dr="presets" data-kind="${kind}"><span aria-hidden="true">📁</span>
          <strong class="${name ? '' : 'is-empty'}">${escape(name ?? `Presets de ${PRESET_KIND_TITLES[kind]}`)}</strong><i aria-hidden="true">▾</i></button>
        <button type="button" class="drummer-button is-green" data-dr="save" data-kind="${kind}">Save</button>
      </div>`;
  }

  private mapPresetStrip(): string {
    const name = this.kit.mapPresetName;
    return `
      <div class="drummer-preset-strip">
        <button type="button" data-dr="presets" data-kind="map"><span aria-hidden="true">📁</span>
          <strong class="${name ? '' : 'is-empty'}">${escape(name ?? 'Presets do Edit Map')}</strong><i aria-hidden="true">▾</i></button>
        <button type="button" class="drummer-button is-green" data-dr="save" data-kind="map">Save</button>
      </div>`;
  }

  private effectEditorMarkup(channel: DrummerChannel): string {
    switch (this.effect) {
      case 'Envelope': return this.envelopeMarkup(channel.envelope);
      case 'EQ': return this.eqMarkup(channel);
      case 'Compressor': return this.compressorMarkup(channel);
      case 'Reverb': return this.reverbMarkup(channel);
      case 'Delay': return this.delayMarkup(channel);
    }
  }

  private knobMarkup(id: string, label: string, progress: number, text: string, accent: string): string {
    const angle = -135 + clamp(progress, 0, 1) * 270;
    return `
      <label class="module-effect-knob drummer-knob" style="--knob-angle:${angle}deg;--knob-progress:${progress};--knob-accent:${accent}" data-dr-knob="${id}">
        <span>${escape(label)}</span>
        <span class="module-effect-knob__face" aria-hidden="true"><i></i></span>
        <output>${escape(text)}</output>
      </label>`;
  }

  // Envelope: os pontos arrastam (Attack, Decay/Sus.Lev, Sus.Time, Release); o tempo é logarítmico.
  private envelopePoints(envelope: DrummerEnvelope, width: number, height: number): [number, number][] {
    const inset = 14, w = width - inset * 2, h = height - inset * 2, segment = w / 4;
    const x1 = inset + segment * logFraction(envelope.attackMs, ENVELOPE_RANGES.attackMs);
    const x2 = x1 + segment * logFraction(envelope.decayMs, ENVELOPE_RANGES.decayMs);
    const x3 = x2 + segment * logFraction(envelope.sustainTimeMs, ENVELOPE_RANGES.sustainTimeMs);
    const x4 = x3 + segment * logFraction(envelope.releaseMs, ENVELOPE_RANGES.releaseMs);
    const sustainY = inset + h * (-envelope.sustainDb / 60);
    return [[inset, inset + h], [x1, inset], [x2, sustainY], [x3, sustainY], [x4, inset + h]];
  }

  private envelopeSvg(envelope: DrummerEnvelope): string {
    const width = 1000, height = 360;
    const p = this.envelopePoints(envelope, width, height);
    const segment = (width - 28) / 4, h = height - 28;
    const grid = [0, 1, 2, 3, 4].map((i) => `M${14 + segment * i} 14V${14 + h}`).join('')
      + [0, 12, 24, 36, 48, 60].map((db) => `M14 ${14 + h * db / 60}H${14 + segment * 4}`).join('');
    const line = p.map(([x, y], i) => `${i ? 'L' : 'M'}${x.toFixed(1)} ${y.toFixed(1)}`).join('');
    return `
      <svg viewBox="0 0 ${width} ${height}" preserveAspectRatio="none" data-envelope-graph>
        <path class="drummer-envelope__grid" d="${grid}"/>
        <path class="drummer-envelope__fill" d="${line}L${p[4]![0]} ${14 + h}L${p[0]![0]} ${p[0]![1]}Z"/>
        <path class="drummer-envelope__line" d="${line}"/>
        ${p.slice(1).map(([x, y], i) => `<circle cx="${x}" cy="${y}" r="9" data-envelope-point="${i + 1}"/>`).join('')}
      </svg>`;
  }

  private envelopeMarkup(envelope: DrummerEnvelope): string {
    const parameters = [['attack', 'Attack'], ['decay', 'Decay'], ['sustainLevel', 'Sus.Lev'], ['sustainTime', 'Sus.Time'], ['release', 'Release']] as const;
    return `
      <div class="drummer-envelope">
        <div class="drummer-envelope__graph" data-envelope-area>${this.envelopeSvg(envelope)}</div>
        <div class="drummer-envelope__values">
          ${parameters.map(([key, label]) => `<span data-envelope-value="${key}"><strong>${envelopeText(envelope, key)}</strong><small>${label}</small></span>`).join('')}
          <button type="button" data-dr="tuner"><strong>${pitchText(envelope.pitch ?? 0)}</strong><small>Tuner</small></button>
        </div>
      </div>`;
  }

  private eqMarkup(channel: DrummerChannel): string {
    const bands = channel.equalizer.bands.map(toModuleBand);
    return `
      <section class="module-eq-editor drummer-eq">
        <div class="module-eq-editor__plot" data-drummer-eq-plot>
          <svg viewBox="0 0 ${MODULE_EQ_WIDTH} ${MODULE_EQ_HEIGHT}" preserveAspectRatio="none">
            <g class="module-eq-editor__grid">
              <path d="M0 50H1000M0 100H1000M0 150H1000M0 200H1000M0 250H1000M0 300H1000M0 350H1000" />
              <path d="M91 0V400M182 0V400M273 0V400M364 0V400M455 0V400M546 0V400M637 0V400M728 0V400M819 0V400M910 0V400" />
            </g>
            <g class="module-eq-editor__spectrum" aria-hidden="true">
              <path class="rta-fill" data-drummer-rta-fill /><path class="rta-output" data-drummer-rta /><path class="rta-input" data-drummer-rta-input />
            </g>
            ${bands.map((band, index) => {
              const line = createEqCurve([band]);
              return `<g class="module-eq-editor__band-response" style="color:${EQ_COLORS[index]}">
                <path data-drummer-band-fill="${index}" d="${line} L${MODULE_EQ_WIDTH} ${MODULE_EQ_HEIGHT / 2} L0 ${MODULE_EQ_HEIGHT / 2} Z" />
                <path data-drummer-band-line="${index}" d="${line}" /></g>`;
            }).join('')}
            <path class="module-eq-editor__curve" data-drummer-eq-curve d="${createEqCurve(bands)}" />
            <g class="module-eq-editor__bands">
              ${bands.map((band, index) => `
                <g class="module-eq-editor__handle" style="--eq-band-color:${EQ_COLORS[index]}" transform="translate(${eqXFromFrequency(band.frequency)} ${eqYFromGain(band.gain)})" data-drummer-eq-band="${index}">
                  <circle class="module-eq-editor__handle-hit" r="24" /><circle class="module-eq-editor__handle-halo" r="10" /><circle class="module-eq-editor__handle-core" r="6" />
                </g>`).join('')}
            </g>
          </svg>
          <span class="module-eq-editor__frequency module-eq-editor__frequency--low">10 Hz</span>
          <span class="module-eq-editor__frequency module-eq-editor__frequency--high">20 kHz</span>
          <span class="module-eq-editor__gain module-eq-editor__gain--high">+24 dB</span>
          <span class="module-eq-editor__gain module-eq-editor__gain--zero">0 dB</span>
          <span class="module-eq-editor__gain module-eq-editor__gain--low">−24 dB</span>
        </div>
        <div class="module-eq-editor__readouts">
          ${channel.equalizer.bands.map((band, index) => `
            <div class="${index === 0 || index === 4 ? 'has-type' : ''}" data-drummer-eq-readout="${index}">
              <strong>${index + 1}</strong>
              <span data-eq-frequency>${formatEqFrequency(band.frequency)}</span>
              <span data-eq-gain>${formatEqGain(band.gain)}</span>
              <div class="module-eq-shape">
                <label class="module-eq-q-control"><span>Q</span>
                  <input type="range" min="0.1" max="12" step="0.01" value="${band.quality}" data-drummer-eq-q="${index}" aria-label="Fator Q da banda ${index + 1}">
                  <output data-eq-q-value>${band.quality.toFixed(2)}</output></label>
                ${band.type === 0 || band.type === 4 ? `<select data-drummer-eq-slope="${index}" aria-label="Inclinação do corte da banda ${index + 1}">
                  ${Array.from({ length: 8 }, (_, i) => `<option value="${i + 1}" ${i + 1 === band.cutStages ? 'selected' : ''}>${formatEqCutSlope(i + 1)}</option>`).join('')}
                </select>` : ''}
              </div>
              ${index === 0 || index === 4 ? `<div class="module-eq-type-picker" role="group">
                ${(index === 0 ? [[2, 'Band'], [0, 'Low Cut'], [1, 'Shelf']] : [[2, 'Band'], [4, 'High Cut'], [3, 'Shelf']]).map(([type, label]) =>
                  `<button type="button" data-dr="eq-type" data-band="${index}" data-type="${type}" class="${band.type === type ? 'is-selected' : ''}">${label}</button>`).join('')}
              </div>` : ''}
            </div>`).join('')}
        </div>
      </section>`;
  }

  private updateEqDom(channel: DrummerChannel, index: number): void {
    const container = this.element.querySelector<HTMLElement>('.drummer-eq');
    if (!container) return;
    const bands = channel.equalizer.bands.map(toModuleBand);
    const band = bands[index]!;
    container.querySelector(`[data-drummer-eq-band="${index}"]`)?.setAttribute('transform', `translate(${eqXFromFrequency(band.frequency)} ${eqYFromGain(band.gain)})`);
    const line = createEqCurve([band]);
    container.querySelector(`[data-drummer-band-line="${index}"]`)?.setAttribute('d', line);
    container.querySelector(`[data-drummer-band-fill="${index}"]`)?.setAttribute('d', `${line} L${MODULE_EQ_WIDTH} ${MODULE_EQ_HEIGHT / 2} L0 ${MODULE_EQ_HEIGHT / 2} Z`);
    container.querySelector('[data-drummer-eq-curve]')?.setAttribute('d', createEqCurve(bands));
    const readout = container.querySelector(`[data-drummer-eq-readout="${index}"]`);
    const source = channel.equalizer.bands[index]!;
    readout?.querySelector('[data-eq-frequency]')?.replaceChildren(formatEqFrequency(source.frequency));
    readout?.querySelector('[data-eq-gain]')?.replaceChildren(formatEqGain(source.gain));
    readout?.querySelector('[data-eq-q-value]')?.replaceChildren(source.quality.toFixed(2));
  }

  private startSpectrum(): void {
    const input = this.element.querySelector<SVGPathElement>('[data-drummer-rta-input]');
    const output = this.element.querySelector<SVGPathElement>('[data-drummer-rta]');
    const fill = this.element.querySelector<SVGPathElement>('[data-drummer-rta-fill]');
    if (!input || !output || !fill) return;
    const firstX = eqXFromFrequency(20);
    const channel = this.selected;
    const poll = async (): Promise<void> => {
      if (!output.isConnected) return;
      const levels = await this.controller.eqSpectrum(this.module, channel);
      if (!output.isConnected) return;
      const count = levels.length / 2;
      if (count >= 2 && Number.isInteger(count)) {
        for (const [trace, path] of [input, output].entries()) {
          const offset = trace * count;
          const audible = levels.some((v, i) => i >= offset && i < offset + count && v > 0.1 / 102);
          const line = audible ? eqSpectrumPath(levels, offset, count, firstX) : '';
          path.setAttribute('d', line);
          if (trace === 1) fill.setAttribute('d', line ? `${line}L${MODULE_EQ_WIDTH} ${MODULE_EQ_HEIGHT}L${firstX} ${MODULE_EQ_HEIGHT}Z` : '');
        }
      }
      this.spectrumTimer = window.setTimeout(() => { void poll(); }, 1000 / 30);
    };
    void poll();
  }

  private compressorMarkup(channel: DrummerChannel): string {
    const values = channel.compressor.values;
    return `
      <section class="drummer-compressor">
        <div class="drummer-compressor__meters">
          <div class="module-compressor-meter" data-drummer-compressor="0"><span>Input</span><i><b></b></i></div>
          <div class="module-compressor-meter" data-drummer-compressor="1"><span>Output</span><i><b></b></i></div>
        </div>
        <div class="drummer-knobs drummer-knobs--six">
          ${COMPRESSOR_PARAMETERS.map((parameter, index) => {
            const value = values[index] ?? parameter.initial;
            const log = parameter.unit === 'milliseconds';
            const progress = log ? Math.log(value / parameter.min) / Math.log(parameter.max / parameter.min) : (value - parameter.min) / (parameter.max - parameter.min);
            return this.knobMarkup(`compressor:${index}`, parameter.name, progress, formatProcessor(parameter.unit, value), ['#ff4d67', '#ff9f2f', '#25b9ff', '#ff4d67', '#ff9f2f', '#25b9ff'][index]!);
          }).join('')}
        </div>
      </section>`;
  }

  private reverbMarkup(channel: DrummerChannel): string {
    const reverb = channel.reverb;
    const mix = reverb.mixes[reverb.impulse] ?? 0.2, decay = reverb.decays[reverb.impulse] ?? 1, lowCut = reverb.lowCutHz ?? 20;
    const shimmer = reverb.impulse === 4;
    return `
      <section class="drummer-reverb">
        <div class="drummer-segments">
          ${REVERB_NAMES.map((name, index) => `<button type="button" class="${index === reverb.impulse ? 'is-selected' : ''}" data-dr="reverb-space" data-index="${index}">${name}</button>`).join('')}
        </div>
        <div class="drummer-knobs">
          ${this.knobMarkup('reverb:mix', 'Mix', mix, `${Math.round(mix * 100)}%`, '#29d37d')}
          ${this.knobMarkup('reverb:decay', 'Time', (decay - 0.1) / 0.9, `${Math.round(decay * 100)}%`, '#29d37d')}
          ${this.knobMarkup('reverb:lowCut', 'Low Cut', Math.log(lowCut / 20) / Math.log(50), lowCut <= 20.5 ? 'Off' : formatEqFrequency(lowCut), '#29d37d')}
          ${shimmer ? this.knobMarkup('reverb:mod', 'Mod', reverb.modulation ?? 0, `${Math.round((reverb.modulation ?? 0) * 100)}%`, '#29d37d') : ''}
        </div>
      </section>`;
  }

  private delayMarkup(channel: DrummerChannel): string {
    const delay = channel.delay;
    const tempo = delay.sync ? `${this.host.bpm().toFixed(1)} BPM` : delay.milliseconds >= 1000 ? `${(delay.milliseconds / 1000).toFixed(1)} s` : `${Math.round(delay.milliseconds)} ms`;
    return `
      <section class="drummer-delay">
        <div class="drummer-segments">
          <button type="button" class="drummer-sync ${delay.sync ? 'is-selected' : ''}" data-dr="delay-sync">Sync</button>
          ${DELAY_DIVISIONS.map((name, index) => `<button type="button" class="${index === delay.division ? 'is-selected' : ''}" data-dr="delay-division" data-index="${index}">${name}</button>`).join('')}
        </div>
        <div class="drummer-knobs">
          ${this.knobMarkup('delay:ms', 'Tempo', Math.log(delay.milliseconds) / Math.log(2000), tempo, '#a855f7')}
          ${this.knobMarkup('delay:feedback', 'Feedback', delay.feedback / 0.95, `${Math.round(delay.feedback * 100)}%`, '#a855f7')}
          ${this.knobMarkup('delay:mix', 'Mix', delay.mix, `${Math.round(delay.mix * 100)}%`, '#a855f7')}
        </div>
      </section>`;
  }

  // ---- Amp -------------------------------------------------------------------

  private ampMarkup(): string {
    const depth = kitVelocityDepth(this.kit);
    return `
      <section class="drummer-amp">
        <div class="drummer-amp__graph">${this.ampSvg(depth)}</div>
        <div class="drummer-amp__side">
          <strong>Amplificador</strong>
          <input type="range" min="0" max="100" step="1" value="${depth}" data-drummer-amp aria-label="Amplificador">
          <b data-drummer-amp-value>${depth}%</b>
          <small data-drummer-amp-text>${depth === 0 ? 'Volume igual em qualquer toque' : 'Volume segue o velocity'}</small>
        </div>
      </section>`;
  }

  private ampSvg(depth: number): string {
    const gain = (velocity: number) => 1 - (depth / 100) * (1 - Math.pow(clamp(velocity / 127, 0, 1), 1.6));
    const w = 1000, h = 400, inset = 16;
    const points = Array.from({ length: 65 }, (_, step) => `${inset + (w - inset * 2) * step / 64} ${inset + (h - inset * 2) * (1 - gain(127 * step / 64))}`);
    const grid = [0, 1, 2, 3, 4].map((i) => `M${inset + (w - inset * 2) * i / 4} ${inset}V${h - inset}M${inset} ${inset + (h - inset * 2) * i / 4}H${w - inset}`).join('');
    return `<svg viewBox="0 0 ${w} ${h}" preserveAspectRatio="none" data-drummer-amp-graph>
      <path class="drummer-amp__grid" d="${grid}"/>
      <path class="drummer-amp__fill" d="M${points.join('L')}L${w - inset} ${h - inset}L${inset} ${h - inset}Z"/>
      <path class="drummer-amp__line" d="M${points.join('L')}"/>
      <text x="${w - inset}" y="${h - 3}" text-anchor="end">Velocity</text><text x="${inset + 2}" y="12">Volume</text></svg>`;
  }

  // ---- Edit Map --------------------------------------------------------------

  private editMapMarkup(): string {
    const channel = this.channel();
    const maps = channel.mappings ?? [];
    const pedal = this.selected === HIHAT_PEDAL_INDEX;
    const locked = this.kit.mapPresetName === GM_MAP_NAME;
    const last = this.controller.captureLast;
    const repeated = last ? maps.some((map) => sameSource(map, last)) : false;
    let center: string;
    if (locked) center = `<p class="drummer-map__locked">🔒 ${maps.length ? 'GM · travado' : 'GM · sem mapeamento nesta peça'}</p>`;
    else if (this.capturing) {
      center = `
        <div class="drummer-capture${last ? ' has-value' : ''}">
          <strong class="${last ? '' : 'is-waiting'}">${escape(last ? `${mappingTitle(last)} · ${mappingChannelText(last)}` : 'Aguardando nota ou CC…')}</strong>
          <small class="${repeated ? 'is-error' : ''}">${repeated ? 'Essa nota já está mapeada nesta peça.' : last ? 'Toque de novo para trocar; vale sempre a última.' : 'Toque a peça no controlador (qualquer canal MIDI).'}</small>
          <div>${last && !repeated ? '<button type="button" class="drummer-button is-green is-selected" data-dr="capture-apply">Aplicar</button>' : ''}
            <button type="button" class="drummer-button is-red" data-dr="capture-cancel">Cancelar</button></div>
        </div>`;
    } else if (maps.length < MAPPING_LIMIT) center = '<button type="button" class="drummer-map__add" data-dr="capture" aria-label="Mapear nota ou CC">+</button>';
    else center = `<p class="drummer-map__note">Esta peça já tem ${MAPPING_LIMIT} mapeamentos.</p>`;
    const hint = locked ? 'Preset GM: as notas são fixas. Clique direito no mapeamento para ajustar a sensibilidade. Para montar o seu mapa, escolha o Empty.'
      : pedal ? 'Pressionado: o hihat sai fechado; solto, aberto. Pedal de expressão (CC) tem também o semi-open. Clique direito no slot para a curva.'
        : maps.length ? 'Clique direito (ou segure) no mapeamento para ajustar a curva de velocity.' : '';
    return `
      <section class="drummer-map">
        <header><strong>Edit Map · ${escape(channel.name)}</strong><small>${maps.length} de ${MAPPING_LIMIT}</small></header>
        ${maps.length ? `<div class="drummer-map__slots">${maps.map((map) => `
          <div class="drummer-map__slot" data-map-slot="${escape(map.id)}">
            <div><strong>${escape(mappingTitle(map))}</strong>
              <small>${escape(`${mappingChannelText(map)} · ${VELOCITY_MODES[map.velocity.mode] ?? ''}${map.velocity.ceiling < 127 ? ` · Lim ${map.velocity.ceiling}` : ''}${pedal && map.velocity.inverted ? ' · Invertido' : ''}`)}</small></div>
            ${locked ? '' : `<button type="button" class="drummer-button is-red" data-dr="map-delete" data-id="${escape(map.id)}" aria-label="Remover ${escape(mappingTitle(map))}">🗑</button>`}
          </div>`).join('')}</div>` : ''}
        <div class="drummer-map__center">${center}</div>
        ${hint ? `<p class="drummer-map__note">${hint}</p>` : ''}
      </section>`;
  }

  private velocityOverlay(id: string): string {
    const channel = this.channel();
    const map = channel.mappings?.find((item) => item.id === id);
    if (!map) return '';
    const velocity = map.velocity;
    const points = velocityPoints(velocity), inputs = velocityInputs(velocity);
    const w = 1000, h = 400, inset = 14;
    const x = (value: number) => inset + (w - inset * 2) * value / 127;
    const y = (value: number) => inset + (h - inset * 2) * (1 - value / 127);
    const curve = Array.from({ length: 128 }, (_, v) => `${x(v)} ${y(v === 0 ? points[0]! : applyVelocity({ ...velocity, ceiling: 127 }, v))}`);
    return `
      <div class="drummer-dialog drummer-dialog--wide">
        <header><strong>${escape(`Velocity · ${channel.name} · ${mappingTitle(map)}`)}</strong>
          <button type="button" class="drummer-back" data-dr="overlay-close">Fechar</button></header>
        <div class="drummer-velocity__modes">
          ${VELOCITY_MODES.map((mode, index) => `<button type="button" class="drummer-tab${velocity.mode === index ? ' is-selected' : ''}" style="--tab-color:#a855f7" data-dr="velocity-mode" data-index="${index}">${mode}</button>`).join('')}
          ${this.selected === HIHAT_PEDAL_INDEX ? `<button type="button" class="drummer-button ${velocity.inverted ? 'is-green is-selected' : 'is-grey'}" data-dr="velocity-invert">Inverter</button>` : ''}
        </div>
        <div class="drummer-velocity">
          <svg viewBox="0 0 ${w} ${h}" preserveAspectRatio="none" data-velocity-graph>
            <path class="drummer-amp__grid" d="${[0, 1, 2, 3, 4].map((i) => `M${inset + (w - inset * 2) * i / 4} ${inset}V${h - inset}M${inset} ${inset + (h - inset * 2) * i / 4}H${w - inset}`).join('')}"/>
            <path class="drummer-velocity__line" d="M${curve.join('L')}"/>
            <path class="drummer-velocity__ceiling" d="M${inset} ${y(velocity.ceiling)}H${w - inset}"/>
            ${points.map((value, index) => `<circle cx="${x(inputs[index]!)}" cy="${y(value)}" r="12" data-velocity-point="${index}"/>`).join('')}
          </svg>
          <div class="drummer-velocity__side">
            <strong>Limitador</strong>
            <input type="range" min="1" max="127" step="1" value="${velocity.ceiling}" data-velocity-ceiling aria-label="Limitador">
            <b>${velocity.ceiling}</b>
          </div>
        </div>
        ${velocity.mode === 3 ? `<label class="drummer-velocity__fixed">Fixed: ${velocity.fixed}
          <input type="range" min="1" max="127" step="1" value="${velocity.fixed}" data-velocity-fixed aria-label="Velocity fixo"></label>` : ''}
      </div>`;
  }

  // ---- Mixer (embaixo) -------------------------------------------------------

  private renderMixer(): void {
    const mixer = this.element.querySelector<HTMLElement>('[data-drummer-mixer]');
    if (!mixer) return;
    const indices = this.tab === 'Edit Map' ? MAPPABLE_INDICES : [...Array(CHANNEL_COUNT).keys(), MASTER_INDEX];
    mixer.innerHTML = indices.map((index) => this.stripMarkup(index)).join('');
    mixer.classList.toggle('is-edit-map', this.tab === 'Edit Map');
  }

  private stripMarkup(index: number): string {
    const channel = this.channel(index);
    const active = this.tab !== 'Kit' && this.selected === index;
    const master = index === MASTER_INDEX;
    const pedal = index === HIHAT_PEDAL_INDEX;
    const dbText = channel.volume <= 0 ? '−∞' : faderDecibels(channel.volume).toFixed(1);
    return `
      <div class="drummer-strip${active ? ' is-active' : ''}${master ? ' is-master' : ''}${channel.enabled ? '' : ' is-off'}" data-strip="${index}">
        <strong>${escape(channel.name.toUpperCase())}</strong>
        ${pedal ? this.pedalLampMarkup() : `
        <div class="drummer-fader" data-fader="${index}" style="--fader:${channel.volume}" aria-label="Volume ${escape(channel.name)}">
          <span class="drummer-fader__meter"><i data-meter-left="${index}"></i><i data-meter-right="${index}"></i></span>
          <span class="drummer-fader__track"></span>
          <span class="drummer-fader__cap"><small data-fader-db>${dbText}</small></span>
          ${channel.pan ? `<em class="drummer-fader__pan">${panText(channel.pan)}</em>` : ''}
        </div>`}
        <button type="button" class="drummer-button ${channel.enabled ? 'is-green is-selected' : 'is-grey'}" data-dr="channel-on" data-index="${index}" aria-label="Habilitar ${escape(channel.name)}">On</button>
      </div>`;
  }

  private pedalLampMarkup(): string {
    const mapped = (this.kit.hihatPedal?.mappings ?? []).length > 0;
    const stage = mapped ? this.controller.pedal.get(this.module) ?? 'open' : 'closed';
    const text = stage === 'closed' ? 'FECHADO' : stage === 'semiOpen' ? 'SEMI' : 'ABERTO';
    return `<div class="drummer-pedal-lamp is-${stage}" data-pedal-lamp><b>${stage === 'closed' ? '▼' : stage === 'semiOpen' ? '–' : '△'}</b><small>${text}</small></div>`;
  }

  private renderPedalLamps(): void {
    for (const lamp of this.element.querySelectorAll<HTMLElement>('[data-pedal-lamp]')) lamp.outerHTML = this.pedalLampMarkup();
  }

  private startMeters(): void {
    let previous = performance.now();
    const tick = async (): Promise<void> => {
      if (!this.element.isConnected) return;
      const values = await this.controller.peaks(this.module);
      const now = performance.now();
      const fall = Math.min(1, (now - previous) / 450);
      previous = now;
      const position = (peak: number) => (peak <= 0.001 ? 0 : clamp((20 * Math.log10(peak) + 60) / 60, 0, 1));
      for (let index = 0; index <= CHANNEL_COUNT; index++) {
        const meter = this.meters[index]!;
        const left = position(values[index * 2] ?? 0), right = position(values[index * 2 + 1] ?? 0);
        meter.left = left >= meter.left ? left : meter.left - (meter.left - left) * fall;
        meter.right = right >= meter.right ? right : meter.right - (meter.right - right) * fall;
        const target = index === CHANNEL_COUNT ? MASTER_INDEX : index;
        this.element.querySelector<HTMLElement>(`[data-meter-left="${target}"]`)?.style.setProperty('--level', String(meter.left));
        this.element.querySelector<HTMLElement>(`[data-meter-right="${target}"]`)?.style.setProperty('--level', String(meter.right));
      }
      // Compressor do canal aberto: entrada e saída dele.
      const offset = (CHANNEL_COUNT + 1) * 2 + this.selected * 2;
      for (const side of [0, 1]) {
        this.element.querySelector<HTMLElement>(`[data-drummer-compressor="${side}"] b`)?.style.setProperty('--level', String(position(values[offset + side] ?? 0)));
      }
      this.meterTimer = window.setTimeout(() => { void tick(); }, 1000 / 30);
    };
    void tick();
  }

  // ---- Janelas flutuantes ----------------------------------------------------

  private renderOverlay(): void {
    const container = this.element.querySelector<HTMLElement>('[data-drummer-overlay]');
    if (!container) return;
    const overlay = this.overlay;
    container.hidden = overlay === null;
    if (!overlay) { container.innerHTML = ''; return; }
    switch (overlay.kind) {
      case 'pieces': container.innerHTML = this.piecesOverlay(); break;
      case 'presets': container.innerHTML = this.presetsOverlay(overlay.presetKind!); break;
      case 'save': container.innerHTML = this.saveOverlay(overlay.presetKind!); break;
      case 'conflict': container.innerHTML = this.confirmOverlay('Já existe um preset com esse nome',
        `“${overlay.name}” já está salvo. Quer salvar por cima ou criar outro com o próximo número?`,
        [['conflict-overwrite', 'Salvar por cima', 'is-green is-selected'], ['conflict-next', 'Criar outro', 'is-grey'], ['overlay-close', 'Cancelar', 'is-grey']]); break;
      case 'delete': {
        const preset = overlay.preset!;
        container.innerHTML = this.confirmOverlay(preset.kind === 'kit' ? 'Deletar kit?' : 'Deletar preset?',
          preset.kind === 'kit' ? `O kit ${preset.name} sai da lista. Os módulos que já estão com ele continuam como estão.`
            : `O preset ${preset.name} sai da lista. Os canais que já usam esses ajustes continuam como estão.`,
          [['delete-confirm', 'Deletar', 'is-red is-selected'], ['overlay-close', 'Cancelar', 'is-grey']]);
        break;
      }
      case 'velocity': container.innerHTML = this.velocityOverlay(overlay.mappingId!); break;
      case 'map-delete': {
        const map = this.channel().mappings?.find((item) => item.id === overlay.mappingId);
        container.innerHTML = map ? this.confirmOverlay('Remover mapeamento?', `${mappingTitle(map)} · ${mappingChannelText(map)} deixa de tocar ${this.channel().name}.`,
          [['map-delete-confirm', 'Remover', 'is-red is-selected'], ['overlay-close', 'Cancelar', 'is-grey']]) : '';
        break;
      }
      case 'screens': container.innerHTML = `
        <div class="drummer-menu" style="top:${this.screenMenuTop()}px">
          ${TABS.map((tab) => `<button type="button" class="${tab === this.tab ? 'is-selected' : ''}" data-dr="screen" data-tab="${tab}">${tab === this.tab ? '✓ ' : ''}${tab}</button>`).join('')}
        </div>`; break;
    }
    container.classList.toggle('is-menu', overlay.kind === 'screens');
    this.fillImages(container);
    if (overlay.kind === 'save') {
      const input = container.querySelector<HTMLInputElement>('[data-save-name]');
      input?.focus();
      input?.select();
    }
  }

  private screenMenuTop(): number {
    const button = this.element.querySelector<HTMLElement>('.drummer-screen-menu');
    const box = this.element.getBoundingClientRect();
    return button ? button.getBoundingClientRect().bottom - box.top + 4 : 50;
  }

  private confirmOverlay(title: string, message: string, buttons: [string, string, string][]): string {
    return `
      <div class="drummer-dialog drummer-dialog--small" role="alertdialog">
        <strong>${escape(title)}</strong><p>${escape(message)}</p>
        <div class="drummer-dialog__buttons">${buttons.map(([action, label, style]) => `<button type="button" class="drummer-button ${style}" data-dr="${action}">${label}</button>`).join('')}</div>
      </div>`;
  }

  private presetList(kind: PresetKind): { list: ParameterPreset[]; factory: boolean; category: 'User' | 'Bronze' | null } {
    const categorized = kind === 'kit' || kind === 'map';
    const category = categorized ? (kind === 'map' ? this.mapCategory : this.kitCategory) : null;
    const factory = category === 'Bronze';
    const list = factory ? (kind === 'map' ? BRONZE_MAPS : FACTORY_KITS) : [...builtIns(kind), ...this.controller.userPresets(kind)];
    return { list, factory, category };
  }

  private presetsOverlay(kind: PresetKind): string {
    const { list, factory, category } = this.presetList(kind);
    const channel = this.channel();
    const current = kind === 'kit' ? this.kit.presetName : kind === 'map' ? this.kit.mapPresetName : channel.presetNames?.[kind];
    const title = kind === 'kit' ? 'Presets do Bronze Drummer' : kind === 'map' ? 'Presets do Edit Map' : `Presets de ${PRESET_KIND_TITLES[kind]} · ${channel.name}`;
    const empty = factory ? 'Ainda não há presets Bronze.'
      : kind === 'kit' ? 'Nenhum kit salvo. Use o Save do topo para guardar o kit inteiro.'
        : kind === 'map' ? 'Nenhum mapa salvo. Use o Save para guardar o Edit Map inteiro.'
          : 'Nenhum preset salvo. Use o Save para guardar os ajustes deste canal.';
    return `
      <div class="drummer-dialog">
        <header><strong>${escape(title)}</strong><button type="button" class="drummer-back" data-dr="overlay-close">Fechar</button></header>
        ${category ? `<div class="drummer-dialog__tabs">
          ${(['User', 'Bronze'] as const).map((value) => `<button type="button" class="drummer-tab${category === value ? ' is-selected' : ''}" style="--tab-color:${value === 'User' ? '#2f7ce6' : '#cd7f32'}" data-dr="preset-category" data-category="${value}">${value}</button>`).join('')}
        </div>` : ''}
        ${list.length ? `<div class="drummer-preset-grid">
          ${list.map((preset) => `
            <button type="button" class="${preset.name === current ? 'is-chosen' : ''}" data-dr="preset-apply" data-id="${escape(preset.id)}" data-deletable="${!factory && !isBuiltIn(preset)}">
              ${escape(preset.name)}
              ${this.presetHeld === preset.id ? `<span class="drummer-preset-grid__delete" data-dr="preset-delete" data-id="${escape(preset.id)}">🗑 Deletar</span>` : ''}
            </button>`).join('')}
        </div>` : `<p class="drummer-dialog__empty">${empty}</p>`}
      </div>`;
  }

  private saveOverlay(kind: PresetKind): string {
    const name = this.saveName.trim();
    const reserved = isReservedName(name, kind);
    return `
      <div class="drummer-dialog drummer-dialog--small">
        <strong>${kind === 'kit' ? 'Salvar preset do kit' : kind === 'map' ? 'Salvar preset do Edit Map' : `Salvar preset de ${PRESET_KIND_TITLES[kind]}`}</strong>
        <input type="text" value="${escape(this.saveName)}" data-save-name placeholder="Nome do preset" maxlength="60">
        <small class="drummer-dialog__warning" data-save-warning ${reserved ? '' : 'hidden'}>${kind === 'map' ? 'GM e Empty são presets fixos: escolha outro nome.' : 'Default é um preset de fábrica: escolha outro nome.'}</small>
        <div class="drummer-dialog__buttons">
          <button type="button" class="drummer-button is-grey" data-dr="overlay-close">Cancelar</button>
          <button type="button" class="drummer-button is-green is-selected" data-dr="save-confirm" ${!name || reserved ? 'disabled' : ''}>Salvar</button>
        </div>
      </div>`;
  }

  private setOverlay(overlay: Overlay | null): void {
    if (overlay?.kind !== 'presets') this.presetHeld = null;
    this.overlay = overlay;
    this.renderOverlay();
  }

  // ---- Presets ---------------------------------------------------------------

  private confirmSave(kind: PresetKind, name: string): void {
    if (!name) return;
    if (this.controller.presetExists(name, kind)) this.setOverlay({ kind: 'conflict', presetKind: kind, name });
    else this.storePreset(kind, name);
  }

  private storePreset(kind: PresetKind, name: string): void {
    this.setOverlay(null);
    const kit = this.controller.kits.get(this.module);
    if (!kit) return;
    if (kind === 'kit') {
      // O kit inteiro: vira o preset atual do módulo e fica salvo (verde).
      const value = clone(kit);
      value.presetName = name;
      // Preset novo sorteia a foto da bateria; salvar por cima mantém a foto que ele já tinha.
      const previous = this.controller.userPresets('kit').find((preset) => preset.name.toLowerCase() === name.toLowerCase());
      value.image = previous?.kit?.image ?? randomPhoto(value.image);
      this.controller.storePreset({ kind: 'kit', name, kit: value });
      this.controller.kits.set(this.module, value);
      this.controller.saveKit(this.module);
      this.controller.changed();
      this.render();
      return;
    }
    if (kind === 'map') {
      this.controller.storePreset({ kind: 'map', name, map: kitMappings(kit) });
      this.edit((target) => { target.mapPresetName = name; });
      return;
    }
    const channel = this.channel();
    const preset: Omit<ParameterPreset, 'id'> = { kind, name };
    if (kind === 'envelope') preset.envelope = channel.envelope;
    if (kind === 'equalizer') preset.equalizer = channel.equalizer;
    if (kind === 'compressor') preset.compressor = channel.compressor;
    if (kind === 'reverb') preset.reverb = channel.reverb;
    if (kind === 'delay') preset.delay = channel.delay;
    this.controller.storePreset(preset);
    this.edit(() => { channel.presetNames = { ...(channel.presetNames ?? {}), [kind]: name }; });
  }

  private applyPreset(preset: ParameterPreset): void {
    const kind = preset.kind;
    this.setOverlay(null);
    if (kind === 'kit') {
      if (!preset.kit) return;
      const value = migrateKit(preset.kit);
      if (value.channels.length !== CHANNEL_COUNT) return;
      value.presetName = preset.name;
      // O mapa (Edit Map) é do controlador de quem toca: trocar de kit não apaga.
      const current = this.kit;
      setKitMappings(value, kitMappings(current));
      if (current.mapPresetName) value.mapPresetName = current.mapPresetName; else delete value.mapPresetName;
      this.controller.kits.set(this.module, value);
      this.controller.saveKit(this.module);
      this.controller.changed();
      this.render();
      return;
    }
    if (kind === 'map') {
      this.edit((kit) => { setKitMappings(kit, preset.map ?? {}); kit.mapPresetName = preset.name; });
      return;
    }
    this.edit(() => {
      const channel = this.channel();
      if (kind === 'envelope' && preset.envelope) channel.envelope = { ...clone(preset.envelope), enabled: channel.envelope.enabled };
      else if (kind === 'equalizer' && preset.equalizer) channel.equalizer = { ...clone(preset.equalizer), enabled: channel.equalizer.enabled };
      else if (kind === 'compressor' && preset.compressor) channel.compressor = { ...clone(preset.compressor), enabled: channel.compressor.enabled };
      else if (kind === 'reverb' && preset.reverb) channel.reverb = { ...clone(preset.reverb), enabled: channel.reverb.enabled };
      else if (kind === 'delay' && preset.delay) channel.delay = { ...clone(preset.delay), enabled: channel.delay.enabled };
      else return;
      channel.presetNames = { ...(channel.presetNames ?? {}), [kind]: preset.name };
    });
  }

  private findPreset(id: string): ParameterPreset | undefined {
    return [...FACTORY_KITS, ...BRONZE_MAPS, ...builtIns('map'), ...builtIns('envelope'), ...this.controller.presets].find((preset) => preset.id === id);
  }

  // ---- Knob ampliado ---------------------------------------------------------

  private focusKnob(label: string, min: number, max: number, step: number, value: number, format: (value: number) => string,
    accent: string, onInput: (value: number) => void): void {
    const input = this.knob.querySelector('input')!;
    const output = this.knob.querySelector('output')!;
    const show = (current: number) => {
      const progress = (current - min) / (max - min);
      this.knob.style.setProperty('--knob-angle', `${-135 + clamp(progress, 0, 1) * 270}deg`);
      this.knob.style.setProperty('--knob-progress', String(progress));
      output.value = format(current);
      input.setAttribute('aria-valuetext', output.value);
    };
    this.knob.querySelector('span')!.textContent = label;
    this.knob.style.setProperty('--knob-accent', accent);
    Object.assign(input, { min: String(min), max: String(max), step: String(step), value: String(value) });
    input.setAttribute('aria-label', label);
    show(value);
    this.knobInput = (next) => { onInput(next); show(next); };
    this.host.showKnobFocus(input);
  }

  private openKnob(id: string): void {
    const [group, key] = id.split(':') as [string, string];
    const channel = this.channel();
    const refresh = () => {
      const editor = this.element.querySelector<HTMLElement>('.drummer-effects__editor');
      if (editor) editor.innerHTML = this.effectEditorMarkup(this.channel());
    };
    const apply = (change: () => void) => { change(); this.controller.changed(); this.renderHeader(); refresh(); };
    if (group === 'compressor') {
      const index = Number(key);
      const parameter = COMPRESSOR_PARAMETERS[index]!;
      const log = parameter.unit === 'milliseconds';
      const toValue = (position: number) => (log ? parameter.min * (parameter.max / parameter.min) ** position : parameter.min + position * (parameter.max - parameter.min));
      const current = channel.compressor.values[index] ?? parameter.initial;
      const position = log ? Math.log(current / parameter.min) / Math.log(parameter.max / parameter.min) : (current - parameter.min) / (parameter.max - parameter.min);
      this.focusKnob(parameter.name, 0, 1, 0.001, position, (value) => formatProcessor(parameter.unit, toValue(value)), '#ffd23f', (value) => apply(() => {
        channel.compressor.values[index] = Math.round(toValue(value) * 100) / 100;
      }));
      return;
    }
    if (group === 'reverb') {
      const reverb = channel.reverb;
      if (key === 'mix') this.focusKnob('Mix', 0, 1, 0.01, reverb.mixes[reverb.impulse] ?? 0.2, (v) => `${Math.round(v * 100)}%`, '#29d37d', (v) => apply(() => { reverb.mixes[reverb.impulse] = v; }));
      if (key === 'decay') this.focusKnob('Time', 0.1, 1, 0.01, reverb.decays[reverb.impulse] ?? 1, (v) => `${Math.round(v * 100)}%`, '#29d37d', (v) => apply(() => { reverb.decays[reverb.impulse] = v; }));
      if (key === 'lowCut') {
        this.focusKnob('Low Cut', 0, 1, 0.001, Math.log((reverb.lowCutHz ?? 20) / 20) / Math.log(50), (v) => (20 * 50 ** v <= 20.5 ? 'Off' : formatEqFrequency(20 * 50 ** v)), '#29d37d',
          (v) => apply(() => { const hz = 20 * 50 ** v; if (hz <= 20.5) delete reverb.lowCutHz; else reverb.lowCutHz = Math.round(hz); }));
      }
      if (key === 'mod') this.focusKnob('Mod', 0, 1, 0.01, reverb.modulation ?? 0, (v) => `${Math.round(v * 100)}%`, '#29d37d', (v) => apply(() => { if (v <= 0) delete reverb.modulation; else reverb.modulation = v; }));
      return;
    }
    if (group === 'delay') {
      const delay = channel.delay;
      if (key === 'ms') {
        if (delay.sync) return;
        this.focusKnob('Tempo', 0, 1, 0.001, Math.log(delay.milliseconds) / Math.log(2000), (v) => { const ms = 2000 ** v; return ms >= 1000 ? `${(ms / 1000).toFixed(1)} s` : `${Math.round(ms)} ms`; },
          '#a855f7', (v) => apply(() => { delay.milliseconds = clamp(Math.round(2000 ** v), 1, 2000); }));
      }
      if (key === 'feedback') this.focusKnob('Feedback', 0, 0.95, 0.01, delay.feedback, (v) => `${Math.round(v * 100)}%`, '#a855f7', (v) => apply(() => { delay.feedback = v; }));
      if (key === 'mix') this.focusKnob('Mix', 0, 1, 0.01, delay.mix, (v) => `${Math.round(v * 100)}%`, '#a855f7', (v) => apply(() => { delay.mix = v; }));
    }
  }

  private openPan(index: number): void {
    if (index === HIHAT_PEDAL_INDEX) return;
    const channel = this.channel(index);
    this.focusKnob(`Pan ${channel.name}`, -1, 1, 0.02, channel.pan ?? 0, panText, '#e8ad70', (value) => {
      if (Math.abs(value) < 0.01) delete channel.pan; else channel.pan = value;
      this.controller.changed();
      this.renderHeader();
      const strip = this.element.querySelector(`[data-strip="${index}"]`);
      if (strip) strip.outerHTML = this.stripMarkup(index);
    });
  }

  private openTuner(): void {
    const channel = this.channel();
    this.focusKnob('Tuner', -12, 12, 0.1, channel.envelope.pitch ?? 0, pitchText, '#f0ad66', (value) => {
      const rounded = Math.round(value * 10) / 10;
      channel.envelope.pitch = Math.abs(rounded) < 0.05 ? 0 : rounded;
      this.controller.changed();
      this.renderHeader();
      const button = this.element.querySelector('[data-dr="tuner"] strong');
      if (button) button.textContent = pitchText(channel.envelope.pitch);
    });
  }

  // ---- Eventos ---------------------------------------------------------------

  private handleKey(event: KeyboardEvent): void {
    if (event.key === 'Escape') {
      event.stopPropagation();
      if (this.overlay) this.setOverlay(null); else this.close();
    }
    if (event.key === 'Enter' && this.overlay?.kind === 'save') {
      const name = this.saveName.trim();
      if (name && !isReservedName(name, this.overlay.presetKind!)) this.confirmSave(this.overlay.presetKind!, name);
    }
  }

  private handleClick(event: MouseEvent): void {
    const target = event.target as Element;
    const overlayBackdrop = target.matches('[data-drummer-overlay]');
    if (overlayBackdrop) { this.setOverlay(null); return; }
    const button = target.closest<HTMLElement>('[data-dr]');
    if (!button || (button as HTMLButtonElement).disabled) return;
    const action = button.dataset.dr!;
    const kit = this.controller.kits.get(this.module);
    switch (action) {
      case 'close': this.close(); return;
      case 'screens': this.setOverlay(this.overlay?.kind === 'screens' ? null : { kind: 'screens' }); return;
      case 'screen': {
        const tab = button.dataset.tab as Tab;
        this.overlay = null;
        if (this.capturing) { this.capturing = false; this.controller.stopCapture(); }
        this.tab = tab;
        this.render();
        return;
      }
      case 'overlay-close': this.setOverlay(null); return;
      case 'kit-presets':
        this.kitCategory = FACTORY_KITS.some((preset) => preset.name === this.kit.presetName) ? 'Bronze' : 'User';
        this.setOverlay({ kind: 'presets', presetKind: 'kit' });
        return;
      case 'presets': {
        const kind = button.dataset.kind as PresetKind;
        if (kind === 'map') this.mapCategory = BRONZE_MAPS.some((preset) => preset.name === this.kit.mapPresetName) ? 'Bronze' : 'User';
        this.setOverlay({ kind: 'presets', presetKind: kind });
        return;
      }
      case 'preset-category': {
        const category = button.dataset.category as 'User' | 'Bronze';
        if (this.overlay?.presetKind === 'map') this.mapCategory = category; else this.kitCategory = category;
        this.presetHeld = null;
        this.renderOverlay();
        return;
      }
      case 'preset-delete': {
        event.stopPropagation();
        const preset = this.findPreset(button.dataset.id ?? '');
        if (preset) this.setOverlay({ kind: 'delete', preset });
        return;
      }
      case 'preset-apply': {
        if (this.presetHeld) { this.presetHeld = null; this.renderOverlay(); return; }
        const preset = this.findPreset(button.dataset.id ?? '');
        if (preset) this.applyPreset(preset);
        return;
      }
      case 'delete-confirm': {
        const preset = this.overlay?.preset;
        if (preset) this.controller.removePreset(preset.id);
        this.setOverlay(null);
        return;
      }
      case 'kit-save': {
        // Save: grava por cima do preset selecionado, sem perguntar o nome.
        const name = this.kit.presetName;
        if (name && !isReservedName(name, 'kit')) this.storePreset('kit', name);
        return;
      }
      case 'save': {
        const kind = button.dataset.kind as PresetKind;
        this.saveName = defaultPresetName(kind);
        this.setOverlay({ kind: 'save', presetKind: kind });
        return;
      }
      case 'save-confirm': {
        const kind = this.overlay?.presetKind;
        const name = this.saveName.trim();
        if (kind && name && !isReservedName(name, kind)) this.confirmSave(kind, name);
        return;
      }
      case 'conflict-overwrite': if (this.overlay?.presetKind && this.overlay.name) this.storePreset(this.overlay.presetKind, this.overlay.name); return;
      case 'conflict-next':
        if (this.overlay?.presetKind && this.overlay.name) this.storePreset(this.overlay.presetKind, this.controller.nextPresetName(this.overlay.name, this.overlay.presetKind));
        return;
      case 'pieces': this.setOverlay({ kind: 'pieces' }); return;
      case 'piece': {
        const index = Number(button.dataset.index);
        this.overlay = null;
        this.edit(() => { const channel = this.channel(this.pieceIndex); channel.piece = index; refreshPieceKey(channel); });
        return;
      }
      case 'step': {
        const direction = Number(button.dataset.direction);
        this.edit(() => {
          const channel = this.channel(this.pieceIndex);
          const count = channelPieces(channel).length;
          if (count === 0) return;
          channel.piece = (channel.piece + direction + count) % count;
          refreshPieceKey(channel);
        });
        return;
      }
      case 'effect': this.effect = button.dataset.effect as Effect; this.renderBody(); return;
      case 'effect-power':
        this.edit(() => {
          const channel = this.channel();
          const toggle = (target: { enabled: boolean }) => { target.enabled = !target.enabled; };
          if (this.effect === 'Envelope') toggle(channel.envelope);
          else if (this.effect === 'EQ') toggle(channel.equalizer);
          else if (this.effect === 'Compressor') toggle(channel.compressor);
          else if (this.effect === 'Reverb') toggle(channel.reverb);
          else toggle(channel.delay);
        });
        return;
      case 'eq-type': {
        const band = Number(button.dataset.band), type = Number(button.dataset.type);
        this.edit(() => { const target = this.channel().equalizer.bands[band]; if (target) target.type = type; });
        return;
      }
      case 'reverb-space': {
        const index = Number(button.dataset.index);
        this.edit(() => {
          const reverb = this.channel().reverb;
          // O Mix acompanha a troca de ambiente.
          reverb.mixes[index] = reverb.mixes[reverb.impulse] ?? 0.2;
          reverb.impulse = index;
        });
        return;
      }
      case 'delay-sync': this.edit(() => { const delay = this.channel().delay; delay.sync = !delay.sync; }); return;
      case 'delay-division': this.edit(() => { this.channel().delay.division = Number(button.dataset.index); }); return;
      case 'tuner': this.openTuner(); return;
      case 'channel-on': {
        const index = Number(button.dataset.index);
        this.edit(() => { const channel = this.channel(index); channel.enabled = !channel.enabled; });
        return;
      }
      case 'capture': this.capturing = true; this.controller.startCapture(); this.renderBody(); return;
      case 'capture-cancel': this.capturing = false; this.controller.stopCapture(); this.renderBody(); return;
      case 'capture-apply': {
        const last = this.controller.captureLast;
        if (!last || !kit) return;
        const channel = this.channel();
        const maps = channel.mappings ?? [];
        if (maps.length >= MAPPING_LIMIT || maps.some((map) => sameSource(map, last))) return;
        this.capturing = false;
        this.controller.stopCapture();
        this.edit(() => { channel.mappings = [...maps, { ...clone(last), id: newUUID() }]; });
        return;
      }
      case 'map-delete': {
        const id = button.dataset.id;
        const map = this.channel().mappings?.find((item) => item.id === id);
        if (!map) return;
        this.setOverlay(null);
        this.setOverlay({ kind: 'map-delete', mappingId: map.id });
        return;
      }
      case 'map-delete-confirm': {
        const id = this.overlay?.mappingId;
        this.overlay = null;
        this.edit(() => { const channel = this.channel(); channel.mappings = (channel.mappings ?? []).filter((item) => item.id !== id); });
        return;
      }
      case 'velocity-mode': this.editVelocity((velocity) => { velocity.mode = Number(button.dataset.index); }); return;
      case 'velocity-invert': this.editVelocity((velocity) => { if (velocity.inverted) delete velocity.inverted; else velocity.inverted = true; }); return;
    }
  }

  private handleContextMenu(event: MouseEvent): void {
    const target = event.target as Element;
    const strip = target.closest<HTMLElement>('[data-strip]');
    const slot = target.closest<HTMLElement>('[data-map-slot]');
    const preset = target.closest<HTMLElement>('[data-dr="preset-apply"]');
    if (strip) { event.preventDefault(); this.openPan(Number(strip.dataset.strip)); return; }
    if (slot) { event.preventDefault(); this.setOverlay({ kind: 'velocity', mappingId: slot.dataset.mapSlot! }); return; }
    if (preset) {
      event.preventDefault();
      if (preset.dataset.deletable === 'true') { this.presetHeld = preset.dataset.id ?? null; this.renderOverlay(); }
    }
  }

  private handlePointerDown(event: PointerEvent): void {
    if (event.pointerType === 'mouse' && event.button !== 0) return;
    const target = event.target as Element;
    const spot = target.closest<HTMLElement>('[data-kit-spot]');
    if (spot) { event.preventDefault(); this.controller.play(this.module, Number(spot.dataset.kitSpot), 100); return; }
    const pad = target.closest<HTMLElement>('[data-drum-pad]');
    if (pad) {
      event.preventDefault();
      // A altura do toque é o velocity: embaixo fraco, em cima forte (127).
      const box = pad.getBoundingClientRect();
      const velocity = clamp(Math.round(1 + (1 - clamp((event.clientY - box.top) / Math.max(1, box.height), 0, 1)) * 126), 1, 127);
      const label = pad.querySelector<HTMLElement>('.drummer-pad__velocity');
      if (label) label.textContent = `Vel ${velocity}`;
      this.controller.play(this.module, Number(pad.dataset.drumPad), velocity);
      return;
    }
    const knob = target.closest<HTMLElement>('[data-dr-knob]');
    if (knob) { event.preventDefault(); this.openKnob(knob.dataset.drKnob!); return; }
    const strip = target.closest<HTMLElement>('[data-strip]');
    if (strip && !target.closest('[data-dr]')) {
      const index = Number(strip.dataset.strip);
      // Tocar em qualquer parte do canal acende o canal para editar (fora da aba Kit).
      if (this.tab !== 'Kit' && this.selected !== index) {
        this.selected = index;
        this.renderBody();
        for (const element of this.element.querySelectorAll<HTMLElement>('[data-strip]')) {
          element.classList.toggle('is-active', Number(element.dataset.strip) === index);
        }
      }
      const fader = target.closest<HTMLElement>('[data-fader]');
      if (fader) this.dragFader(event, fader, index);
      // Segurar o canal abre o Pan.
      window.clearTimeout(this.holdTimer);
      const startX = event.clientX, startY = event.clientY;
      this.holdTimer = window.setTimeout(() => this.openPan(index), 500);
      const cancel = (move: PointerEvent) => {
        if (move.type === 'pointermove' && Math.hypot(move.clientX - startX, move.clientY - startY) < 10) return;
        window.clearTimeout(this.holdTimer);
        window.removeEventListener('pointermove', cancel);
        window.removeEventListener('pointerup', cancel);
      };
      window.addEventListener('pointermove', cancel);
      window.addEventListener('pointerup', cancel);
      return;
    }
    const slot = target.closest<HTMLElement>('[data-map-slot]');
    if (slot && !target.closest('[data-dr]')) {
      window.clearTimeout(this.holdTimer);
      this.holdTimer = window.setTimeout(() => this.setOverlay({ kind: 'velocity', mappingId: slot.dataset.mapSlot! }), 450);
      window.addEventListener('pointerup', () => window.clearTimeout(this.holdTimer), { once: true });
      return;
    }
    const preset = target.closest<HTMLElement>('[data-dr="preset-apply"]');
    if (preset && preset.dataset.deletable === 'true' && event.pointerType !== 'mouse') {
      window.clearTimeout(this.holdTimer);
      this.holdTimer = window.setTimeout(() => { this.presetHeld = preset.dataset.id ?? null; this.renderOverlay(); }, 450);
      window.addEventListener('pointerup', () => window.clearTimeout(this.holdTimer), { once: true });
      return;
    }
    const eqBand = target.closest<SVGGElement>('[data-drummer-eq-band]');
    if (eqBand) { this.dragEq(event, Number(eqBand.dataset.drummerEqBand)); return; }
    const envelopeArea = target.closest<HTMLElement>('[data-envelope-area]');
    if (envelopeArea) { this.dragEnvelope(event, envelopeArea); return; }
    const velocityGraph = target.closest<SVGSVGElement>('[data-velocity-graph]');
    if (velocityGraph) this.dragVelocity(event, velocityGraph);
  }

  /** O fader só anda arrastando, a partir de onde está (um toque não pula o volume). */
  private dragFader(event: PointerEvent, fader: HTMLElement, index: number): void {
    event.preventDefault();
    const channel = this.channel(index);
    const startY = event.clientY, startValue = channel.volume, height = Math.max(1, fader.clientHeight - 24);
    fader.setPointerCapture(event.pointerId);
    const move = (moveEvent: PointerEvent) => {
      const next = clamp(startValue + (startY - moveEvent.clientY) / height, 0, 1);
      if (next === channel.volume) return;
      channel.volume = Math.round(next * 1000) / 1000;
      fader.style.setProperty('--fader', String(channel.volume));
      const text = fader.querySelector('[data-fader-db]');
      if (text) text.textContent = channel.volume <= 0 ? '−∞' : faderDecibels(channel.volume).toFixed(1);
      this.controller.changed();
    };
    const end = () => {
      fader.removeEventListener('pointermove', move);
      fader.removeEventListener('pointerup', end);
      fader.removeEventListener('pointercancel', end);
      this.renderHeader();
    };
    fader.addEventListener('pointermove', move);
    fader.addEventListener('pointerup', end);
    fader.addEventListener('pointercancel', end);
  }

  private dragEq(event: PointerEvent, index: number): void {
    const plot = this.element.querySelector<HTMLElement>('[data-drummer-eq-plot]');
    if (!plot) return;
    event.preventDefault();
    const channel = this.channel();
    plot.setPointerCapture(event.pointerId);
    const move = (moveEvent: PointerEvent) => {
      const box = plot.getBoundingClientRect();
      const band = channel.equalizer.bands[index];
      if (!band) return;
      band.frequency = clamp(eqFrequencyFromRatio((moveEvent.clientX - box.left) / box.width), 20, 20000);
      if (band.type !== 0 && band.type !== 4) band.gain = eqGainFromRatio((moveEvent.clientY - box.top) / box.height);
      this.updateEqDom(channel, index);
      this.controller.changed();
    };
    move(event);
    const end = () => {
      plot.removeEventListener('pointermove', move);
      plot.removeEventListener('pointerup', end);
      plot.removeEventListener('pointercancel', end);
      this.renderHeader();
    };
    plot.addEventListener('pointermove', move);
    plot.addEventListener('pointerup', end);
    plot.addEventListener('pointercancel', end);
  }

  private dragEnvelope(event: PointerEvent, area: HTMLElement): void {
    event.preventDefault();
    const channel = this.channel();
    const box = area.getBoundingClientRect();
    const scaleX = 1000 / box.width, scaleY = 360 / box.height;
    const points = this.envelopePoints(channel.envelope, 1000, 360);
    const start = [(event.clientX - box.left) * scaleX, (event.clientY - box.top) * scaleY] as const;
    // Pega o ponto mais perto do dedo.
    let dragging = 1, best = Infinity;
    for (let i = 1; i < 5; i++) {
      const distance = Math.hypot(points[i]![0] - start[0], (points[i]![1] - start[1]) * (box.height / box.width) * (1000 / 360));
      if (distance < best) { best = distance; dragging = i; }
    }
    const envelope = channel.envelope;
    const startFraction = [0, logFraction(envelope.attackMs, ENVELOPE_RANGES.attackMs), logFraction(envelope.decayMs, ENVELOPE_RANGES.decayMs),
      logFraction(envelope.sustainTimeMs, ENVELOPE_RANGES.sustainTimeMs), logFraction(envelope.releaseMs, ENVELOPE_RANGES.releaseMs)][dragging]!;
    const startSustain = envelope.sustainDb;
    const segment = (1000 - 28) / 4, height = 360 - 28;
    area.setPointerCapture(event.pointerId);
    area.classList.add(`is-dragging-${dragging}`);
    const move = (moveEvent: PointerEvent) => {
      const dx = ((moveEvent.clientX - event.clientX) * scaleX) / segment;
      const dy = ((moveEvent.clientY - event.clientY) * scaleY) / height;
      const x = startFraction + dx;
      const sustain = clamp(startSustain - dy * 60, -60, 0);
      if (dragging === 1) envelope.attackMs = logValue(x, ENVELOPE_RANGES.attackMs);
      if (dragging === 2) { envelope.decayMs = logValue(x, ENVELOPE_RANGES.decayMs); envelope.sustainDb = sustain; }
      if (dragging === 3) { envelope.sustainTimeMs = logValue(x, ENVELOPE_RANGES.sustainTimeMs); envelope.sustainDb = sustain; }
      if (dragging === 4) envelope.releaseMs = logValue(x, ENVELOPE_RANGES.releaseMs);
      area.innerHTML = this.envelopeSvg(envelope);
      for (const key of ['attack', 'decay', 'sustainLevel', 'sustainTime', 'release'] as const) {
        const value = this.element.querySelector(`[data-envelope-value="${key}"] strong`);
        if (value) value.textContent = envelopeText(envelope, key);
      }
      this.controller.changed();
    };
    const end = () => {
      area.classList.remove(`is-dragging-${dragging}`);
      area.removeEventListener('pointermove', move);
      area.removeEventListener('pointerup', end);
      area.removeEventListener('pointercancel', end);
      this.renderHeader();
    };
    area.addEventListener('pointermove', move);
    area.addEventListener('pointerup', end);
    area.addEventListener('pointercancel', end);
  }

  private editVelocity(change: (velocity: DrummerVelocity) => void): void {
    const id = this.overlay?.mappingId;
    const map = this.channel().mappings?.find((item) => item.id === id);
    if (!map) return;
    change(map.velocity);
    this.controller.changed();
    this.renderHeader();
    this.renderOverlay();
  }

  private dragVelocity(event: PointerEvent, graph: SVGSVGElement): void {
    const id = this.overlay?.mappingId;
    const map = this.channel().mappings?.find((item) => item.id === id);
    if (!map) return;
    event.preventDefault();
    const box = graph.getBoundingClientRect();
    const toX = (clientX: number) => clamp(Math.round(((clientX - box.left) / box.width * 1000 - 14) / 972 * 127), 0, 127);
    const toY = (clientY: number) => clamp(Math.round((1 - ((clientY - box.top) / box.height * 400 - 14) / 372) * 127), 0, 127);
    const velocity = map.velocity;
    const points = velocityPoints(velocity), inputs = velocityInputs(velocity);
    let point = 0, best = Infinity;
    for (let i = 0; i < 5; i++) {
      const distance = Math.hypot(inputs[i]! - toX(event.clientX), points[i]! - toY(event.clientY));
      if (distance < best) { best = distance; point = i; }
    }
    const move = (moveEvent: PointerEvent) => {
      const value = toY(moveEvent.clientY);
      // Fixed: arrastar move a linha inteira. Nos outros, o ponto muda e a curva vira User.
      if (velocity.mode === 3) velocity.fixed = Math.max(1, value);
      else {
        if (velocity.mode !== 4) { velocity.userCurve = [...velocityPoints(velocity)]; velocity.userInputs = [...velocityInputs(velocity)]; velocity.mode = 4; }
        velocity.userCurve[point] = value;
        const low = point === 0 ? 0 : velocity.userInputs[point - 1]!, high = point === 4 ? 127 : velocity.userInputs[point + 1]!;
        velocity.userInputs[point] = clamp(toX(moveEvent.clientX), low, high);
      }
      this.controller.changed();
      this.renderOverlay();
    };
    const svg = () => this.element.querySelector<SVGSVGElement>('[data-velocity-graph]');
    const onMove = (moveEvent: PointerEvent) => move(moveEvent);
    const end = () => {
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', end);
      this.renderHeader();
      svg();
    };
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', end);
  }

  private handleInput(event: Event): void {
    const input = event.target as HTMLInputElement;
    if (input.matches('[data-save-name]')) {
      this.saveName = input.value;
      const kind = this.overlay?.presetKind;
      const name = this.saveName.trim();
      const reserved = kind ? isReservedName(name, kind) : false;
      const warning = this.element.querySelector<HTMLElement>('[data-save-warning]');
      if (warning) warning.hidden = !reserved;
      const confirm = this.element.querySelector<HTMLButtonElement>('[data-dr="save-confirm"]');
      if (confirm) confirm.disabled = !name || reserved;
      return;
    }
    const q = input.dataset.drummerEqQ;
    if (q !== undefined) {
      const channel = this.channel();
      const band = channel.equalizer.bands[Number(q)];
      if (band) band.quality = clamp(Number(input.value), 0.1, 12);
      this.updateEqDom(channel, Number(q));
      this.controller.changed();
      return;
    }
    if (input.matches('[data-drummer-amp]')) {
      const depth = Math.round(Number(input.value));
      const kit = this.controller.kits.get(this.module);
      if (!kit) return;
      kit.ampDepth = depth;
      this.controller.changed();
      this.element.querySelector('[data-drummer-amp-value]')!.textContent = `${depth}%`;
      this.element.querySelector('[data-drummer-amp-text]')!.textContent = depth === 0 ? 'Volume igual em qualquer toque' : 'Volume segue o velocity';
      const graph = this.element.querySelector('.drummer-amp__graph');
      if (graph) graph.innerHTML = this.ampSvg(depth);
      return;
    }
    if (input.matches('[data-velocity-ceiling]')) { const value = Number(input.value); this.editVelocity((velocity) => { velocity.ceiling = value; }); return; }
    if (input.matches('[data-velocity-fixed]')) { const value = Number(input.value); this.editVelocity((velocity) => { velocity.fixed = value; }); }
  }

  private handleChange(event: Event): void {
    const target = event.target as HTMLElement;
    if (target.matches('[data-dr-select="type"]')) {
      const id = (target as HTMLSelectElement).value;
      const current = this.channel(this.pieceIndex);
      const type = current.category ? pieceTypes(current.category).find((item) => item.id === id) : undefined;
      if (!type) return;
      this.edit(() => {
        // Trocou o tipo (ou a pasta do prato: Ride, Crash, China-Splash): volta na primeira peça.
        if (channelFamily(current) !== type.family || (type.family === 'cymbal' && channelPieceType(current)?.size !== type.size)) {
          current.extraFamily = type.family;
          current.piece = 0;
        }
        if (type.size) current.size = type.size; else delete current.size;
        refreshPieceKey(current);
      });
      return;
    }
    const slope = target.dataset.drummerEqSlope;
    if (slope !== undefined) {
      const value = Number((target as HTMLSelectElement).value);
      this.edit(() => { const band = this.channel().equalizer.bands[Number(slope)]; if (band) band.cutStages = value; });
      return;
    }
    if (target.matches('[data-drummer-eq-q], [data-drummer-amp]')) this.renderHeader();
  }
}

function formatProcessor(unit: string, value: number): string {
  switch (unit) {
    case 'decibels': return `${value.toFixed(1)} dB`;
    case 'ratio': return `${value.toFixed(1)}:1`;
    case 'milliseconds': return value >= 1000 ? `${(value / 1000).toFixed(1)} s` : `${Math.round(value)} ms`;
    default: return `${Math.round(value * 100)}%`;
  }
}

