/**
 * Peças do visual de estúdio da página Settings dos módulos, iguais às do app Swift (iPad/Mac):
 * - <bronze-encoder>: anel de LEDs (300°), miolo escuro e o ponto na cor do parâmetro (BronzeEncoder).
 *   Também calcula o tamanho e o centro do anel com as mesmas contas do BronzeParameterCard.
 * - <bronze-envelope-display>: visor com a curva AHDSR do módulo, ao vivo (BronzeEnvelopeDisplay).
 * As medidas estão em pontos do Swift; no desktop 1 pt = 0,77 px, como o Mac.
 */

const SEGMENT_OFF = 'rgba(255, 255, 255, 0.08)';
const ENVELOPE_COLORS = { attack: '#ff375f', hold: '#31d158', decay: '#db33f2', sustain: '#3cd3fe', release: '#ff9230' } as const;
const BRONZE_LIGHT = '#f0ad66';

function pointScale(): number {
  return document.documentElement.dataset.runtime === 'desktop' ? 0.77 : 1;
}

function number(value: string | null | undefined, fallback = 0): number {
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed : fallback;
}

function prepareCanvas(canvas: HTMLCanvasElement, width: number, height: number): CanvasRenderingContext2D | null {
  const ratio = Math.max(1, window.devicePixelRatio || 1);
  const w = Math.max(1, Math.round(width * ratio));
  const h = Math.max(1, Math.round(height * ratio));
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== h) canvas.height = h;
  const context = canvas.getContext('2d');
  if (!context) return null;
  context.setTransform(ratio, 0, 0, ratio, 0, 0);
  context.clearRect(0, 0, width, height);
  return context;
}

/** Desenha o encoder do Swift num quadrado de `side` px: colar de LEDs, brilho, miolo e ponto. */
export function drawStudioEncoder(
  context: CanvasRenderingContext2D, side: number, value: number, origin: number, tint: string, pt: number,
): void {
  const clamped = Math.min(1, Math.max(0, Number.isFinite(value) ? value : 0));
  const count = side / pt < 70 ? 17 : 31;
  const center = side / 2;
  const outer = side * 0.48;
  const inner = side * 0.385;
  const low = Math.min(origin, clamped) - 0.0001;
  const high = Math.max(origin, clamped) + 0.0001;
  const lineWidth = Math.max(1.5 * pt, side * 0.03);
  const segment = (index: number) => {
    const t = index / (count - 1);
    const angle = ((-240 + t * 300) * Math.PI) / 180;
    context.beginPath();
    context.moveTo(center + Math.cos(angle) * inner, center + Math.sin(angle) * inner);
    context.lineTo(center + Math.cos(angle) * outer, center + Math.sin(angle) * outer);
    context.stroke();
    return t;
  };
  context.lineCap = 'round';
  context.lineWidth = lineWidth;
  // Brilho: os LEDs acesos borrados por baixo (blur side * 0,03, opacidade 0,55).
  context.save();
  context.globalAlpha = 0.55;
  context.strokeStyle = tint;
  context.shadowColor = tint;
  context.shadowBlur = side * 0.06;
  for (let index = 0; index < count; index += 1) {
    const t = index / (count - 1);
    if (t >= low && t <= high) segment(index);
  }
  context.restore();
  for (let index = 0; index < count; index += 1) {
    const t = index / (count - 1);
    context.strokeStyle = t >= low && t <= high ? tint : SEGMENT_OFF;
    segment(index);
  }
  // Miolo: 66% do lado, degradê radial #2c303a → #0b0d12, contorno branco 9% e sombra.
  const radius = side * 0.33;
  context.save();
  context.shadowColor = 'rgba(0, 0, 0, 0.7)';
  context.shadowBlur = side * 0.08;
  context.shadowOffsetY = side * 0.02;
  const gradient = context.createRadialGradient(side * 0.17 + radius * 2 * 0.35, side * 0.17 + radius * 2 * 0.3, 0,
    side * 0.17 + radius * 2 * 0.35, side * 0.17 + radius * 2 * 0.3, side * 0.4);
  gradient.addColorStop(0, '#2c303a');
  gradient.addColorStop(1, '#0b0d12');
  context.fillStyle = gradient;
  context.beginPath();
  context.arc(center, center, radius, 0, Math.PI * 2);
  context.fill();
  context.restore();
  context.strokeStyle = 'rgba(255, 255, 255, 0.09)';
  context.lineWidth = 1;
  context.beginPath();
  context.arc(center, center, radius - 0.5, 0, Math.PI * 2);
  context.stroke();
  // Ponto na cor, a 27% do lado, girando de -150° a +150°.
  const dotAngle = ((-150 + clamped * 300 - 90) * Math.PI) / 180;
  context.save();
  context.fillStyle = tint;
  context.shadowColor = tint;
  context.shadowBlur = 6 * pt;
  context.beginPath();
  context.arc(center + Math.cos(dotAngle) * side * 0.27, center + Math.sin(dotAngle) * side * 0.27, side * 0.025, 0, Math.PI * 2);
  context.fill();
  context.restore();
}

