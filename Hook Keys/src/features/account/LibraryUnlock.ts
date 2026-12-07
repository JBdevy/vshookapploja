import { HttpClient } from '../../shared/api/HttpClient';

const storageKey = 'bronze.libraryUnlocked';

export class LibraryUnlock {
  private readonly http = new HttpClient('https://hookupdate7.up.railway.app');
  private granted = false;
  private activating = false;

  constructor() {
    try { this.granted = localStorage.getItem(storageKey) === '1'; }
    catch { /* The browser may block local storage. */ }
  }

  get unlocked(): boolean { return this.granted; }

  async activate(email: string, cpf: string): Promise<void> {
    if (this.granted) return;
    if (this.activating) throw new Error('Já existe uma validação em andamento.');
    this.activating = true;
    try {
      const result = await this.http.request<{ ok: boolean; libraryUnlocked: boolean }>('/api/orangekey/library/activate', {
        method: 'POST',
        credentials: 'omit',
        redirect: 'error',
        cache: 'no-store',
        body: { email: email.trim(), cpf: cpf.trim() },
      });
      if (result?.ok !== true || result.libraryUnlocked !== true) throw new Error('Não foi possível validar o cadastro agora.');
      try { localStorage.setItem(storageKey, '1'); }
      catch { /* Retain access for the current session if local storage is unavailable. */ }
      this.granted = true;
    } finally {
      this.activating = false;
    }
  }
}
