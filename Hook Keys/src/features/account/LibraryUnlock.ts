import { HttpClient } from '../../shared/api/HttpClient';

const storageKey = 'bronze.libraryUnlocked';
// Device key from the unlock: checked online so a client blocked in the panel,
// deleted or refunded loses access on this device too.
const tokenKey = 'bronze.libraryAccessToken';
export const blockedLibraryMessage = 'Seu acesso à biblioteca foi bloqueado. Entre em contato com o suporte ReiVsOficial no Instagram.';

function read(key: string): string | null {
  try { return localStorage.getItem(key); }
  catch { return null; }
}

function write(key: string, value: string | null): void {
  try {
    if (value === null) localStorage.removeItem(key);
    else localStorage.setItem(key, value);
  } catch { /* The browser may block local storage. */ }
}

export class LibraryUnlock {
  private readonly http = new HttpClient('https://hookupdate7.up.railway.app');
  private granted = false;
  private activating = false;
  private verifying = false;

  constructor() {
    this.granted = read(storageKey) === '1';
  }

  get unlocked(): boolean { return this.granted; }

  /** Returns the monthly unlock limit shown in the terms after a successful unlock. */
  async activate(email: string, cpf: string): Promise<number | null> {
    if (this.granted) return null;
    if (this.activating) throw new Error('Já existe uma validação em andamento.');
    this.activating = true;
    try {
      const result = await this.http.request<{ ok: boolean; libraryUnlocked: boolean; accessToken?: string; monthlyUnlockLimit?: number }>(
        '/api/orangekey/library/activate', {
          method: 'POST',
          credentials: 'omit',
          redirect: 'error',
          cache: 'no-store',
          body: { email: email.trim(), cpf: cpf.trim() },
        });
      if (result?.ok !== true || result.libraryUnlocked !== true) throw new Error('Não foi possível validar o cadastro agora.');
      write(storageKey, '1');
      if (typeof result.accessToken === 'string' && /^[0-9a-f]{64}$/.test(result.accessToken)) write(tokenKey, result.accessToken);
      this.granted = true;
      return typeof result.monthlyUnlockLimit === 'number' ? result.monthlyUnlockLimit : null;
    } finally {
      this.activating = false;
    }
  }

  /**
   * Asks the server, when online, whether this device's unlock is still valid. Returns the
   * message to show when access was removed (the library is locked again); null otherwise,
   * including offline.
   */
  async verify(): Promise<string | null> {
    const token = read(tokenKey);
    if (!this.granted || !token || this.verifying) return null;
    this.verifying = true;
    try {
      const result = await this.http.request<{ ok: boolean; active: boolean; message?: string }>('/api/orangekey/library/status', {
        method: 'POST',
        credentials: 'omit',
        redirect: 'error',
        cache: 'no-store',
        body: { token },
      });
      if (result?.ok !== true || result.active !== false) return null;
      this.revoke();
      return result.message || blockedLibraryMessage;
    } catch {
      return null;
    } finally {
      this.verifying = false;
    }
  }

  private revoke(): void {
    write(storageKey, null);
    write(tokenKey, null);
    this.granted = false;
  }
}

export function libraryTermsText(limit: number): string {
  return `Para evitar compartilhamentos, a biblioteca pode ser desbloqueada em dispositivos diferentes no máximo ${limit} vezes por mês.`
    + ' Não compartilhe sua compra: ela é única e para o seu uso. Caso sejam feitos muitos desbloqueios em um curto espaço de tempo,'
    + ' seu acesso poderá ser bloqueado e você terá que entrar em contato com o suporte ReiVsOficial no Instagram.';
}
