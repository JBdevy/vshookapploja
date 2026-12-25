import { hookKeysNative } from '../../platform/native/HookKeysNative';
import { isRecordingTrackId, type LocalTrack, type TrackLibraryStore } from './TrackLibraryStore';

// Rec do tablet Android. Mesmo comportamento do iPad e do Mac: REC vermelho ao
// lado do Play, armar pede confirmação, parar não; depois de parar o nome já
// vem como "Rec - 001" e a gravação entra na playlist fixa My Record.

export const RECORD_SOURCES: ReadonlyArray<{ bit: number; name: string; detail: string }> = [
  { bit: 1, name: 'Playlist', detail: 'Música tocando na playlist' },
  { bit: 2, name: 'Pads', detail: 'Pads de ambiente' },
  { bit: 4, name: 'Efects', detail: 'Pads de efeito (FX)' },
  { bit: 8, name: 'Click', detail: 'Metrônomo' },
  { bit: 16, name: 'Módulos', detail: 'Teclados: módulos, Organ e Synth' },
];
const SOURCES_KEY = 'bronze.recordSources';
const ALL_SOURCES = 31;

export function recordSources(): number {
  const value = Number(localStorage.getItem(SOURCES_KEY));
  return Number.isInteger(value) && value >= 1 && value <= ALL_SOURCES ? value : ALL_SOURCES;
}

export function setRecordSource(bit: number, enabled: boolean): number {
  const current = recordSources();
  const next = enabled ? current | bit : current & ~bit;
  if (next === 0) return current;
  localStorage.setItem(SOURCES_KEY, String(next));
  return next;
}

/** O REC existe em tablet e celular, mas só para quem desbloqueou a biblioteca. */
export function recordingAvailable(libraryUnlocked: boolean): boolean {
  return libraryUnlocked && hookKeysNative.recorder.isAvailable();
}

/** Gravando, a Config Rec fica travada (como no app nativo). */
export function createRecordConfigMarkup(recording = false): string {
  const sources = recordSources();
  return `
    <section class="app-settings-panel app-settings-panel--record" aria-label="Config Rec">
      ${RECORD_SOURCES.map((source) => `
        <label class="app-settings-toggle">
          <span>
            <strong>${source.name}</strong>
            <small>${source.detail}</small>
          </span>
          <input type="checkbox" data-record-source="${source.bit}"${sources & source.bit ? ' checked' : ''}${recording ? ' disabled' : ''}>
          <i aria-hidden="true"></i>
        </label>
      `).join('')}
      <p class="app-settings-record-note">${recording ? 'Pare a gravação para mudar.' : 'Gera um WAV estéreo (L/R) na playlist My Record. Deixe pelo menos uma fonte ligada.'}</p>
    </section>
  `;
}

function escapeMarkup(value: string): string {
  return value.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;').replaceAll("'", '&#039;');
}

export class RecordingController {
  private button: HTMLButtonElement | null = null;
  private recordingId: string | null = null;
  private watch: number | null = null;
  private busy = false;
  private readonly handleClick = () => void this.onClick();

  constructor(
    private readonly root: HTMLElement,
    private readonly library: TrackLibraryStore,
    private readonly onSaved: () => void | Promise<void>,
    private readonly setStatus: (message: string) => void,
  ) {}

  get recording(): boolean {
    return this.recordingId !== null;
  }

  mount(): void {
    const play = this.root.querySelector<HTMLButtonElement>('.track-transport [data-transport-action="play-stop"]');
    if (!play || this.button) return;
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'track-transport__rec';
    button.dataset.recordAction = 'toggle';
    button.textContent = 'REC';
    button.setAttribute('aria-pressed', 'false');
    button.addEventListener('click', this.handleClick);
    // REC na direita, depois do tempo da música.
    const remaining = play.closest('.track-transport')?.querySelector('[data-transport-remaining]');
    (remaining ?? play).insertAdjacentElement('afterend', button);
    play.closest('.track-transport')?.classList.add('has-rec');
    this.button = button;
  }

  destroy(): void {
    if (this.recordingId) void this.stop();
    this.stopWatch();
    this.button?.removeEventListener('click', this.handleClick);
    const transport = this.button?.closest('.track-transport');
    transport?.classList.remove('has-rec', 'is-recording');
    const camera = transport?.querySelector<HTMLButtonElement>('.track-transport__cam');
    if (camera) camera.disabled = false;
    this.button?.remove();
    this.button = null;
    document.querySelector('[data-record-dialog]')?.remove();
  }

  /** REC mapeado no MIDI: arma e para direto, sem a confirmação da tela (como no app nativo). */
  async toggleFromMidi(): Promise<void> {
    if (this.busy || !this.button) return;
    document.querySelector('[data-record-dialog]')?.remove();
    if (this.recordingId) await this.stop();
    else await this.start();
  }

  private async onClick(): Promise<void> {
    if (this.busy) return;
    if (this.recordingId) await this.stop();
    else this.showArmConfirmation();
  }

  private render(): void {
    if (!this.button) return;
    const active = this.recordingId !== null;
    this.button.classList.toggle('is-recording', active);
    // Rec armado: o transporte sai do roxo para o vermelho.
    this.button.closest('.track-transport')?.classList.toggle('is-recording', active);
    this.button.setAttribute('aria-pressed', String(active));
    this.button.setAttribute('aria-label', active ? 'Parar gravação' : 'Gravar');
    // Gravando pelo REC, o CAM (botão do player, ao lado) fica desligado.
    const camera = this.button.closest('.track-transport')?.querySelector<HTMLButtonElement>('.track-transport__cam');
    if (camera) camera.disabled = active;
  }

