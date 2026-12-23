// Tela do download do pacote do Bronze Drummer (igual à do Mac/iPad): fotos da aba Kit passando
// ao fundo a cada 2 s com fade, sob uma sombra escura, e a barra com "X MB de Y MB".
import { KIT_PHOTOS, PACK_TOTAL_BYTES } from './DrummerModel';
import type { DrummerController } from './DrummerController';
import { drummerImage } from './DrummerEditor';

const megabytes = (bytes: number) => `${Math.round(bytes / 1_048_576)} MB`;

export function drummerPackMessage(): string {
  return `O Bronze Drummer precisa baixar um pacote adicional com as peças da bateria (${megabytes(PACK_TOTAL_BYTES)}). Baixar agora?`;
}

/** Abre a tela e baixa o pacote. Resolve true quando terminou (false se cancelou ou deu erro e fechou). */
export function runDrummerDownload(parent: HTMLElement, controller: DrummerController): Promise<boolean> {
  return new Promise((resolve) => {
    const element = document.createElement('section');
    element.className = 'drummer-download';
    element.setAttribute('role', 'dialog');
    element.setAttribute('aria-label', 'Baixando o Bronze Drummer');
    element.innerHTML = `
      <div class="drummer-download__photos" aria-hidden="true"><img alt=""><img alt=""></div>
      <div class="drummer-download__shade" aria-hidden="true"></div>
      <div class="drummer-download__content">
        <strong>Bronze Drummer</strong>
        <p data-download-status>Baixando o pacote adicional…</p>
        <progress max="1" value="0" data-download-progress></progress>
        <small data-download-bytes>0 MB de ${megabytes(PACK_TOTAL_BYTES)}</small>
        <button type="button" class="drummer-back" data-download-action>Cancelar</button>
      </div>`;
    parent.append(element);

    // Slideshow: duas imagens que se alternam por opacidade.
    const images = [...element.querySelectorAll<HTMLImageElement>('.drummer-download__photos img')];
    let index = Math.floor(Math.random() * KIT_PHOTOS.length);
    let front = 0;
    const show = async (photo: string) => {
      const url = await drummerImage(photo);
      if (!url || !element.isConnected) return;
      const next = images[1 - front]!;
      next.onload = () => {
        next.classList.add('is-visible');
        images[front]!.classList.remove('is-visible');
        front = 1 - front;
      };
      next.src = url;
    };
    void show(KIT_PHOTOS[index]!);
    const slideshow = window.setInterval(() => {
      index = (index + 1) % KIT_PHOTOS.length;
      void show(KIT_PHOTOS[index]!);
    }, 2000);

    let finished = false;
    const close = (result: boolean) => {
      if (finished) return;
      finished = true;
      window.clearInterval(slideshow);
      element.remove();
      resolve(result);
    };
    const action = element.querySelector<HTMLButtonElement>('[data-download-action]')!;
    action.addEventListener('click', () => {
      if (action.textContent === 'Cancelar') controller.cancelPack();
      close(false);
    });
    const progress = element.querySelector<HTMLProgressElement>('[data-download-progress]')!;
    const bytes = element.querySelector<HTMLElement>('[data-download-bytes]')!;
    void controller.downloadPack((done, total) => {
      progress.value = total > 0 ? done / total : 0;
      bytes.textContent = `${megabytes(done)} de ${megabytes(Math.max(1, total))}`;
    }).then((complete) => close(complete)).catch((error: unknown) => {
      if (finished) return;
      const status = element.querySelector<HTMLElement>('[data-download-status]')!;
      const text = error instanceof Error ? error.message : String(error);
      status.textContent = text.startsWith('O pacote') ? text : `Não foi possível baixar o pacote. ${text}`;
      status.classList.add('is-error');
      progress.hidden = true;
      bytes.hidden = true;
      action.textContent = 'Fechar';
    });
  });
}
