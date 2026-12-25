export type VelocityCurveMode = 'soft' | 'middle' | 'hard' | 'fixed' | 'user' | 'global';
export type VelocityPoints = [number, number, number, number, number];

export interface VelocityCurveSettings {
  mode: VelocityCurveMode;
  points: VelocityPoints;
  userPoints: VelocityPoints;
  fixedValue: number;
  /** Pontos livres: a posição de entrada (0..127) de cada ponto. Só no User; ausente = grade. */
  inputs?: VelocityPoints | null;
  /** Memória dos pontos livres do User. */
  userInputs?: VelocityPoints | null;
}

/** Posição de entrada dos cinco pontos na grade (a conta de sempre do motor). */
export const VELOCITY_INPUT_GRID: Readonly<VelocityPoints> = [0, 32, 64, 96, 127];

/** Velocity Global: uma curva só (alturas e posições) para todos os módulos em Global; fica fora dos presets. */
export interface GlobalVelocityCurve {
  curve: VelocityPoints;
  inputs: VelocityPoints | null;
}

export const DEFAULT_VELOCITY_CURVE: VelocityCurveSettings = {
  mode: 'soft',
  points: [0, 16, 44, 84, 127],
  userPoints: [0, 32, 64, 96, 127],
  fixedValue: 100,
};

export const VELOCITY_CURVES: Record<Exclude<VelocityCurveMode, 'user' | 'global'>, VelocityCurveSettings['points']> = {
  soft: [0, 16, 44, 84, 127],
  middle: [0, 32, 64, 96, 127],
  hard: [0, 52, 84, 108, 127],
  fixed: [100, 100, 100, 100, 100],
};

const MODE_LABELS: Record<VelocityCurveMode, string> = {
  soft: 'Soft',
  middle: 'Middle',
  hard: 'Hard',
  fixed: 'Fixed',
  user: 'User',
  global: 'Global',
};

export function velocityModeLabel(mode: VelocityCurveMode): string {
  return MODE_LABELS[mode];
}

/** Pontos livres válidos: cinco posições 0..127 em ordem crescente. */
export function readVelocityInputs(value: unknown): VelocityPoints | null {
  const points = readVelocityPoints(value);
  if (!points || points.some((point, index) => index > 0 && point < points[index - 1]!)) return null;
  return points.every((point, index) => point === VELOCITY_INPUT_GRID[index]) ? null : points;
}

/** Arrasto de um ponto: fica entre os vizinhos, sem cruzar (BronzeVelocityInputs.moving). */
export function moveVelocityInput(inputs: VelocityPoints | null | undefined, point: number, value: number): VelocityPoints {
  const next = [...(inputs ?? VELOCITY_INPUT_GRID)] as VelocityPoints;
  const low = point === 0 ? 0 : next[point - 1]!;
  const high = point === 4 ? 127 : next[point + 1]!;
  next[point] = Math.min(high, Math.max(low, clampVelocity(value)));
  return next;
}

export function readGlobalVelocityCurve(value: unknown): GlobalVelocityCurve | null {
  if (!value || typeof value !== 'object' || Array.isArray(value)) return null;
  const record = value as Record<string, unknown>;
  const curve = readVelocityPoints(record.points ?? record.curve);
  return curve ? { curve, inputs: readVelocityInputs(record.inputs) } : null;
}

export function readVelocityCurveSettings(value: unknown): VelocityCurveSettings {
  if (!value || typeof value !== 'object' || Array.isArray(value)) {
    return cloneDefaultVelocityCurve();
  }
  const record = value as Record<string, unknown>;
  const mode = isVelocityCurveMode(record.mode) ? record.mode : 'soft';
  const points = readVelocityPoints(record.points);
  // Compatibilidade com estados salvos antes de User ter memória própria:
  // se o modo salvo já era User, os pontos atuais são sua curva personalizada.
  const userPoints = readVelocityPoints(record.userPoints)
    ?? (mode === 'user' ? points : null)
    ?? [...DEFAULT_VELOCITY_CURVE.userPoints];
  const savedFixedValue = Number(record.fixedValue);
  const fixedValue = Number.isFinite(savedFixedValue)
    ? clampVelocity(savedFixedValue)
    : mode === 'fixed' && points
      ? clampVelocity(points[0])
      : DEFAULT_VELOCITY_CURVE.fixedValue;
  // Soft, Middle e Hard são curvas de fábrica: ajustar a tabela precisa
  // valer também para módulos salvos, então os pontos gravados não mandam.
  // No Fixed a linha é sempre plana no valor fixo, mesmo que os pontos salvos não estejam.
  // Global: os pontos guardados são a cópia da curva Global (quem manda é a curva Global).
  const activePoints = mode === 'user' || mode === 'global'
    ? points ?? velocityCurvePointsForMode(mode, userPoints, fixedValue)
    : velocityCurvePointsForMode(mode, userPoints, fixedValue);
  const userInputs = readVelocityInputs(record.userInputs) ?? (mode === 'user' ? readVelocityInputs(record.inputs) : null);
  return {
    mode,
    points: activePoints,
    userPoints,
    fixedValue,
    inputs: mode === 'user' ? readVelocityInputs(record.inputs) ?? userInputs : mode === 'global' ? readVelocityInputs(record.inputs) : null,
    userInputs,
  };
}

