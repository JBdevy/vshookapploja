// Páginas de performance dentro do Config do módulo (BronzeNativePerformanceEditor do Swift):
// Velocity (com Global e pontos livres), a curva do Amp e o limite de velocity do Glide.
// Abrem no lugar do workspace, com as abas visíveis e nenhuma selecionada.
import {
  VELOCITY_INPUT_GRID,
  velocityModeLabel,
  type VelocityCurveMode,
  type VelocityCurveSettings,
  type VelocityPoints,
} from './VelocityCurveView';
import { glideVelocityDescription, type GlideVelocitySettings } from './GlideView';

export type PerformanceSection = 'velocity' | 'amp' | 'glide';

export function isPerformanceSection(value: unknown): value is PerformanceSection {
  return value === 'velocity' || value === 'amp' || value === 'glide';
}

export interface StudioVelocityPage {
  section: 'velocity' | 'amp';
  curve: VelocityCurveSettings;
  /** Velocity: o limitador (linha laranja tracejada). */
  ceiling: number;
  /** Amp: a % do amplificador. */
  depth: number;
  /** Velocity em Global: os módulos que usam a curva Global agora. */
  globalModules: readonly string[];
}

// Ordem dos botões: no Velocity o Global fica à direita do Fixed; o Amp tem só cinco modos.
const VELOCITY_MODES: readonly VelocityCurveMode[] = ['soft', 'middle', 'hard', 'fixed', 'global', 'user'];
const AMP_MODES: readonly VelocityCurveMode[] = ['soft', 'middle', 'hard', 'fixed', 'user'];

/** Curva desenhada: o Global e o User usam as posições livres; os outros modos, a grade. */
function graphInputs(curve: VelocityCurveSettings): VelocityPoints {
  return [...(curve.inputs ?? VELOCITY_INPUT_GRID)] as VelocityPoints;
}

function sliderFill(value: number, min: number, max: number): string {
  return String(Math.min(1, Math.max(0, (value - min) / Math.max(1, max - min))));
}

export function globalVelocityText(modules: readonly string[]): string {
  return `Global: a mesma curva ${modules.length === 1 ? 'no módulo' : 'nos módulos'} ${modules.join(', ')}`;
}

export function createStudioVelocityMarkup(page: StudioVelocityPage): string {
  const amp = page.section === 'amp';
  const modes = amp ? AMP_MODES : VELOCITY_MODES;
  const curve = page.curve;
  const fixed = curve.points[0];
  return `
    <section class="studio-performance studio-performance--${page.section}" data-studio-performance="${page.section}"
      data-mode="${curve.mode}" data-points="${curve.points.join(',')}" data-inputs="${graphInputs(curve).join(',')}"
      data-ceiling="${page.ceiling}">
      <div class="studio-performance__modes" role="group" aria-label="${amp ? 'Curva do amplificador' : 'Curva de velocity'}">
        ${modes.map((mode) => `<button type="button" data-performance-mode="${mode}" class="${mode === curve.mode ? 'is-selected' : ''}" aria-pressed="${mode === curve.mode}">${velocityModeLabel(mode)}</button>`).join('')}
      </div>
      <div class="studio-performance__body">
        <div class="studio-performance__graph" data-performance-graph aria-label="${amp ? 'Curva do amplificador' : 'Curva de velocity'}">
          <svg data-performance-svg aria-hidden="true"></svg>
        </div>
        ${amp ? `
          <div class="studio-performance__side studio-performance__side--amp">
            <span>Amplificador</span>
            <input class="studio-slider studio-slider--yellow" type="range" min="0" max="100" step="1" value="${page.depth}"
              style="--fill:${sliderFill(page.depth, 0, 100)}" data-performance-depth aria-label="Amplificador">
            <output data-performance-depth-output>${page.depth}%</output>
            <small data-performance-depth-help>${page.depth === 0 ? 'Volume igual em qualquer toque' : 'Volume segue o velocity'}</small>
          </div>
        ` : `
          <div class="studio-performance__side">
            <span>Limitador</span>
            <input class="studio-slider" type="range" min="1" max="127" step="1" value="${page.ceiling}"
              style="--fill:${sliderFill(page.ceiling, 1, 127)}" data-performance-ceiling aria-label="Limitador">
            <output data-performance-ceiling-output>${page.ceiling}</output>
          </div>
        `}
      </div>
      ${!amp && curve.mode === 'global' ? `<p class="studio-performance__global" data-performance-global>${globalVelocityText(page.globalModules)}</p>` : ''}
      ${curve.mode === 'fixed' ? `
        <label class="studio-performance__fixed">
          <span data-performance-fixed-label>Fixed: ${fixed}</span>
          <input class="studio-slider" type="range" min="0" max="127" step="1" value="${fixed}"
            style="--fill:${sliderFill(fixed, 0, 127)}" data-performance-fixed aria-label="Fixed">
        </label>
      ` : ''}
    </section>
  `;
}

