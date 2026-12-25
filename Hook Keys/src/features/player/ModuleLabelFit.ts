import { mobilePlayer } from './PlayerLayout';

/**
 * Igual ao minimumScaleFactor do Swift: a letra diminui até caber, no máximo até `min` do tamanho;
 * se ainda não couber, o CSS corta com "…". No Mac o Settings encolhe até 50% (BronzeGlassButtonStyle)
 * e o nome do timbre até 80% (60% no celular).
 */
/** Quanto o conteúdo ocupa da largura disponível (1 = cabe certinho). Texto puro é medido com fração de pixel. */
function fill(element: HTMLElement): number {
  if (element.children.length === 0 && element.firstChild) {
    const style = getComputedStyle(element);
    const room = element.clientWidth - Number.parseFloat(style.paddingLeft) - Number.parseFloat(style.paddingRight);
    const range = document.createRange();
    range.selectNodeContents(element);
    return room > 0 ? range.getBoundingClientRect().width / room : 1;
  }
  return element.scrollWidth / Math.max(1, element.clientWidth);
}

function fit(element: HTMLElement, min: number): void {
  element.style.removeProperty('font-size');
  if (element.clientWidth === 0) return;
  const base = Number.parseFloat(getComputedStyle(element).fontSize);
  if (!Number.isFinite(base) || base <= 0) return;
  // Com o "…" ligado o WebKit mede o texto já cortado: mede sem ele e devolve no fim.
  element.style.setProperty('text-overflow', 'clip', 'important');
  let size = base;
  for (let step = 0, used = fill(element); step < 12 && used > 1.001 && size > base * min + 0.01; step += 1, used = fill(element)) {
    size = Math.max(base * min, size * Math.min(0.97, Math.max(0.5, 1 / used)));
    element.style.setProperty('font-size', `${size}px`, 'important');
  }
  element.style.removeProperty('text-overflow');
}

/** Ajusta o Settings e o nome do timbre de cada módulo ao tamanho da janela e a cada troca de timbre. */
export function watchModuleLabels(root: HTMLElement): void {
  const settings = Array.from(root.querySelectorAll<HTMLElement>('.player-module__settings-button'));
  const labels = Array.from(root.querySelectorAll<HTMLElement>('.player-module__sound-label'));
  const soundMin = mobilePlayer ? 0.6 : 0.8;
  const run = (): void => {
    for (const button of settings) fit(button, 0.5);
    for (const label of labels) {
      if (label.classList.contains('is-empty')) label.style.removeProperty('font-size');
      else fit(label, soundMin);
    }
  };
  let frame = 0;
  const schedule = (): void => {
    if (frame) return;
    frame = requestAnimationFrame(() => { frame = 0; run(); });
  };
  if (typeof ResizeObserver !== 'undefined') {
    const resize = new ResizeObserver(schedule);
    for (const button of settings) resize.observe(button);
    for (const label of labels) if (label.parentElement) resize.observe(label.parentElement);
  }
  const changes = new MutationObserver(schedule);
  for (const label of labels) changes.observe(label, { childList: true, characterData: true, subtree: true, attributes: true, attributeFilter: ['class'] });
  void document.fonts?.ready.then(schedule);
  schedule();
}