/** Knob pequeno do Swift (BronzeDialFace): arco de 270° na cor, miolo preto e o traço indicador. */
export function drawStudioDial(context: CanvasRenderingContext2D, size: number, value: number, tint: string): void {
  const clamped = Math.min(1, Math.max(0, Number.isFinite(value) ? value : 0));
  const side = Math.max(1, size - 6);
  const center = size / 2;
  context.fillStyle = '#282a2f';
  context.beginPath();
  context.arc(center, center, side / 2, 0, Math.PI * 2);
  context.fill();
  if (clamped > 0) {
    context.save();
    context.globalAlpha = 0.9;
    context.strokeStyle = tint;
    context.lineWidth = side * 0.18;
    context.shadowColor = tint;
    context.shadowBlur = 6;
    const start = (135 * Math.PI) / 180;
    context.beginPath();
    context.arc(center, center, side * 0.4, start, start + clamped * 0.75 * Math.PI * 2);
    context.stroke();
    context.restore();
  }
  const radius = side * 0.3;
  context.strokeStyle = '#000';
  context.lineWidth = 2;
  context.beginPath();
  context.arc(center, center, radius + 1, 0, Math.PI * 2);
  context.stroke();
  const gradient = context.createRadialGradient(center - radius, center - radius, 0, center - radius, center - radius, side * 0.6);
  gradient.addColorStop(0, '#34373c');
  gradient.addColorStop(0.5, '#020304');
  gradient.addColorStop(1, '#000');
  context.fillStyle = gradient;
  context.beginPath();
  context.arc(center, center, radius, 0, Math.PI * 2);
  context.fill();
  context.strokeStyle = 'rgba(255, 255, 255, 0.16)';
  context.lineWidth = 1;
  context.beginPath();
  context.arc(center, center, radius - 0.5, 0, Math.PI * 2);
  context.stroke();
  // Traço: 3,5% × 30% do lado, a 18% do centro, de -135° a +135°.
  const angle = ((-135 + clamped * 270) * Math.PI) / 180;
  context.save();
  context.translate(center, center);
  context.rotate(angle);
  context.globalAlpha = 0.85;
  context.fillStyle = tint;
  const width = Math.max(1, side * 0.035);
  const height = side * 0.3;
  context.fillRect(-width / 2, -side * 0.18 - height / 2, width, height);
  context.restore();
}

/** Pinta o BronzeDialFace num <canvas> do tamanho que o CSS der a ele (cartão do foco do knob). */
export function paintStudioDial(canvas: HTMLCanvasElement, value: number, tint: string): void {
  const box = canvas.getBoundingClientRect();
  // O cartão pode estar escalado (transform): desenha no tamanho de layout.
  const size = canvas.clientWidth || box.width;
  if (size <= 0) return;
  const context = prepareCanvas(canvas, size, size);
  if (context) drawStudioDial(context, size, value, tint);
}

/** Geometria do BronzeParameterCard (stackedLayout), em px: tamanho do anel e centros do título e do anel. */
export function studioCardGeometry(
  width: number, height: number, pt: number, options: { expanded?: boolean; action?: boolean } = {},
): { ring: number; headerY: number; ringY: number; label: number } {
  const H = height / pt;
  const W = width / pt;
  const small = H < 120;
  // expanded (Synth): título = min(18, max(10, largura / 10)) e anel até 260; com botão no topo, 22/28 de altura.
  const label = options.expanded ? Math.min(18, Math.max(10, W / 10)) : small ? 8 : 10;
  const header = options.action ? (small ? 22 : 28) : label + 6;
  const gap = small ? 2 : 6;
  const pad = small ? 4 : 8;
  const ring = Math.max(1, Math.min(options.expanded ? 260 : 170, H - header - (small ? 6 : 14), W - 10));
  const total = header + ring + gap * 3;
  const available = H - pad * 2;
  const spacer = Math.max(0, (available - total) / 2);
  const top = pad + Math.min(0, (available - total) / 2);
  return {
    ring: ring * pt,
    headerY: (top + header / 2) * pt,
    ringY: (top + header + gap * 2 + spacer + ring / 2) * pt,
    label: label * pt,
  };
}