export function velocityCurvePreset(
  mode: VelocityCurveMode,
  current?: VelocityCurveSettings,
): VelocityCurveSettings {
  if (mode === 'user' || mode === 'global') {
    return {
      mode: 'user',
      points: [...(current?.userPoints ?? DEFAULT_VELOCITY_CURVE.userPoints)],
      userPoints: [...(current?.userPoints ?? DEFAULT_VELOCITY_CURVE.userPoints)],
      fixedValue: current?.fixedValue ?? DEFAULT_VELOCITY_CURVE.fixedValue,
      inputs: current?.userInputs ?? null,
      userInputs: current?.userInputs ?? null,
    };
  }
  if (mode === 'fixed') {
    const value = clampVelocity(current?.fixedValue ?? DEFAULT_VELOCITY_CURVE.fixedValue);
    return {
      mode,
      points: [value, value, value, value, value],
      userPoints: [...(current?.userPoints ?? DEFAULT_VELOCITY_CURVE.userPoints)],
      fixedValue: value,
      inputs: null,
      userInputs: current?.userInputs ?? null,
    };
  }
  return {
    mode,
    points: [...VELOCITY_CURVES[mode]],
    userPoints: [...(current?.userPoints ?? DEFAULT_VELOCITY_CURVE.userPoints)],
    fixedValue: current?.fixedValue ?? DEFAULT_VELOCITY_CURVE.fixedValue,
    inputs: null,
    userInputs: current?.userInputs ?? null,
  };
}

export function createVelocityCardMarkup(settings: Readonly<Record<string, unknown>>): string {
  const velocity = readVelocityCurveSettings(settings.velocityCurve);
  return `
    <button class="module-velocity-card" type="button" data-module-setting-action="open-velocity">
      <span>Velocity</span>
      <strong>${MODE_LABELS[velocity.mode]}</strong>
      <svg viewBox="0 0 240 52" preserveAspectRatio="none" aria-hidden="true">
        <path d="${velocityCurvePath(velocity.points, 240, 52, 3)}" />
      </svg>
    </button>
  `;
}

// Limite Velocity (a nota acima não toca) e o limitador do Velocity (a nota
// acima sai com o próprio valor). Os dois começam em 127, sem efeito.
export function readVelocityLimit(value: unknown): number {
  const parsed = Number(value);
  return Number.isFinite(parsed) ? clampVelocity(parsed) : 127;
}

// Piso do Limite Velocity: a tecla mais fraca que isto não toca. Nunca passa do topo; padrão 0 (sem piso).
export function readVelocityFloor(settings: Readonly<Record<string, unknown>>): number {
  const parsed = Number(settings.velocityFloor);
  return Math.min(readVelocityLimit(settings.velocityLimit), Number.isFinite(parsed) ? clampVelocity(parsed) : 0);
}

