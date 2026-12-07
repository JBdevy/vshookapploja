import type { HttpClient } from '../../shared/api/HttpClient';

export interface AppSettingsResponse {
  ok: true;
  compatibilityVideoUrl: string;
}

export interface AccountProfile {
  id: number;
  email: string;
  name: string;
  createdAt: string | null;
  photoDataUrl: string;
}

export class AccountApi {
  constructor(private readonly http: HttpClient) {}

  getAppSettings(token: string): Promise<AppSettingsResponse> {
    return this.http.request('/api/orangekey/account/app-settings', {
      method: 'GET',
      token,
    });
  }

  getProfile(token: string): Promise<{ ok: true; profile: AccountProfile }> {
    return this.http.request('/api/orangekey/account/profile', {
      method: 'GET',
      token,
    });
  }

  saveProfilePhoto(token: string, imageDataUrl: string): Promise<{ ok: true; profile: AccountProfile }> {
    return this.http.request('/api/orangekey/account/profile/photo', {
      method: 'PUT',
      token,
      body: { imageDataUrl },
    });
  }

  saveProfileName(token: string, name: string): Promise<{ ok: true; profile: AccountProfile }> {
    return this.http.request('/api/orangekey/account/profile/name', {
      method: 'PUT',
      token,
      body: { name },
    });
  }
}