export function createStudioGlideMarkup(velocity: GlideVelocitySettings): string {
  return `
    <section class="studio-performance studio-performance--glide" data-studio-performance="glide">
      <div class="module-effect-editor studio-performance__surface" data-module-effect-editor="glide-velocity"
        data-enabled="${velocity.enabled}" data-inverted="${velocity.inverted}" style="--glide-split:${velocity.threshold / 127}">
        <div class="studio-performance__switches">
          <button type="button" data-performance-glide-power class="${velocity.enabled ? 'is-on' : 'is-off'}" aria-pressed="${velocity.enabled}">${velocity.enabled ? 'ON' : 'OFF'}</button>
          <button type="button" data-performance-glide-invert class="${velocity.inverted ? 'is-selected' : ''}" aria-pressed="${velocity.inverted}">Inverter</button>
        </div>
        <div class="studio-performance__zones" aria-hidden="true"><span></span><span></span><i></i></div>
        <div class="studio-performance__scale" aria-hidden="true"><span>0</span><span>127</span></div>
        <label class="studio-performance__threshold">
          <span>Limite de velocity</span>
          <input class="studio-slider studio-slider--orange" type="range" min="0" max="127" step="1" value="${velocity.threshold}"
            style="--fill:${sliderFill(velocity.threshold, 0, 127)}" data-performance-glide-threshold aria-label="Limite de velocity do Glide">
          <output data-performance-glide-output>${velocity.threshold}</output>
        </label>
        <p data-performance-glide-help>${glideVelocityDescription(velocity)}</p>
      </div>
    </section>
  `;
}

/** Atualiza o Glide sem recriar a página (o slider continua na mão). */
export function updateStudioGlideMarkup(editor: HTMLElement, velocity: GlideVelocitySettings): void {
  const surface = editor.querySelector<HTMLElement>('[data-module-effect-editor="glide-velocity"]');
  if (!surface) return;
  surface.dataset.enabled = String(velocity.enabled);
  surface.dataset.inverted = String(velocity.inverted);
  surface.style.setProperty('--glide-split', String(velocity.threshold / 127));
  const power = surface.querySelector<HTMLButtonElement>('[data-performance-glide-power]');
  if (power) {
    power.textContent = velocity.enabled ? 'ON' : 'OFF';
    power.classList.toggle('is-on', velocity.enabled);
    power.classList.toggle('is-off', !velocity.enabled);
    power.setAttribute('aria-pressed', String(velocity.enabled));
  }
  const invert = surface.querySelector<HTMLButtonElement>('[data-performance-glide-invert]');
  invert?.classList.toggle('is-selected', velocity.inverted);
  invert?.setAttribute('aria-pressed', String(velocity.inverted));
  const input = surface.querySelector<HTMLInputElement>('[data-performance-glide-threshold]');
  if (input) {
    if (input.value !== String(velocity.threshold)) input.value = String(velocity.threshold);
    input.style.setProperty('--fill', sliderFill(velocity.threshold, 0, 127));
  }
  const output = surface.querySelector<HTMLOutputElement>('[data-performance-glide-output]');
  if (output) output.value = String(velocity.threshold);
  const help = surface.querySelector<HTMLElement>('[data-performance-glide-help]');
  if (help) help.textContent = glideVelocityDescription(velocity);
}

export function setStudioSliderFill(input: HTMLInputElement): void {
  input.style.setProperty('--fill', sliderFill(Number(input.value), Number(input.min || 0), Number(input.max || 100)));
}

/** 1 pt do Swift em px CSS (0.77 no desktop, 1 no resto). */
function pointSize(element: Element): number {
  const value = Number.parseFloat(getComputedStyle(element).getPropertyValue('--pt'));
  return Number.isFinite(value) && value > 0 ? value : 1;
}

function readNumbers(value: string | undefined, fallback: Readonly<VelocityPoints>): VelocityPoints {
  const parts = (value ?? '').split(',').map(Number);
  return parts.length === 5 && parts.every(Number.isFinite) ? parts as VelocityPoints : [...fallback] as VelocityPoints;
}

/**
 * Desenha o gráfico como o Canvas do Swift: margem de 14 pt, grade 5x5 em branco 15%,
 * curva de 3 pt, alças de 20 pt com borda branca de 2 pt e, no Velocity, o limitador
 * tracejado (5, 4) em laranja.
 */