export function createVelocityCurveMarkup(
  settings: Readonly<Record<string, unknown>>,
  // side: coluna à direita da curva no lugar do limitador (o Cutoff do filtro).
  options: { ceiling?: number; side?: string; variant?: 'filter' | 'amp'; dimmed?: boolean } = {},
): string {
  const velocity = readVelocityCurveSettings(settings.velocityCurve);
  const ceiling = options.ceiling === undefined ? null : readVelocityLimit(options.ceiling);
  const side = options.side ?? (ceiling === null ? '' : velocityCeilingMarkup(ceiling));
  const plotMarkup = `
      <div class="velocity-curve-plot" data-velocity-curve-plot>
        <svg viewBox="0 0 640 260" preserveAspectRatio="none" aria-label="Entrada e saída da curva de velocity">
          <g class="velocity-curve-grid">
            <path d="M0 65H640M0 130H640M0 195H640M160 0V260M320 0V260M480 0V260" />
            <path class="velocity-curve-reference" d="M0 260L640 0" />
          </g>
          <path class="velocity-curve-line" data-velocity-curve-line d="${velocityCurvePath(velocity.points)}" />
          ${ceiling === null ? '' : `<rect class="velocity-ceiling-zone" data-velocity-ceiling-zone x="0" y="0" width="640" height="${velocityPointY(ceiling)}" />
          <path class="velocity-ceiling-line" data-velocity-ceiling-line d="M0 ${velocityPointY(ceiling)}H640" />`}
          <g class="velocity-curve-handles" data-velocity-curve-handles>
            ${velocity.points.map((point, index) => velocityHandleMarkup(index, point)).join('')}
          </g>
        </svg>
      </div>
  `;
  return `
    <section class="velocity-curve-editor${options.variant ? ` velocity-curve-editor--${options.variant}` : ''}${options.dimmed ? ' is-off' : ''}" data-velocity-mode="${velocity.mode}">
      <div class="velocity-curve-modes" role="radiogroup" aria-label="Curva de velocity">
        ${(Object.keys(MODE_LABELS) as VelocityCurveMode[]).filter((mode) => mode !== 'global').map((mode) => `
          <button
            class="${velocity.mode === mode ? 'is-selected' : ''}"
            type="button"
            data-velocity-mode-option="${mode}"
            role="radio"
            aria-checked="${velocity.mode === mode}"
          >${MODE_LABELS[mode]}</button>
        `).join('')}
      </div>
      ${side ? `<div class="velocity-curve-plot-row">${plotMarkup}${side}</div>` : plotMarkup}
      <label class="velocity-fixed-control" data-velocity-fixed-control${velocity.mode === 'fixed' ? '' : ' hidden'}>
        <span>Velocity fixa</span>
        <input type="range" min="0" max="127" step="1" value="${velocity.points[0]}" data-velocity-fixed-value>
        <output data-velocity-fixed-output>${velocity.points[0]}</output>
      </label>
      <p data-velocity-user-help${velocity.mode === 'user' ? '' : ' hidden'}>Arraste os pontos para desenhar livremente a resposta do toque.</p>
    </section>
  `;
}

export function updateVelocityCurveMarkup(container: HTMLElement, settings: VelocityCurveSettings): void {
  container.dataset.velocityMode = settings.mode;
  for (const button of container.querySelectorAll<HTMLButtonElement>('[data-velocity-mode-option]')) {
    const selected = button.dataset.velocityModeOption === settings.mode;
    button.classList.toggle('is-selected', selected);
    button.setAttribute('aria-checked', String(selected));
  }
  const line = container.querySelector<SVGPathElement>('[data-velocity-curve-line]');
  if (line) line.setAttribute('d', velocityCurvePath(settings.points));
  for (const handle of container.querySelectorAll<SVGCircleElement>('[data-velocity-point]')) {
    const index = Number(handle.dataset.velocityPoint);
    const value = settings.points[index];
    if (value === undefined) continue;
    handle.setAttribute('cy', String(velocityPointY(value)));
  }
  const fixedControl = container.querySelector<HTMLElement>('[data-velocity-fixed-control]');
  if (fixedControl) fixedControl.hidden = settings.mode !== 'fixed';
  const fixedInput = container.querySelector<HTMLInputElement>('[data-velocity-fixed-value]');
  if (fixedInput) fixedInput.value = String(settings.points[0]);
  const fixedOutput = container.querySelector<HTMLOutputElement>('[data-velocity-fixed-output]');
  if (fixedOutput) {
    fixedOutput.value = String(settings.points[0]);
    fixedOutput.textContent = String(settings.points[0]);
  }
  const userHelp = container.querySelector<HTMLElement>('[data-velocity-user-help]');
  if (userHelp) userHelp.hidden = settings.mode !== 'user';
}