/** Cartões de encoder: os do Envelope e os knobs dos efeitos, do Arpeggiator e do Pulse. */
const CARD_SELECTOR = '.module-envelope-control, .module-effect-knob, .pattern-knob, .cat-control';

const measureContext = (typeof document !== 'undefined'
  ? document.createElement('canvas').getContext('2d')
  : null) as CanvasRenderingContext2D;

function defineStudioEncoder(): void {
  class StudioEncoder extends HTMLElement {
    private canvas: HTMLCanvasElement | null = null;
    private observers: (MutationObserver | ResizeObserver)[] = [];
    private frame = 0;

    connectedCallback(): void {
      if (!this.canvas) {
        this.canvas = document.createElement('canvas');
        this.appendChild(this.canvas);
      }
      const knob = this.closest<HTMLElement>('label');
      const card = this.closest<HTMLElement>(CARD_SELECTOR);
      if (knob) {
        const styleWatch = new MutationObserver(() => this.schedule());
        styleWatch.observe(knob, { attributes: true, attributeFilter: ['style', 'class'] });
        this.observers.push(styleWatch);
        const input = knob.querySelector('input');
        if (input) {
          const disabledWatch = new MutationObserver(() => this.schedule());
          disabledWatch.observe(input, { attributes: true, attributeFilter: ['disabled'] });
          this.observers.push(disabledWatch);
        }
      }
      const output = card?.querySelector<HTMLOutputElement>(':scope > output');
      if (output) {
        const textWatch = new MutationObserver(() => this.schedule());
        textWatch.observe(output, { childList: true, characterData: true, subtree: true });
        this.observers.push(textWatch);
      }
      const sizeWatch = new ResizeObserver(() => this.schedule());
      sizeWatch.observe(card ?? this);
      if (card) sizeWatch.observe(this);
      this.observers.push(sizeWatch);
      this.schedule();
    }

    disconnectedCallback(): void {
      for (const observer of this.observers) observer.disconnect();
      this.observers = [];
      if (this.frame) cancelAnimationFrame(this.frame);
      this.frame = 0;
    }

    private schedule(): void {
      if (this.frame) return;
      this.frame = requestAnimationFrame(() => {
        this.frame = 0;
        this.layout();
        this.draw();
      });
    }

    /** Letra do valor: max(8 pt, 12% do anel), encolhendo até 45% para caber em 48% do anel. */
    private fitValue(card: HTMLElement, ring: number, pt: number): void {
      const output = card.querySelector<HTMLOutputElement>(':scope > output');
      card.classList.toggle('is-encoder-small', ring / pt < 50);
      if (!output) return;
      const base = Math.max(8 * pt, ring * 0.12);
      const family = getComputedStyle(output).fontFamily || 'monospace';
      measureContext.font = `800 ${base}px ${family}`;
      const width = measureContext.measureText(output.textContent?.trim() ?? '').width;
      const room = ring * 0.48;
      const size = width > room ? Math.max(base * 0.45, (base * room) / width) : base;
      card.style.setProperty('--encoder-value-size', `${size.toFixed(2)}px`);
    }

    /** Põe no cartão --encoder-ring, --encoder-header-y e --encoder-ring-y (contas do Swift). */
    private layout(): void {
      const card = this.closest<HTMLElement>(CARD_SELECTOR);
      if (!card || getComputedStyle(this).display === 'none') return;
      if (getComputedStyle(this).getPropertyValue('--studio-knob').trim() === 'dial') return;
      const pt = pointScale();
      if (card.classList.contains('b3-knob')) {
        this.layoutOrganKnob(card, pt);
        return;
      }
      const synth = card.classList.contains('cat-control');
      // No Synth o botão do topo (Glide Auto) fica em cima, não ao lado.
      const side = synth ? null : card.querySelector<HTMLElement>(':scope > button');
      const width = card.clientWidth;
      const height = card.clientHeight;
      if (width <= 0 || height <= 0) return;
      // Cutoff com o botão Envelope ao lado: o knob fica na parte da esquerda.
      const buttonWidth = side ? Math.max(70 * pt, width * 0.4) : 0;
      const left = side ? width - buttonWidth - 16 * pt : width;
      const geometry = studioCardGeometry(left, height, pt, synth ? { expanded: true, action: card.classList.contains('has-action') } : {});
      card.style.setProperty('--encoder-ring', `${geometry.ring.toFixed(2)}px`);
      card.style.setProperty('--encoder-header-y', `${geometry.headerY.toFixed(2)}px`);
      card.style.setProperty('--encoder-ring-y', `${geometry.ringY.toFixed(2)}px`);
      card.style.setProperty('--encoder-label', `${geometry.label.toFixed(2)}px`);
      card.style.setProperty('--encoder-area', `${left.toFixed(2)}px`);
      if (side) card.style.setProperty('--encoder-button', `${buttonWidth.toFixed(2)}px`);
      this.fitValue(card, geometry.ring, pt);
    }

    /**
     * Knobs do Rotary do Bronze B3 (rotaryKnob do BronzeNativeOrganEditor): título de 20 pt,
     * anel = min(altura − 38, largura − 10), VStack de 6 com padding 8, centrado no cartão.
     */
    private layoutOrganKnob(card: HTMLElement, pt: number): void {
      const width = card.clientWidth / pt;
      const height = card.clientHeight / pt;
      if (width <= 0 || height <= 0) return;
      const compact = Boolean(card.closest('.b3-editor.is-compact'));
      const header = compact ? 14 : 20;
      const spacing = compact ? 2 : 6;
      const pad = compact ? 4 : 8;
      const ring = Math.max(1, Math.min(height - header - (compact ? 8 : 18), width - 10));
      const offset = (height - pad * 2 - (header + spacing * 3 + ring)) / 2;
      const top = pad + Math.min(0, offset);
      const spacer = Math.max(0, offset);
      card.style.setProperty('--encoder-ring', `${(ring * pt).toFixed(2)}px`);
      card.style.setProperty('--encoder-header-y', `${((top + header / 2) * pt).toFixed(2)}px`);
      card.style.setProperty('--encoder-ring-y', `${((top + header + spacing * 2 + spacer + ring / 2) * pt).toFixed(2)}px`);
      card.style.setProperty('--encoder-label', `${((compact ? 8 : 10) * pt).toFixed(2)}px`);
      this.fitValue(card, ring * pt, pt);
    }

    private draw(): void {
      const canvas = this.canvas;
      if (!canvas) return;
      const box = this.getBoundingClientRect();
      const side = Math.min(box.width, box.height);
      if (side <= 0) return;
      const context = prepareCanvas(canvas, side, side);
      if (!context) return;
      const knob = this.closest<HTMLElement>('label');
      const style = knob ? getComputedStyle(knob) : null;
      const tint = style?.getPropertyValue('--knob-accent').trim() || '#3cd3fe';
      const value = number(style?.getPropertyValue('--knob-progress'), 0);
      const input = knob?.querySelector<HTMLInputElement>('input[type="range"]');
      const min = number(input?.min, 0);
      const max = number(input?.max, 1);
      // Zero no meio (Tuner, ganhos): os LEDs acendem a partir do zero.
      const origin = this.dataset.origin !== undefined
        ? number(this.dataset.origin, 0)
        : min < 0 && max > 0 ? -min / (max - min) : 0;
      if (getComputedStyle(this).getPropertyValue('--studio-knob').trim() === 'dial') {
        drawStudioDial(context, side, value, tint);
      } else {
        drawStudioEncoder(context, side, value, origin, tint, pointScale());
      }
      this.classList.toggle('is-disabled', Boolean(input?.disabled));
    }
  }
  customElements.define('bronze-encoder', StudioEncoder);
}