  private dialog(markup: string): HTMLElement {
    document.querySelector('[data-record-dialog]')?.remove();
    const dialog = document.createElement('section');
    dialog.className = 'user-sf2-remove-confirmation record-dialog';
    dialog.dataset.recordDialog = '';
    dialog.setAttribute('role', 'alertdialog');
    dialog.setAttribute('aria-modal', 'true');
    dialog.innerHTML = `<div><small>Bronze Keys</small>${markup}</div>`;
    (this.root.querySelector('.player-screen') ?? this.root).append(dialog);
    return dialog;
  }

  private showArmConfirmation(): void {
    const names = RECORD_SOURCES.filter((source) => recordSources() & source.bit).map(({ name }) => name);
    const dialog = this.dialog(`
      <strong>Armar gravação?</strong>
      <p>Entra na gravação: ${escapeMarkup(names.join(', '))}. Para mudar, abra Config Rec nas configurações.</p>
      <span>
        <button type="button" data-record-choice="cancel">Cancelar</button>
        <button type="button" data-record-choice="start" data-user-sf2-remove-choice="confirm">Gravar</button>
      </span>
    `);
    dialog.addEventListener('click', (event) => {
      const choice = (event.target as Element).closest<HTMLElement>('[data-record-choice]')?.dataset.recordChoice;
      if (!choice) return;
      dialog.remove();
      if (choice === 'start') void this.start();
    });
    dialog.querySelector<HTMLButtonElement>('[data-record-choice="start"]')?.focus();
  }

  private async start(): Promise<void> {
    this.busy = true;
    try {
      this.recordingId = await hookKeysNative.recorder.start(recordSources());
      this.render();
      // O áudio pode reiniciar (troca de saída); a gravação fecha sozinha e
      // aqui só se percebe isso.
      this.watch = window.setInterval(() => void this.checkStillRecording(), 1000);
    } catch {
      this.setStatus('Não foi possível iniciar a gravação. Confira se o áudio está ativo.');
    } finally {
      this.busy = false;
    }
  }

  private async checkStillRecording(): Promise<void> {
    if (!this.recordingId || this.busy) return;
    if (!await hookKeysNative.recorder.status().catch(() => true)) await this.stop();
  }

  private stopWatch(): void {
    if (this.watch !== null) window.clearInterval(this.watch);
    this.watch = null;
  }

  private async stop(): Promise<void> {
    this.busy = true;
    this.stopWatch();
    const id = this.recordingId;
    this.recordingId = null;
    this.render();
    try {
      const result = await hookKeysNative.recorder.stop();
      const recordingId = result.id ?? id;
      if (!recordingId || !isRecordingTrackId(recordingId) || result.size <= 44) {
        this.setStatus('A gravação falhou e não foi salva.');
        return;
      }
      await this.showNameDialog(recordingId, result.size);
    } catch {
      this.setStatus('A gravação falhou e não foi salva.');
    } finally {
      this.busy = false;
    }
  }

  private async nextName(): Promise<string> {
    const used = (await this.library.list())
      .filter((track) => isRecordingTrackId(track.id))
      .map((track) => /^rec\s*-\s*(\d+)$/i.exec(track.name.trim())?.[1])
      .filter((value): value is string => Boolean(value))
      .map(Number);
    return `Rec - ${String((used.length ? Math.max(...used) : 0) + 1).padStart(3, '0')}`;
  }

  private async showNameDialog(id: string, size: number): Promise<void> {
    const suggested = await this.nextName();
    const dialog = this.dialog(`
      <strong>Salvar gravação</strong>
      <input class="record-dialog__name" type="text" maxlength="80" autocomplete="off" spellcheck="false"
        aria-label="Nome da gravação" value="${escapeMarkup(suggested)}" data-record-name>
      <p>Fica na playlist My Record.</p>
      <span class="record-dialog__single">
        <button type="button" data-record-choice="save" data-user-sf2-remove-choice="confirm">Salvar</button>
      </span>
    `);
    const input = dialog.querySelector<HTMLInputElement>('[data-record-name]');
    const save = dialog.querySelector<HTMLButtonElement>('[data-record-choice="save"]');
    input?.addEventListener('input', () => { if (save) save.disabled = !input.value.trim(); });
    input?.addEventListener('keydown', (event) => { if (event.key === 'Enter') save?.click(); });
    save?.addEventListener('click', async () => {
      const name = input?.value.trim() || suggested;
      save.disabled = true;
      try {
        await this.library.addRecording(id, name, size);
        dialog.remove();
        await this.onSaved();
        this.setStatus(`${name} salva em My Record.`);
      } catch {
        save.disabled = false;
        this.setStatus('Não foi possível salvar a gravação.');
      }
    });
    input?.focus();
    input?.select();
  }
}

export async function exportRecording(track: LocalTrack, format: 'wav' | 'mp3'): Promise<void> {
  await hookKeysNative.recorder.export(track.id, format, track.name);
}

export async function deleteRecording(library: TrackLibraryStore, track: LocalTrack): Promise<void> {
  await hookKeysNative.recorder.delete(track.id);
  await library.deleteRecording(track.id);
}