export function velocityCurvePath(
  points: readonly number[],
  width = 640,
  height = 260,
  padding = 0,
): string {
  const usableWidth = Math.max(1, width - padding * 2);
  const usableHeight = Math.max(1, height - padding * 2);
  return points.map((value, index) => {
    const x = padding + (index / Math.max(1, points.length - 1)) * usableWidth;
    const y = padding + (1 - clampVelocity(value) / 127) * usableHeight;
    return `${index === 0 ? 'M' : 'L'}${round(x)} ${round(y)}`;
  }).join(' ');
}

export function velocityFromClientY(plot: HTMLElement, clientY: number): number {
  const rect = plot.getBoundingClientRect();
  if (rect.height <= 0) return 0;
  return clampVelocity((1 - ((clientY - rect.top) / rect.height)) * 127);
}

export function isVelocityCurveMode(value: unknown): value is VelocityCurveMode {
  return value === 'soft' || value === 'middle' || value === 'hard' || value === 'fixed' || value === 'user'
    || value === 'global';
}

function velocityCeilingMarkup(ceiling: number): string {
  return `
    <div class="velocity-ceiling" data-velocity-ceiling role="slider" tabindex="0"
      aria-label="Limitador de velocity" aria-valuemin="1" aria-valuemax="127" aria-valuenow="${ceiling}"
      style="--velocity-ceiling:${(ceiling / 127) * 100}">
      <span class="velocity-ceiling__track" data-velocity-ceiling-track><i></i><b></b></span>
      <output data-velocity-ceiling-output>${ceiling}</output>
    </div>
  `;
}

export function velocityCeilingFromClientY(track: HTMLElement, clientY: number): number {
  const rect = track.getBoundingClientRect();
  if (rect.height <= 0) return 127;
  return Math.max(1, clampVelocity((1 - ((clientY - rect.top) / rect.height)) * 127));
}

export function updateVelocityCeilingMarkup(container: HTMLElement, ceiling: number): void {
  const value = Math.max(1, clampVelocity(ceiling));
  const slider = container.querySelector<HTMLElement>('[data-velocity-ceiling]');
  if (slider) {
    // Número puro (0-100): o CSS multiplica por uma altura; "50%" tornava o
    // cálculo inválido e a alça ficava presa no topo.
    slider.style.setProperty('--velocity-ceiling', String((value / 127) * 100));
    slider.setAttribute('aria-valuenow', String(value));
  }
  const output = container.querySelector<HTMLOutputElement>('[data-velocity-ceiling-output]');
  if (output) {
    output.value = String(value);
    output.textContent = String(value);
  }
  container.querySelector('[data-velocity-ceiling-line]')?.setAttribute('d', `M0 ${velocityPointY(value)}H640`);
  container.querySelector('[data-velocity-ceiling-zone]')?.setAttribute('height', String(velocityPointY(value)));
}

function velocityHandleMarkup(index: number, value: number): string {
  return `<circle cx="${index * 160}" cy="${velocityPointY(value)}" r="11" data-velocity-point="${index}" />`;
}

function velocityPointY(value: number): number {
  return round((1 - clampVelocity(value) / 127) * 260);
}

function clampVelocity(value: unknown): number {
  const parsed = Number(value);
  return Math.round(Math.min(127, Math.max(0, Number.isFinite(parsed) ? parsed : 0)));
}

function readVelocityPoints(value: unknown): VelocityCurveSettings['points'] | null {
  if (!Array.isArray(value) || value.length !== 5
    || value.some((point) => !Number.isFinite(Number(point)))) return null;
  return value.map(clampVelocity) as VelocityCurveSettings['points'];
}

function velocityCurvePointsForMode(
  mode: VelocityCurveMode,
  userPoints: VelocityCurveSettings['points'],
  fixedValue: number,
): VelocityCurveSettings['points'] {
  if (mode === 'user' || mode === 'global') return [...userPoints];
  if (mode === 'fixed') return [fixedValue, fixedValue, fixedValue, fixedValue, fixedValue];
  return [...VELOCITY_CURVES[mode]];
}

function cloneDefaultVelocityCurve(): VelocityCurveSettings {
  return {
    ...DEFAULT_VELOCITY_CURVE,
    points: [...DEFAULT_VELOCITY_CURVE.points],
    userPoints: [...DEFAULT_VELOCITY_CURVE.userPoints],
  };
}

function round(value: number): number {
  return Math.round(value * 10) / 10;
}
