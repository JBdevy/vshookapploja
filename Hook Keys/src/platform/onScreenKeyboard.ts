// Teclado próprio do Bronze Keys no Android: aparência do teclado escuro do
// iPhone, só letras e números, sem barra de sugestões. O teclado do sistema
// ocupava metade da tela e redimensionava a interface por trás.
// E-mail e senha (login) continuam com o teclado do sistema: precisam de @ e ponto.

type TextField = HTMLInputElement | HTMLTextAreaElement;
type Key = { kind: 'char'; text: string } | { kind: 'blank'; units: number } | { kind: 'shift' | 'delete' | 'space' | 'done' };

const TEXT_TYPES = new Set(['', 'text', 'search', 'number', 'tel']);
const SYSTEM_AUTOCOMPLETE = /email|password|username|url/i;

let root: HTMLElement | null = null;
let target: TextField | null = null;
let shifted = false;
let deleteDelay: number | null = null;
let deleteRepeat: number | null = null;
let onHeightChange: (height: number) => void = () => {};
let pointerDown = false;
let lastPointerUp = 0;

// O teclado só abre depois que o toque termina: se a tela mudasse com o dedo
// ainda encostado, o clique cairia no que ficou embaixo dele (ex.: uma cor do
// preset) e o campo perderia o foco.
function afterTap(run: () => void): void {
  if (!pointerDown && performance.now() - lastPointerUp > 400) {
    run();
    return;
  }
  let done = false;
  const go = (): void => {
    if (done) return;
    done = true;
    document.removeEventListener('click', go, true);
    window.setTimeout(run, 0);
  };
  document.addEventListener('click', go, true);
  window.setTimeout(go, 450);
}

export function wantsCustomKeyboard(element: Element | null): element is TextField {
  if (element instanceof HTMLTextAreaElement) return !element.readOnly && !element.disabled;
  if (!(element instanceof HTMLInputElement) || element.readOnly || element.disabled) return false;
  const type = (element.getAttribute('type') ?? '').toLowerCase();
  if (!TEXT_TYPES.has(type)) return false;
  if (SYSTEM_AUTOCOMPLETE.test(element.getAttribute('autocomplete') ?? '')) return false;
  return element.dataset.systemKeyboard !== 'true';
}

function markField(element: Element): void {
  if (wantsCustomKeyboard(element) && element.getAttribute('inputmode') !== 'none') {
    element.setAttribute('inputmode', 'none');
    element.setAttribute('autocomplete', element.getAttribute('autocomplete') || 'off');
    element.setAttribute('autocorrect', 'off');
    element.setAttribute('spellcheck', 'false');
  }
}

function markTree(node: Node): void {
  if (!(node instanceof Element)) return;
  if (node.matches('input, textarea')) markField(node);
  node.querySelectorAll('input, textarea').forEach(markField);
}

const rows: Key[][] = [
  [...'1234567890'].map((text) => ({ kind: 'char', text }) as Key),
  [...'qwertyuiop'].map((text) => ({ kind: 'char', text }) as Key),
  // Como no teclado do iPhone: ASDF com meio recuo, Shift/Apagar ao lado do ZXCVBNM
  // e o espaço no meio da última linha.
  [{ kind: 'blank', units: 0.5 }, ...[...'asdfghjkl'].map((text) => ({ kind: 'char', text }) as Key), { kind: 'blank', units: 0.5 }],
  [{ kind: 'shift' }, ...[...'zxcvbnm'].map((text) => ({ kind: 'char', text }) as Key), { kind: 'delete' }],
  [{ kind: 'blank', units: 2.5 }, { kind: 'space' }, { kind: 'done' }],
];

const SHIFT_ICON = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 3 3 12h5v8h8v-8h5z"/></svg>';
const DELETE_ICON = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 5h11a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1H9l-6-7z"/><path d="m11 9 6 6m0-6-6 6"/></svg>';

function keyMarkup(key: Key): string {
  switch (key.kind) {
    case 'blank':
      return `<span class="bronze-keyboard__blank" style="flex-grow: ${key.units}" aria-hidden="true"></span>`;
    case 'char':
      return `<button type="button" class="bronze-keyboard__key" data-key="${key.text}" aria-label="${key.text}">${key.text}</button>`;
    case 'shift':
      return `<button type="button" class="bronze-keyboard__key bronze-keyboard__key--special" data-key="shift" aria-label="Maiúscula">${SHIFT_ICON}</button>`;
    case 'delete':
      return `<button type="button" class="bronze-keyboard__key bronze-keyboard__key--special" data-key="delete" aria-label="Apagar">${DELETE_ICON}</button>`;
    case 'space':
      return '<button type="button" class="bronze-keyboard__key bronze-keyboard__key--space" data-key="space" aria-label="Espaço">espaço</button>';
    case 'done':
      return '<button type="button" class="bronze-keyboard__key bronze-keyboard__key--special bronze-keyboard__key--done" data-key="done" aria-label="OK">OK</button>';
  }
}

function ensureRoot(): HTMLElement {
  if (root) return root;
  root = document.createElement('div');
  root.className = 'bronze-keyboard';
  root.hidden = true;
  root.setAttribute('role', 'group');
  root.setAttribute('aria-label', 'Teclado');
  root.innerHTML = rows.map((row) => `<div class="bronze-keyboard__row">${row.map(keyMarkup).join('')}</div>`).join('');
  // pointerdown sem default: o campo não perde o foco ao tocar numa tecla.
  root.addEventListener('pointerdown', onKeyDown);
  root.addEventListener('pointerup', stopDeleteRepeat);
  root.addEventListener('pointercancel', stopDeleteRepeat);
  root.addEventListener('pointerleave', stopDeleteRepeat);
  root.addEventListener('mousedown', (event) => event.preventDefault());
  document.body.append(root);
  return root;
}

