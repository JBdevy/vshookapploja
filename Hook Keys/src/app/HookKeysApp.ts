import { mobilePlayer } from '../features/player/PlayerLayout';
import { PlayerScreen } from '../features/player/PlayerScreen';
import { PlayerStateService } from '../features/account/PlayerStateService';
import { createSessionVault } from '../platform/session/createSessionVault';
import { PlayerBackupService } from '../features/account/PlayerBackupService';
import { coverOrientationChange, prepareScreenOrientation } from '../platform/orientationTransition';

function requiredElement<T extends Element>(parent: ParentNode, selector: string): T {
  const element = parent.querySelector<T>(selector);
  if (!element) throw new Error(`Elemento obrigatório não encontrado: ${selector}`);
  return element;
}

type OctaveTransitionDirection = 'enter' | 'exit';

function createOctaveTransitionMarkup(direction: OctaveTransitionDirection): string {
  const meter = Array.from({ length: 19 }, (_, index) => (
    `<i style="--meter-index:${index};--meter-height:${34 + ((index * 29) % 63)}%"></i>`
  )).join('');
  const entering = direction === 'enter';
  return `
    <div class="octave-transition octave-transition--${direction}" data-octave-transition aria-hidden="true">
      <div class="octave-transition__atmosphere">
        <i></i><i></i><i></i>
      </div>
      <div class="octave-transition__deck">
        <header class="octave-transition__header">
          <div class="octave-transition__identity">
            <img src="/assets/icons/256x256.png" alt="">
            <div><span>BRONZE KEYS</span><small>PERFORMANCE INSTRUMENT</small></div>
          </div>
          <span class="octave-transition__engine-state"><i></i>${entering ? 'PREPARANDO MOTOR' : 'FINALIZANDO'}</span>
        </header>
        <div class="octave-transition__stage">
          <div class="octave-transition__meter">${meter}</div>
          <div class="octave-transition__title">
            <span>${entering ? 'INICIALIZANDO' : 'ENCERRANDO SESSÃO'}</span>
            <strong><b>BRONZE</b> KEYS</strong>
            <small>${entering ? 'Preparando sua performance' : 'Salvando sua performance'}</small>
          </div>
        </div>
        <footer class="octave-transition__footer">
          <div class="octave-transition__progress"><i></i></div>
          <span>BRONZE AUDIO ENGINE</span>
          <strong>${entering ? 'CARREGANDO' : 'SAFE EXIT'}</strong>
        </footer>
      </div>
      <div class="octave-transition__scan"></div>
    </div>
  `;
}

// Older installations can have local presets and downloads stored under an account email.
async function localStorageOwner(): Promise<string> {
  try {
    const owner = localStorage.getItem('bronze.mobile.storageOwner');
    if (owner) return owner;
  } catch { /* Device storage can be unavailable during startup. */ }
  const previous = await createSessionVault().readSession().catch(() => null);
  const owner = previous?.account?.email?.trim() || 'device-local';
  try { localStorage.setItem('bronze.mobile.storageOwner', owner); } catch { /* Session-only storage. */ }
  return owner;
}

function createWelcomeTransitionMarkup(): string {
  return `
    <section class="welcome-transition" data-welcome-transition role="status" aria-live="polite">
      <div class="welcome-transition__light" aria-hidden="true"></div>
      <div class="welcome-transition__content">
        <span class="welcome-transition__brand">BRONZE KEYS</span>
        <strong class="welcome-transition__text" data-welcome-text></strong>
        <i class="welcome-transition__caret" aria-hidden="true"></i>
        <small>PRONTO PARA SUA PERFORMANCE</small>
      </div>
      <div class="welcome-transition__line" aria-hidden="true"></div>
    </section>
  `;
}

export class HookKeysApp {
  private readonly screenRoot: HTMLElement;
  private playerScreen: PlayerScreen | null = null;
  private octaveTransition: HTMLElement | null = null;
  private screenChangeId = 0;