type EnvelopeKey = keyof typeof ENVELOPE_COLORS;

function defineEnvelopeDisplay(): void {
  class EnvelopeDisplay extends HTMLElement {
    private canvas: HTMLCanvasElement | null = null;
    private observers: (MutationObserver | ResizeObserver)[] = [];
    private grid: HTMLElement | null = null;
    private frame = 0;
    private readonly onInput = () => this.schedule();

    connectedCallback(): void {
      if (!this.canvas) {
        this.canvas = document.createElement('canvas');
        this.appendChild(this.canvas);
      }
      this.grid = this.closest<HTMLElement>('.module-envelope-grid');
      if (this.grid) {
        this.grid.addEventListener('input', this.onInput);
        const watch = new MutationObserver(() => this.schedule());
        watch.observe(this.grid, { subtree: true, childList: true, characterData: true, attributes: true, attributeFilter: ['style', 'value'] });
        this.observers.push(watch);
      }
      const sizeWatch = new ResizeObserver(() => this.schedule());
      sizeWatch.observe(this);
      this.observers.push(sizeWatch);
      this.schedule();
    }

    disconnectedCallback(): void {
      this.grid?.removeEventListener('input', this.onInput);
      for (const observer of this.observers) observer.disconnect();
      this.observers = [];
      if (this.frame) cancelAnimationFrame(this.frame);
      this.frame = 0;
    }

    private schedule(): void {
      if (this.frame) return;
      this.frame = requestAnimationFrame(() => {
        this.frame = 0;
        this.draw();
      });
    }

    private read(key: EnvelopeKey): { normalized: number; text: string } {
      const grid = this.grid;
      const selector = key === 'sustain' ? '[data-module-sustain]' : `[data-module-envelope="${key}Ms"]`;
      const input = grid?.querySelector<HTMLInputElement>(selector);
      const output = grid?.querySelector<HTMLOutputElement>(key === 'sustain' ? '[data-module-sustain-value]' : `[data-module-envelope-value="${key}Ms"]`);
      const min = number(input?.min, 0);
      const max = number(input?.max, 1);
      const value = number(input?.value, min);
      return {
        normalized: max > min ? Math.min(1, Math.max(0, (value - min) / (max - min))) : 0,
        text: output?.textContent?.trim() ?? '',
      };
    }

    private draw(): void {
      const canvas = this.canvas;
      if (!canvas) return;
      const box = this.getBoundingClientRect();
      if (box.width <= 0 || box.height <= 0) return;
      const context = prepareCanvas(canvas, box.width, box.height);
      if (!context) return;
      const pt = pointScale();
      const width = box.width;
      const height = box.height;
      const labels = (height / pt < 110 ? 14 : 20) * pt;
      const pad = 14 * pt;
      const inner = Math.max(1, width - pad * 2);
      const top = pad + 10 * pt;
      const bottom = Math.max(top + 1, height - pad - labels);
      const span = bottom - top;
      const values = {
        attack: this.read('attack'), hold: this.read('hold'), decay: this.read('decay'),
        sustain: this.read('sustain'), release: this.read('release'),
      };
      const root = (key: EnvelopeKey) => Math.sqrt(values[key].normalized);
      const a = 0.05 + 0.9 * root('attack');
      const h = 0.9 * root('hold');
      const d = 0.05 + 0.9 * root('decay');
      const s = 0.6;
      const r = 0.05 + 0.9 * root('release');
      const scale = inner / (a + h + d + s + r);
      const sustainY = top + (1 - values.sustain.normalized) * span;
      const x0 = pad;
      const x1 = x0 + a * scale;
      const x2 = x1 + h * scale;
      const x3 = x2 + d * scale;
      const x4 = x3 + s * scale;
      const x5 = x4 + r * scale;
      const curve = () => {
        context.beginPath();
        context.moveTo(x0, bottom);
        context.lineTo(x1, top);
        context.lineTo(x2, top);
        context.quadraticCurveTo(x2 + (x3 - x2) * 0.15, sustainY, x3, sustainY);
        context.lineTo(x4, sustainY);
        context.quadraticCurveTo(x4 + (x5 - x4) * 0.15, bottom, x5, bottom);
      };
      // Grade: 11 verticais e 5 horizontais, branco 4,5%.
      context.strokeStyle = 'rgba(255, 255, 255, 0.045)';
      context.lineWidth = 1;
      context.beginPath();
      for (let index = 1; index < 12; index += 1) {
        const x = Math.round(pad + (inner * index) / 12) + 0.5;
        context.moveTo(x, top);
        context.lineTo(x, bottom);
      }
      for (let index = 0; index <= 4; index += 1) {
        const y = Math.round(top + (span * index) / 4) + 0.5;
        context.moveTo(pad, y);
        context.lineTo(pad + inner, y);
      }
      context.stroke();
      // Preenchimento bronze claro 38% → 2%.
      curve();
      context.lineTo(x0, bottom);
      context.closePath();
      const fill = context.createLinearGradient(0, top, 0, bottom);
      fill.addColorStop(0, 'rgba(240, 173, 102, 0.38)');
      fill.addColorStop(1, 'rgba(240, 173, 102, 0.02)');
      context.fillStyle = fill;
      context.fill();
      context.lineCap = 'round';
      context.lineJoin = 'round';
      // Brilho largo e a linha da curva.
      context.save();
      curve();
      context.strokeStyle = 'rgba(240, 173, 102, 0.5)';
      context.lineWidth = 6 * pt;
      context.shadowColor = 'rgba(240, 173, 102, 0.9)';
      context.shadowBlur = 10 * pt;
      context.globalAlpha = 0.55;
      context.stroke();
      context.restore();
      curve();
      context.strokeStyle = BRONZE_LIGHT;
      context.lineWidth = 2.2 * pt;
      context.stroke();
      // Pontos de 9 pt nas cores dos parâmetros.
      const points: [EnvelopeKey, number, number][] = [
        ['attack', x1, top], ['hold', x2, top], ['decay', x3, sustainY], ['sustain', x4, sustainY], ['release', x5, bottom],
      ];
      for (const [key, x, y] of points) {
        context.save();
        context.fillStyle = ENVELOPE_COLORS[key];
        context.shadowColor = ENVELOPE_COLORS[key];
        context.shadowBlur = 8 * pt;
        context.beginPath();
        context.arc(x, y, 4.5 * pt, 0, Math.PI * 2);
        context.fill();
        context.restore();
        context.strokeStyle = 'rgba(0, 0, 0, 0.6)';
        context.lineWidth = 1.5 * pt;
        context.beginPath();
        context.arc(x, y, 4.5 * pt, 0, Math.PI * 2);
        context.stroke();
      }
      // Letra na cor e o valor embaixo de cada trecho.
      const family = getComputedStyle(this).fontFamily || 'monospace';
      const size = (labels < 20 * pt ? 8 : 10) * pt;
      context.font = `800 ${size}px ${family}`;
      context.textBaseline = 'middle';
      const centers: [EnvelopeKey, number][] = [
        ['attack', (x0 + x1) / 2], ['hold', (x1 + x2) / 2], ['decay', (x2 + x3) / 2], ['sustain', (x3 + x4) / 2], ['release', (x4 + x5) / 2],
      ];
      const labelY = bottom + labels / 2 + 4 * pt;
      for (const [key, x] of centers) {
        const letter = key.charAt(0).toUpperCase();
        const text = values[key].text;
        const letterWidth = context.measureText(letter).width;
        const textWidth = context.measureText(text).width;
        const total = letterWidth + 3 * pt + textWidth;
        const start = x - total / 2;
        context.fillStyle = ENVELOPE_COLORS[key];
        context.fillText(letter, start, labelY);
        context.fillStyle = 'rgba(255, 255, 255, 0.7)';
        context.fillText(text, start + letterWidth + 3 * pt, labelY);
      }
      // Título "ENVELOPE  ·  AHDSR", 9 pt, espaçado 1,5 pt, branco 40%.
      context.font = `800 ${9 * pt}px ${family}`;
      context.textBaseline = 'top';
      context.fillStyle = 'rgba(255, 255, 255, 0.4)';
      let cursor = pad;
      for (const char of 'ENVELOPE  ·  AHDSR') {
        context.fillText(char, cursor, 8 * pt + 1 * pt);
        cursor += context.measureText(char).width + 1.5 * pt;
      }
    }
  }
  customElements.define('bronze-envelope-display', EnvelopeDisplay);
}

