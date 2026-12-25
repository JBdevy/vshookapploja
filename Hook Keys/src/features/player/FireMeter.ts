// Medidor dos módulos em fogo (igual ao BronzeFireMeter do iPad/Mac): a chama sobe com o
// nível, a ponta tremula, o miolo é claro e faíscas sobem. Com cor, a chama fica na cor do
// timbre do módulo; sem cor, é o fogo laranja. Em silêncio nada é desenhado e o laço para.

interface FirePalette {
  outer: readonly [string, string, string];
  core: readonly [string, string, string];
  glow: string;
  spark: [number, number, number];
  lane: string;
}

const FIRE: FirePalette = {
  outer: ['#ff6a00', '#ff4300', '#d61f0a'],
  core: ['#fff7d1', '#ffd54a', '#ff9a1a'],
  glow: '#ff5a00',
  spark: [255, 192, 74],
  lane: '#140705',
};

function rgbToHsb(r: number, g: number, b: number): [number, number, number] {
  const max = Math.max(r, g, b);
  const min = Math.min(r, g, b);
  const delta = max - min;
  let hue = 0;
  if (delta > 0) {
    if (max === r) hue = ((g - b) / delta) % 6;
    else if (max === g) hue = (b - r) / delta + 2;
    else hue = (r - g) / delta + 4;
    hue /= 6;
    if (hue < 0) hue += 1;
  }
  return [hue, max === 0 ? 0 : delta / max, max];
}

function hsbToRgb(h: number, s: number, v: number): [number, number, number] {
  const i = Math.floor(h * 6);
  const f = h * 6 - i;
  const p = v * (1 - s);
  const q = v * (1 - f * s);
  const t = v * (1 - (1 - f) * s);
  switch (((i % 6) + 6) % 6) {
    case 0: return [v, t, p];
    case 1: return [q, v, p];
    case 2: return [p, v, t];
    case 3: return [p, q, v];
    case 4: return [t, p, v];
    default: return [v, p, q];
  }
}

const paletteCache = new Map<string, FirePalette>();

/** Chama na cor do timbre: o mesmo matiz (clareado quando a cor é escura), o miolo quase
 * branco, a ponta mais funda e o fundo da pista tingido. */