  constructor(root: HTMLElement) {
    root.innerHTML = `
      <aside class="orientation-guard" aria-live="polite">
        <div class="rotate-device" aria-hidden="true"><span></span></div>
        <strong>Gire o dispositivo</strong>
        <p>O Bronze Keys foi feito para ser usado na horizontal.</p>
      </aside>
      <div id="screen-root" class="screen-root"></div>
    `;
    this.screenRoot = requiredElement(root, '#screen-root');
  }

  start(): Promise<void> {
    return this.showPlayer();
  }

  private async showPlayer(): Promise<void> {
    const changeId = ++this.screenChangeId;
    const cover = coverOrientationChange();
    this.screenRoot.inert = true;
    this.octaveTransition?.remove();
    this.playerScreen?.destroy();
    this.playerScreen = null;
    this.screenRoot.replaceChildren();
    try {
      await prepareScreenOrientation('tablet');
      const storageOwner = await localStorageOwner();
      if (changeId !== this.screenChangeId) return;
      this.playerScreen = new PlayerScreen(
        this.screenRoot,
        { email: storageOwner },
        async () => {},
        null,
        new PlayerStateService(storageOwner),
        new PlayerBackupService(storageOwner),
        storageOwner,
      );
      this.playerScreen.mount();
      if (mobilePlayer) {
        cover.remove();
        await this.playerScreen.waitUntilReady();
        if (changeId !== this.screenChangeId) return;
        this.screenRoot.inert = false;
        await this.playerScreen?.activateLiveMidi();
        return;
      }
      const welcomeName = 'Músico';
      let welcome: Promise<void> | null = null;
      const revealPlayer = () => {
        if (changeId === this.screenChangeId) cover.remove();
      };
      const startWelcome = () => {
        if (changeId !== this.screenChangeId || welcome) return;
        // Prepara a tela de boas-vindas atrás do carregamento antes do fade dele.
        // Assim a cobertura preta nunca fica sozinha entre as duas animações.
        welcome = this.playWelcomeTransition(welcomeName, revealPlayer, true);
      };
      const loading = this.playOctaveTransition(
        'enter',
        startWelcome,
        this.playerScreen.waitUntilReady(),
      );
      // O preto protege somente a preparação. No fade final das boas-vindas ele
      // sai primeiro, para a animação revelar diretamente o player — nunca uma
      // tela preta enquanto o MIDI termina de ativar.
      cover.classList.add('orientation-transition-cover--startup');
      await loading;
      if (changeId !== this.screenChangeId) return;
      if (!welcome) welcome = this.playWelcomeTransition(welcomeName, revealPlayer);
      await welcome;
      if (changeId === this.screenChangeId) {
        this.screenRoot.inert = false;
        await this.playerScreen?.activateLiveMidi();
      }
    } catch (error) {
      if (changeId === this.screenChangeId) this.showStartupError(error);
    } finally {
      if (changeId === this.screenChangeId) this.screenRoot.inert = false;
      cover.remove();
    }
  }

  private showStartupError(error: unknown): void {
    this.octaveTransition?.remove();
    const overlay = document.createElement('div');
    overlay.className = 'startup-error';
    overlay.innerHTML = '<section role="alert"><h2>Não foi possível preparar o Bronze Keys</h2><p></p><button type="button">Tentar novamente</button></section>';
    requiredElement(overlay, 'p').textContent = error instanceof Error ? error.message : String(error);
    overlay.querySelector('button')?.addEventListener('click', () => { void this.showPlayer(); });
    document.body.append(overlay);
    this.octaveTransition = overlay;
  }