/**
 * <bronze-vfader>: fader vertical do Auto Fader do Arpeggiator (BronzeSkiaControl .fader do Swift).
 * Arrastar é relativo: delta / max(44 pt, altura), com o passo do <input> de dentro.
 * O desenho fica no CSS a partir de --fader-progress.
 */
function defineVerticalFader(): void {
  class VerticalFader extends HTMLElement {
    private drag: { pointerId: number; startY: number; startValue: number } | null = null;

    connectedCallback(): void {
      this.addEventListener('pointerdown', this.onDown);
      this.addEventListener('pointermove', this.onMove);
      this.addEventListener('pointerup', this.onEnd);
      this.addEventListener('pointercancel', this.onEnd);
    }

    disconnectedCallback(): void {
      this.removeEventListener('pointerdown', this.onDown);
      this.removeEventListener('pointermove', this.onMove);
      this.removeEventListener('pointerup', this.onEnd);
      this.removeEventListener('pointercancel', this.onEnd);
      this.drag = null;
    }

    private get input(): HTMLInputElement | null {
      return this.querySelector('input[type="range"]');
    }

    private progress(input: HTMLInputElement): number {
      const min = number(input.min, 0);
      const max = number(input.max, 1);
      return max > min ? Math.min(1, Math.max(0, (number(input.value, min) - min) / (max - min))) : 0;
    }

    private onDown = (event: PointerEvent): void => {
      const input = this.input;
      if (!input || input.disabled || !event.isPrimary || (event.pointerType === 'mouse' && event.button !== 0)) return;
      event.preventDefault();
      event.stopPropagation();
      this.setPointerCapture(event.pointerId);
      this.drag = { pointerId: event.pointerId, startY: event.clientY, startValue: this.progress(input) };
    };

    private onMove = (event: PointerEvent): void => {
      const drag = this.drag;
      const input = this.input;
      if (!drag || !input || drag.pointerId !== event.pointerId) return;
      event.preventDefault();
      const height = Math.max(44 * pointScale(), this.getBoundingClientRect().height);
      const position = Math.min(1, Math.max(0, drag.startValue + (drag.startY - event.clientY) / height));
      const min = number(input.min, 0);
      const max = number(input.max, 1);
      const step = number(input.step, 0) || (max - min) / 100;
      const value = Math.min(max, Math.max(min, min + Math.round((position * (max - min)) / step) * step));
      if (Math.abs(value - number(input.value, min)) < step / 2) return;
      input.value = String(value);
      this.style.setProperty('--fader-progress', String(this.progress(input)));
      input.dispatchEvent(new Event('input', { bubbles: true }));
    };

    private onEnd = (event: PointerEvent): void => {
      const drag = this.drag;
      if (!drag || drag.pointerId !== event.pointerId) return;
      this.drag = null;
      if (this.hasPointerCapture(event.pointerId)) this.releasePointerCapture(event.pointerId);
      this.input?.dispatchEvent(new Event('change', { bubbles: true }));
    };
  }
  customElements.define('bronze-vfader', VerticalFader);
}