export function firePalette(color: string | null): FirePalette {
  if (!color || !/^#[0-9a-f]{6}$/i.test(color)) return FIRE;
  const key = color.toLowerCase();
  const cached = paletteCache.get(key);
  if (cached) return cached;
  const value = Number.parseInt(key.slice(1), 16);
  const [h, s, v] = rgbToHsb(((value >> 16) & 255) / 255, ((value >> 8) & 255) / 255, (value & 255) / 255);
  const [red, green, blue] = hsbToRgb(h, s, Math.max(v, 0.82));
  const shade = (t: number, target: number): [number, number, number] => [
    Math.round((red + (target - red) * t) * 255),
    Math.round((green + (target - green) * t) * 255),
    Math.round((blue + (target - blue) * t) * 255),
  ];
  const css = ([r, g, b]: [number, number, number]) => `rgb(${r}, ${g}, ${b})`;
  const palette: FirePalette = {
    outer: [css(shade(0.18, 1)), css(shade(0, 1)), css(shade(0.3, 0))],
    core: [css(shade(0.85, 1)), css(shade(0.5, 1)), css(shade(0.15, 1))],
    glow: css(shade(0, 1)),
    spark: shade(0.45, 1),
    lane: css(shade(0.92, 0)),
  };
  paletteCache.set(key, palette);
  return palette;
}

function flamePath(context: CanvasRenderingContext2D, x: number, width: number, bottom: number,
  top: number, amplitude: number, time: number, phase: number): void {
  context.beginPath();
  context.moveTo(x, bottom);
  const steps = 8;
  for (let step = 0; step <= steps; step += 1) {
    const u = step / steps;
    const tongue = Math.max(0, Math.sin(time * 8.3 + u * 7 + phase)) * 0.6
      + Math.max(0, Math.sin(time * 12.7 + u * 11 + phase * 2)) * 0.4;
    const edge = 1 - Math.abs(u - 0.5) * 1.2;
    context.lineTo(x + u * width, top - amplitude * tongue * edge);
  }
  context.lineTo(x + width, bottom);
  context.closePath();
}

function lanePath(context: CanvasRenderingContext2D, x: number, y: number, width: number, height: number): void {
  const radius = Math.min(width / 2, height / 2);
  context.beginPath();
  context.moveTo(x + radius, y);
  context.arcTo(x + width, y, x + width, y + height, radius);
  context.arcTo(x + width, y + height, x, y + height, radius);
  context.arcTo(x, y + height, x, y, radius);
  context.arcTo(x, y, x + width, y, radius);
  context.closePath();
}

function drawLane(context: CanvasRenderingContext2D, x: number, width: number, height: number,
  fill: number, palette: FirePalette, clipping: boolean, time: number): void {
  lanePath(context, x, 0, width, height);
  context.fillStyle = palette.lane;
  context.fill();
  if (fill > 0.002) {
    const levelHeight = height * Math.min(1, fill);
    const top = height - levelHeight;
    const amplitude = Math.min(14, Math.max(2, levelHeight * 0.16));
    // Brilho em volta da chama.
    context.save();
    context.shadowColor = palette.glow;
    context.shadowBlur = 6;
    context.globalAlpha = 0.55;
    context.fillStyle = palette.glow;
    flamePath(context, x, width, height, top, amplitude, time, 0);
    context.fill();
    context.restore();
    context.save();
    lanePath(context, x, 0, width, height);
    context.clip();
    const outer = context.createLinearGradient(0, height, 0, top - amplitude);
    outer.addColorStop(0, palette.outer[0]);
    outer.addColorStop(0.55, palette.outer[1]);
    outer.addColorStop(1, palette.outer[2]);
    context.fillStyle = outer;
    flamePath(context, x, width, height, top, amplitude, time, 0);
    context.fill();
    // Miolo claro, mais estreito e mais baixo.
    const coreX = x + width * 0.22;
    const coreWidth = width * 0.56;
    const coreTop = top + levelHeight * 0.28;
    const core = context.createLinearGradient(0, height, 0, coreTop - amplitude);
    core.addColorStop(0, palette.core[0]);
    core.addColorStop(0.5, palette.core[1]);
    core.addColorStop(1, palette.core[2]);
    context.fillStyle = core;
    flamePath(context, coreX, coreWidth, height, coreTop, amplitude * 0.8, time, 2.1);
    context.fill();
    // Faíscas subindo acima da chama.
    if (fill > 0.12) {
      const [sr, sg, sb] = palette.spark;
      for (let spark = 0; spark < 3; spark += 1) {
        const progress = (time * 0.9 + spark / 3) % 1;
        const y = top - amplitude - progress * Math.min(36, height * 0.25);
        const sx = x + width / 2 + Math.sin(time * 3.1 + spark * 2.3) * width * 0.3;
        const radius = Math.max(0.6, width * 0.12);
        context.fillStyle = `rgba(${sr}, ${sg}, ${sb}, ${(1 - progress) * 0.9})`;
        context.beginPath();
        context.arc(sx, y, radius, 0, Math.PI * 2);
        context.fill();
      }
    }
    // Passou de 0 dB: a ponta fica branca.
    if (clipping) {
      context.fillStyle = 'rgba(255, 255, 255, 0.95)';
      context.fillRect(x, 0, width, 4);
    }
    context.restore();
  }
  lanePath(context, x + 0.25, 0.25, width - 0.5, height - 0.5);
  context.strokeStyle = 'rgba(0, 0, 0, 0.7)';
  context.lineWidth = 0.5;
  context.stroke();
}

interface FireMeterState {
  canvas: HTMLCanvasElement;
  left: number;
  right: number;
  clipLeft: boolean;
  clipRight: boolean;
  palette: FirePalette;
  drawnEmpty: boolean;
  mono: boolean;
}

const meters = new Set<FireMeterState>();
let frame = 0;
let lastDraw = 0;
const reduceMotion = typeof window !== 'undefined' && typeof window.matchMedia === 'function'
  ? window.matchMedia('(prefers-reduced-motion: reduce)') : null;

function paint(state: FireMeterState, time: number): boolean {
  const { canvas } = state;
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  if (width <= 0 || height <= 0) return false;
  const scale = Math.min(3, window.devicePixelRatio || 1);
  const pixelWidth = Math.round(width * scale);
  const pixelHeight = Math.round(height * scale);
  if (canvas.width !== pixelWidth || canvas.height !== pixelHeight) {
    canvas.width = pixelWidth;
    canvas.height = pixelHeight;
  }
  const context = canvas.getContext('2d');
  if (!context) return false;
  context.setTransform(scale, 0, 0, scale, 0, 0);
  context.clearRect(0, 0, width, height);
  // Mono: uma pista só com a largura das duas (o nível já chega somado).
  if (state.mono) {
    drawLane(context, 0, width, height, state.left, state.palette, state.clipLeft || state.clipRight, time);
    return true;
  }
  const laneWidth = Math.max(1, (width - 1) / 2);
  drawLane(context, 0, laneWidth, height, state.left, state.palette, state.clipLeft, time);
  drawLane(context, laneWidth + 1, laneWidth, height, state.right, state.palette, state.clipRight, time + 1.7);
  return true;
}

function tick(now: number): void {
  frame = 0;
  // 30 quadros por segundo, como o TimelineView do Swift.
  if (now - lastDraw < 32) {
    frame = window.requestAnimationFrame(tick);
    return;
  }
  lastDraw = now;
  const time = reduceMotion?.matches ? 0 : now / 1000;
  let animating = false;
  let pending = false;
  for (const state of meters) {
    if (!state.canvas.isConnected) continue;
    const silent = state.left < 0.002 && state.right < 0.002;
    if (silent && state.drawnEmpty) continue;
    // Sem tamanho ainda (tela escondida): tenta de novo até conseguir desenhar a pista.
    const painted = paint(state, time);
    state.drawnEmpty = silent && painted;
    if (!silent) animating = true;
    else if (!painted) pending = true;
  }
  if (animating) frame = window.requestAnimationFrame(tick);
  else if (pending) window.setTimeout(wake, 250);
}

function wake(): void {
  if (frame === 0 && typeof window !== 'undefined') frame = window.requestAnimationFrame(tick);
}

// Tela redimensionada (tela dividida, janela): redesenha as pistas no tamanho novo.
if (typeof window !== 'undefined') {
  window.addEventListener('resize', () => {
    for (const state of meters) state.drawnEmpty = false;
    wake();
  });
}

export class FireMeter {
  private readonly state: FireMeterState;

  constructor(host: HTMLElement, mono = false) {
    const canvas = document.createElement('canvas');
    canvas.className = 'player-module__fire';
    canvas.setAttribute('aria-hidden', 'true');
    host.appendChild(canvas);
    this.state = { canvas, left: 0, right: 0, clipLeft: false, clipRight: false, palette: FIRE, drawnEmpty: false, mono };
    meters.add(this.state);
    wake();
  }

  /** Posições 0…1 (a mesma curva do fader) e se cada lado passou de 0 dB. */
  setLevels(left: number, right: number, clipLeft: boolean, clipRight: boolean): void {
    const state = this.state;
    if (Math.abs(state.left - left) < 0.002 && Math.abs(state.right - right) < 0.002
      && state.clipLeft === clipLeft && state.clipRight === clipRight) return;
    state.left = left;
    state.right = right;
    state.clipLeft = clipLeft;
    state.clipRight = clipRight;
    state.drawnEmpty = false;
    wake();
  }

  setTint(color: string | null): void {
    const palette = firePalette(color);
    if (palette === this.state.palette) return;
    this.state.palette = palette;
    this.state.drawnEmpty = false;
    wake();
  }

  destroy(): void {
    meters.delete(this.state);
    this.state.canvas.remove();
  }
}