export function drawStudioVelocityGraph(editor: HTMLElement): void {
  const graph = editor.querySelector<HTMLElement>('[data-performance-graph]');
  const svg = graph?.querySelector<SVGSVGElement>('[data-performance-svg]');
  if (!graph || !svg) return;
  const pt = pointSize(graph);
  const box = graph.getBoundingClientRect();
  const fullWidth = Math.max(1, box.width);
  const fullHeight = Math.max(1, box.height);
  const inset = 14 * pt;
  const width = Math.max(1, fullWidth - inset * 2);
  const height = Math.max(1, fullHeight - inset * 2);
  const points = readNumbers(editor.dataset.points, VELOCITY_INPUT_GRID);
  const inputs = readNumbers(editor.dataset.inputs, VELOCITY_INPUT_GRID);
  const amp = editor.dataset.studioPerformance === 'amp';
  const x = (input: number) => inset + width * input / 127;
  const y = (value: number) => inset + height * (1 - value / 127);
  const grid: string[] = [];
  for (let index = 0; index <= 4; index += 1) {
    const gx = inset + width * index / 4;
    const gy = inset + height * index / 4;
    grid.push(`M${gx} ${inset}V${height + inset}`, `M${inset} ${gy}H${width + inset}`);
  }
  const curve = points.map((value, index) => `${index === 0 ? 'M' : 'L'}${x(inputs[index]!)} ${y(value)}`).join('');
  const ceiling = Number(editor.dataset.ceiling);
  const limit = amp || !Number.isFinite(ceiling) ? ''
    : `<path class="studio-performance__ceiling" d="M${inset} ${y(ceiling)}H${width + inset}" stroke-width="${pt}" stroke-dasharray="${5 * pt} ${4 * pt}" />`;
  svg.setAttribute('viewBox', `0 0 ${fullWidth} ${fullHeight}`);
  svg.setAttribute('width', String(fullWidth));
  svg.setAttribute('height', String(fullHeight));
  svg.innerHTML = `
    <path class="studio-performance__grid" d="${grid.join('')}" stroke-width="${pt}" />
    <path class="studio-performance__curve" d="${curve}" stroke-width="${3 * pt}" />
    ${limit}
    ${points.map((value, index) => `<circle data-performance-point="${index}" cx="${x(inputs[index]!)}" cy="${y(value)}" r="${10 * pt}" stroke-width="${2 * pt}" />`).join('')}
  `;
}

/** Valor e posição de entrada do toque no gráfico (a mesma conta do arrasto do Swift). */
export function studioGraphValue(editor: HTMLElement, clientX: number, clientY: number): { value: number; input: number } {
  const graph = editor.querySelector<HTMLElement>('[data-performance-graph]');
  if (!graph) return { value: 0, input: 0 };
  const pt = pointSize(graph);
  const box = graph.getBoundingClientRect();
  const inset = 14 * pt;
  const width = Math.max(1, box.width - inset * 2);
  const height = Math.max(1, box.height - inset * 2);
  const value = Math.round(127 * (1 - (clientY - box.top - inset) / height));
  const input = Math.round(127 * (clientX - box.left - inset) / width);
  return { value: Math.min(127, Math.max(0, value)), input: Math.min(127, Math.max(0, input)) };
}

/** Atualiza curva e pontos durante o arrasto, sem recriar a página. */
export function updateStudioVelocityCurve(editor: HTMLElement, curve: VelocityCurveSettings): void {
  editor.dataset.points = curve.points.join(',');
  editor.dataset.inputs = graphInputs(curve).join(',');
  const fixed = editor.querySelector<HTMLInputElement>('[data-performance-fixed]');
  if (fixed && curve.mode === 'fixed') {
    if (fixed.value !== String(curve.points[0])) fixed.value = String(curve.points[0]);
    setStudioSliderFill(fixed);
    const label = editor.querySelector<HTMLElement>('[data-performance-fixed-label]');
    if (label) label.textContent = `Fixed: ${curve.points[0]}`;
  }
  drawStudioVelocityGraph(editor);
}

/** Redesenha quando o gráfico muda de tamanho (janela redimensionada). */
export function mountStudioPerformance(workspace: HTMLElement): void {
  const editor = workspace.querySelector<HTMLElement>('[data-studio-performance="velocity"], [data-studio-performance="amp"]');
  const graph = editor?.querySelector<HTMLElement>('[data-performance-graph]');
  if (!editor || !graph) return;
  drawStudioVelocityGraph(editor);
  if (typeof ResizeObserver === 'undefined') return;
  const observer = new ResizeObserver(() => {
    if (!graph.isConnected) { observer.disconnect(); return; }
    drawStudioVelocityGraph(editor);
  });
  observer.observe(graph);
}