/**
 * <bronze-leslie-rotor>: rotor animado do gabinete do Bronze B3 (BronzeLeslieRotor do Swift).
 * Corneta e tambor giram na velocidade do Leslie e aceleram com o Acceleration do Organ.
 * Lê tudo do editor: velocidade escolhida, Slow/Fast/Acceleration e o Gabinet.
 * Também marca o editor como compacto quando a área tem menos de 480 pt de altura.
 */
const LESLIE_SPEED_COLORS: Record<string, string> = { brake: '#ff5a5a', slow: '#ffd25a', fast: '#ff8a3c' };

function withAlpha(hex: string, alpha: number): string {
  const value = Number.parseInt(hex.replace('#', ''), 16);
  return `rgba(${(value >> 16) & 255}, ${(value >> 8) & 255}, ${value & 255}, ${alpha})`;
}

function defineLeslieRotor(): void {
  class LeslieRotor extends HTMLElement {
    private canvas: HTMLCanvasElement | null = null;
    private observers: (MutationObserver | ResizeObserver)[] = [];
    private frame = 0;
    private last = 0;
    private lastDraw = 0;
    private speed = 0;
    private horn = 0;
    private drum = 0;
    private started = false;

    connectedCallback(): void {
      if (!this.canvas) {
        this.canvas = document.createElement('canvas');
        this.appendChild(this.canvas);
      }
      const editor = this.closest<HTMLElement>('.b3-editor');
      const area = editor?.parentElement;
      const sizeWatch = new ResizeObserver(() => {
        if (editor && area) editor.classList.toggle('is-compact', area.clientHeight / pointScale() < 480);
        this.wake();
      });
      sizeWatch.observe(this);
      if (area) sizeWatch.observe(area);
      this.observers.push(sizeWatch);
      if (editor) {
        const stateWatch = new MutationObserver(() => this.wake());
        stateWatch.observe(editor, { subtree: true, attributes: true, attributeFilter: ['data-speed', 'aria-pressed', 'value'] });
        editor.addEventListener('input', this.wake);
        this.observers.push(stateWatch);
      }
      this.wake();
    }

    disconnectedCallback(): void {
      for (const observer of this.observers) observer.disconnect();
      this.observers = [];
      this.closest('.b3-editor')?.removeEventListener('input', this.wake);
      if (this.frame) cancelAnimationFrame(this.frame);
      this.frame = 0;
      this.last = 0;
    }

    private readonly wake = (): void => {
      if (!this.frame) this.frame = requestAnimationFrame(this.tick);
    };

    private state(): { target: number; ramp: number; tint: string; cabinet: boolean } {
      const editor = this.closest<HTMLElement>('.b3-editor');
      const read = (key: string, fallback: number) => number(
        editor?.querySelector<HTMLInputElement>(`[data-module-effect-control="${key}"]`)?.value, fallback);
      const speed = editor?.querySelector<HTMLElement>('[data-organ-leslie]')?.dataset.speed ?? 'slow';
      return {
        target: speed === 'fast' ? read('fastHz', 7.75) : speed === 'slow' ? read('slowHz', 1.12) : 0,
        ramp: read('rampSeconds', 1.2),
        tint: LESLIE_SPEED_COLORS[speed] ?? LESLIE_SPEED_COLORS.slow!,
        cabinet: editor?.querySelector('[data-module-rotary-cabinet]')?.getAttribute('aria-pressed') !== 'false',
      };
    }

    private readonly tick = (time: number): void => {
      this.frame = 0;
      const { target, ramp, tint, cabinet } = this.state();
      const paused = target === 0 && this.speed < 0.01 && this.started;
      // 30 quadros por segundo, como o TimelineView do Swift.
      if (!paused && this.lastDraw && time - this.lastDraw < 1000 / 30 - 2) {
        this.frame = requestAnimationFrame(this.tick);
        return;
      }
      const dt = this.last ? Math.min(0.1, Math.max(0, (time - this.last) / 1000)) : 0;
      this.last = time;
      this.lastDraw = time;
      if (!this.started) {
        this.speed = target;
        this.started = true;
      }
      this.speed += (target - this.speed) * Math.min(1, dt / Math.max(0.05, ramp * 0.5));
      if (target === 0 && this.speed < 0.01) this.speed = 0;
      this.horn = (this.horn + dt * this.speed * 0.35) % 1;
      this.drum = (this.drum + dt * this.speed * 0.22) % 1;
      this.draw(tint, cabinet);
      if (target === 0 && this.speed === 0) {
        this.last = 0;
        return;
      }
      this.frame = requestAnimationFrame(this.tick);
    };

    private draw(tint: string, cabinet: boolean): void {
      const canvas = this.canvas;
      if (!canvas) return;
      const box = this.getBoundingClientRect();
      if (box.width <= 0 || box.height <= 0) return;
      const context = prepareCanvas(canvas, box.width, box.height);
      if (!context) return;
      const r = Math.min(box.width, box.height) / 2;
      const cx = box.width / 2;
      const cy = box.height / 2;
      const disc = context.createRadialGradient(cx, cy, 0, cx, cy, r);
      disc.addColorStop(0, '#1c2029');
      disc.addColorStop(1, '#07080c');
      context.fillStyle = disc;
      context.beginPath();
      context.arc(cx, cy, r, 0, Math.PI * 2);
      context.fill();
      context.strokeStyle = 'rgba(255, 255, 255, 0.08)';
      context.lineWidth = 1;
      context.beginPath();
      context.arc(cx, cy, r - 0.5, 0, Math.PI * 2);
      context.stroke();
      // Tambor: gira mais devagar, em sentido contrário.
      context.save();
      context.translate(cx, cy);
      context.rotate(-this.drum * Math.PI * 2);
      context.fillStyle = `rgba(255, 255, 255, ${cabinet ? 0.13 : 0.07})`;
      for (const mid of [0, Math.PI]) {
        context.beginPath();
        context.arc(0, 0, r * 0.9, mid - 0.55, mid + 0.55, false);
        context.arc(0, 0, r * 0.66, mid + 0.55, mid - 0.55, true);
        context.closePath();
        context.fill();
      }
      context.restore();
      // Corneta.
      context.save();
      context.translate(cx, cy);
      context.rotate(this.horn * Math.PI * 2);
      context.shadowColor = withAlpha(tint, 0.8);
      context.shadowBlur = r * 0.16;
      const bell = context.createLinearGradient(0, -r * 0.6, 0, 0);
      bell.addColorStop(0, tint);
      bell.addColorStop(1, withAlpha(tint, 0.35));
      context.fillStyle = bell;
      context.beginPath();
      context.moveTo(-r * 0.05, 0);
      context.lineTo(-r * 0.2, -r * 0.56);
      context.quadraticCurveTo(0, -r * 0.64, r * 0.2, -r * 0.56);
      context.lineTo(r * 0.05, 0);
      context.closePath();
      context.fill();
      context.fillStyle = withAlpha(tint, 0.35);
      const stem = { x: -r * 0.06, y: 0, w: r * 0.12, h: r * 0.3, radius: r * 0.04 };
      context.beginPath();
      context.moveTo(stem.x + stem.radius, stem.y);
      context.arcTo(stem.x + stem.w, stem.y, stem.x + stem.w, stem.y + stem.h, stem.radius);
      context.arcTo(stem.x + stem.w, stem.y + stem.h, stem.x, stem.y + stem.h, stem.radius);
      context.arcTo(stem.x, stem.y + stem.h, stem.x, stem.y, stem.radius);
      context.arcTo(stem.x, stem.y, stem.x + stem.w, stem.y, stem.radius);
      context.closePath();
      context.fill();
      context.restore();
      // Miolo.
      context.fillStyle = '#2c303a';
      context.beginPath();
      context.arc(cx, cy, r * 0.1, 0, Math.PI * 2);
      context.fill();
      context.strokeStyle = 'rgba(255, 255, 255, 0.15)';
      context.beginPath();
      context.arc(cx, cy, r * 0.1 - 0.5, 0, Math.PI * 2);
      context.stroke();
    }
  }
  customElements.define('bronze-leslie-rotor', LeslieRotor);
}

if (typeof customElements !== 'undefined') {
  if (!customElements.get('bronze-encoder')) defineStudioEncoder();
  if (!customElements.get('bronze-envelope-display')) defineEnvelopeDisplay();
  if (!customElements.get('bronze-vfader')) defineVerticalFader();
  if (!customElements.get('bronze-leslie-rotor')) defineLeslieRotor();
}