  private playOctaveTransition(
    direction: OctaveTransitionDirection,
    swapScreen?: () => void,
    readiness: Promise<void> = Promise.resolve(),
  ): Promise<void> {
    this.octaveTransition?.remove();
    const holder = document.createElement('div');
    holder.innerHTML = createOctaveTransitionMarkup(direction).trim();
    const overlay = holder.firstElementChild as HTMLElement | null;
    if (!overlay) {
      swapScreen?.();
      return Promise.resolve();
    }
    this.octaveTransition = overlay;
    document.body.append(overlay);

    const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    // Carregamento mínimo de 3 s (a animação de entrada termina em ~2,2 s); a
    // despedida do logout mantém os 6 s da própria animação.
    const totalDuration = direction === 'enter' ? 3000 : 6000;
    const swapDelay = reducedMotion ? 100 : 4400;
    return new Promise((resolve, reject) => {
      let swapped = false;
      const swap = () => {
        if (swapped) return;
        swapped = true;
        swapScreen?.();
      };
      // Anexa já o tratamento de rejeição: um erro rápido não fica sem handler.
      const prepared = readiness.then(() => null, error => ({ error }));
      window.requestAnimationFrame(() => {
        overlay.classList.add('is-running');
        if (swapScreen) window.setTimeout(swap, swapDelay);
        const minimum = new Promise<void>(done => window.setTimeout(done, totalDuration));
        void Promise.all([minimum, prepared]).then(async ([, failure]) => {
          if (failure) { reject(failure.error); return; }
          swap();
          if (direction === 'enter') {
            overlay.classList.add('is-complete');
            await new Promise(done => window.setTimeout(done, reducedMotion ? 0 : 180));
          }
          overlay.remove();
          if (this.octaveTransition === overlay) this.octaveTransition = null;
          resolve();
        });
      });
    });
  }

  private playWelcomeTransition(
    name: string,
    revealPlayer?: () => void,
    handoffFromLoading = false,
  ): Promise<void> {
    if (!handoffFromLoading) this.octaveTransition?.remove();
    const holder = document.createElement('div');
    holder.innerHTML = createWelcomeTransitionMarkup().trim();
    const overlay = holder.firstElementChild as HTMLElement | null;
    const textElement = overlay?.querySelector<HTMLElement>('[data-welcome-text]');
    if (!overlay || !textElement) return Promise.resolve();

    const fullText = `Bem Vindo, ${name}`;
    const characters = Array.from(fullText);
    overlay.setAttribute('aria-label', fullText);
    if (handoffFromLoading) {
      // Já entra completamente opaca, mas abaixo do carregamento. O fade do
      // carregamento passa diretamente para esta tela, sem revelar o preto.
      overlay.classList.add('welcome-transition--handoff', 'is-running');
    }
    this.octaveTransition = overlay;
    document.body.append(overlay);

    const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    return new Promise((resolve) => {
      let revealed = false;
      const reveal = () => {
        if (revealed) return;
        revealed = true;
        revealPlayer?.();
      };
      const finish = () => {
        reveal();
        overlay.remove();
        if (this.octaveTransition === overlay) this.octaveTransition = null;
        resolve();
      };
      if (!handoffFromLoading) {
        window.requestAnimationFrame(() => overlay.classList.add('is-running'));
      }
      if (reducedMotion) {
        textElement.textContent = fullText;
        window.setTimeout(finish, 1100);
        return;
      }

      let visibleCount = 0;
      const typeNext = () => {
        visibleCount += 1;
        textElement.textContent = characters.slice(0, visibleCount).join('');
        if (visibleCount < characters.length) {
          window.setTimeout(typeNext, 64);
          return;
        }
        window.setTimeout(eraseNext, 1050);
      };
      const eraseNext = () => {
        visibleCount -= 1;
        textElement.textContent = characters.slice(0, Math.max(0, visibleCount)).join('');
        if (visibleCount > 0) {
          window.setTimeout(eraseNext, 38);
          return;
        }
        reveal();
        overlay.classList.add('is-leaving');
        window.setTimeout(finish, 360);
      };
      window.setTimeout(typeNext, 380);
    });
  }
}