function setShift(on: boolean): void {
  shifted = on;
  root?.querySelectorAll<HTMLButtonElement>('.bronze-keyboard__key[data-key]').forEach((button) => {
    const key = button.dataset.key ?? '';
    if (key.length === 1 && /[a-z]/.test(key)) button.textContent = on ? key.toUpperCase() : key;
  });
  root?.querySelector('[data-key="shift"]')?.classList.toggle('is-active', on);
}

function emitInput(field: TextField): void {
  field.dispatchEvent(new Event('input', { bubbles: true }));
}

function insert(text: string): void {
  const field = target;
  if (!field) return;
  const max = field.maxLength > 0 ? field.maxLength : Infinity;
  if (field.value.length >= max) return;
  if (field.selectionStart === null || field.selectionEnd === null) {
    field.value += text;
  } else {
    field.setRangeText(text, field.selectionStart, field.selectionEnd, 'end');
  }
  emitInput(field);
}

function deleteBackward(): void {
  const field = target;
  if (!field) return;
  const start = field.selectionStart;
  const end = field.selectionEnd;
  if (start === null || end === null) {
    field.value = field.value.slice(0, -1);
  } else if (start !== end) {
    field.setRangeText('', start, end, 'end');
  } else if (start > 0) {
    field.setRangeText('', start - 1, start, 'end');
  } else {
    return;
  }
  emitInput(field);
}

function finish(): void {
  const field = target;
  if (!field) return;
  field.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', code: 'Enter', bubbles: true, cancelable: true }));
  field.dispatchEvent(new KeyboardEvent('keyup', { key: 'Enter', code: 'Enter', bubbles: true }));
  field.dispatchEvent(new Event('change', { bubbles: true }));
  field.blur();
}

function stopDeleteRepeat(): void {
  if (deleteDelay !== null) window.clearTimeout(deleteDelay);
  if (deleteRepeat !== null) window.clearInterval(deleteRepeat);
  deleteDelay = null;
  deleteRepeat = null;
  root?.querySelectorAll('.is-pressed').forEach((button) => button.classList.remove('is-pressed'));
}

function onKeyDown(event: PointerEvent): void {
  const button = (event.target as Element | null)?.closest<HTMLButtonElement>('.bronze-keyboard__key');
  event.preventDefault();
  if (!button) return;
  stopDeleteRepeat();
  button.classList.add('is-pressed');
  const key = button.dataset.key ?? '';
  if (key === 'delete') {
    deleteBackward();
    deleteDelay = window.setTimeout(() => {
      deleteRepeat = window.setInterval(deleteBackward, 80);
    }, 450);
  } else if (key === 'shift') {
    setShift(!shifted);
  } else if (key === 'space') {
    insert(' ');
  } else if (key === 'done') {
    finish();
  } else if (key) {
    insert(shifted ? key.toUpperCase() : key);
    if (shifted) setShift(false);
  }
}

export function isInsideCustomKeyboard(node: EventTarget | null): boolean {
  return Boolean(root && node instanceof Node && root.contains(node));
}

function show(field: TextField): void {
  target = field;
  afterTap(() => {
    if (target === field && document.activeElement === field) reveal();
  });
}

function reveal(): void {
  const keyboard = ensureRoot();
  if (keyboard.hidden) {
    keyboard.hidden = false;
    setShift(false);
  }
  document.documentElement.dataset.customKeyboard = 'open';
  const height = keyboard.getBoundingClientRect().height;
  document.documentElement.style.setProperty('--custom-keyboard-height', `${Math.round(height)}px`);
  onHeightChange(height);
}

function hide(): void {
  target = null;
  stopDeleteRepeat();
  if (!root || root.hidden) return;
  root.hidden = true;
  document.documentElement.dataset.customKeyboard = 'closed';
  document.documentElement.style.setProperty('--custom-keyboard-height', '0px');
  onHeightChange(0);
}

export function installCustomKeyboard(heightChanged: (height: number) => void): void {
  onHeightChange = heightChanged;
  document.documentElement.dataset.customKeyboard = 'closed';
  document.addEventListener('pointerdown', () => { pointerDown = true; }, true);
  const release = (): void => {
    pointerDown = false;
    lastPointerUp = performance.now();
  };
  document.addEventListener('pointerup', release, true);
  document.addEventListener('pointercancel', release, true);
  markTree(document.body);
  new MutationObserver((records) => {
    for (const record of records) {
      if (record.type === 'attributes') markTree(record.target);
      record.addedNodes.forEach(markTree);
    }
  }).observe(document.body, { childList: true, subtree: true, attributes: true, attributeFilter: ['type', 'readonly', 'disabled'] });

  document.addEventListener('focusin', (event) => {
    const field = event.target as Element | null;
    if (field && wantsCustomKeyboard(field)) {
      markField(field);
      show(field);
    } else if (!isInsideCustomKeyboard(field)) {
      hide();
    }
  });
  document.addEventListener('focusout', () => {
    window.setTimeout(() => {
      if (!wantsCustomKeyboard(document.activeElement)) hide();
    }, 0);
  });
}
