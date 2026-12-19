// Cores escolhidas em Config › Background e Config › Fader (iguais ao iPad/Mac).

import { isDesktopRuntime } from '../../platform/runtime';

export type AppearanceTarget = 'background' | 'fader' | 'modules';

// Celular Android (e iPhone): fundo sempre preto, sem a opção Background.
export function phoneAppearance(): boolean {
  return !isDesktopRuntime() && Math.min(window.innerWidth, window.innerHeight) <= 520;
}

const STORAGE_KEYS: Record<AppearanceTarget, string> = {
  background: 'bronze.appearance.background',
  fader: 'bronze.appearance.fader',
  modules: 'bronze.appearance.modules',
};

export const APPEARANCE_DEFAULTS: Record<AppearanceTarget, string> = {
  background: '#1b2233',
  fader: '#111111',
  modules: '#131722',
};

export const APPEARANCE_CHOICES: Record<AppearanceTarget, readonly string[]> = {
  background: ['#1b2233', '#2c0977', '#0a0c11', '#000000', '#1e3328', '#3a3f4a', '#5a606b', '#8e939c', '#b4b8bf', '#d9dce1'],
  modules: ['#131722', '#000000', '#0a0c11', '#1b2233', '#2c0977', '#1e3328', '#2b3142', '#3a3f4a', '#5a606b', '#8e939c'],
  fader: ['#c6c6c6', '#ffffff', '#8e939c', '#3a3a3b', '#111111', '#ffba45', '#ff6a00', '#23b26d', '#3b6fe0', '#f0544c'],
};

const HEX_COLOR = /^#[0-9a-f]{6}$/i;

export function appearanceColor(target: AppearanceTarget): string {
  // Celular: sem a opção Background; o fundo segue Background Módulos.
  if (target === 'background' && phoneAppearance()) return appearanceColor('modules');
  try {
    const saved = localStorage.getItem(STORAGE_KEYS[target]);
    if (saved && HEX_COLOR.test(saved)) return saved.toLowerCase();
  } catch { /* armazenamento indisponível: usa o padrão */ }
  return APPEARANCE_DEFAULTS[target];
}

export function setAppearanceColor(target: AppearanceTarget, color: string): void {
  if (!HEX_COLOR.test(color)) return;
  try { localStorage.setItem(STORAGE_KEYS[target], color.toLowerCase()); } catch { /* segue só na memória */ }
  applyAppearance();
}

export function applyAppearance(root: HTMLElement = document.documentElement): void {
  root.style.setProperty('--player-backdrop', appearanceColor('background'));
  root.style.setProperty('--fader-handle-color', appearanceColor('fader'));
  root.style.setProperty('--module-background', appearanceColor('modules'));
}

export function createAppearanceMarkup(target: AppearanceTarget): string {
  const current = appearanceColor(target);
  const detail = target === 'background'
    ? 'Cor do fundo da interface, atrás dos módulos.'
    : target === 'modules' ? 'Cor do fundo dos cartões dos módulos.'
    : 'Cor da alça dos faders de volume dos módulos.';
  return `
    <section class="appearance-panel" aria-label="${appearanceTitle(target)}">
      <p class="appearance-panel__detail">${detail}</p>
      <div class="appearance-panel__grid" role="group">
        ${APPEARANCE_CHOICES[target].map((color) => `<button type="button" class="appearance-swatch${color === current ? ' is-selected' : ''}"
          data-appearance-color="${color}" aria-pressed="${color === current}" aria-label="Cor ${color}" style="--swatch:${color}"></button>`).join('')}
      </div>
      <div class="appearance-panel__actions">
        <label class="appearance-panel__custom">Outra cor <input type="color" value="${current}" data-appearance-custom></label>
        <button type="button" class="appearance-panel__reset" data-appearance-color="${APPEARANCE_DEFAULTS[target]}">Padrão</button>
      </div>
    </section>
  `;
}

export function appearanceTitle(target: AppearanceTarget): string {
  return target === 'background' ? 'Background' : target === 'modules' ? 'Background Módulos' : 'Fader';
}
