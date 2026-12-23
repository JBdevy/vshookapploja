import { Capacitor } from '@capacitor/core';

export const mobilePlayer = Capacitor.isNativePlatform() && ['android', 'ios'].includes(Capacitor.getPlatform());
// O desktop (Windows/Mac) mostra 10 módulos como o app nativo: 8 de timbre,
// depois o Organ e o Synth. As posições 9 e 10 do motor (números 9 e 10) são
// timbres comuns e aparecem antes do Organ (7) e do Synth (8), que mantêm o
// número de sempre para o estado salvo continuar valendo.
export const desktopPlayer = !mobilePlayer && typeof window !== 'undefined'
  && Boolean((window as unknown as { __TAURI_INTERNALS__?: unknown }).__TAURI_INTERNALS__);
export const moduleCount = desktopPlayer ? 10 : 8;
export const moduleNumbers = mobilePlayer ? [1, 2, 3, 4, 7, 8]
  : desktopPlayer ? [1, 2, 3, 4, 5, 6, 9, 10, 7, 8] : [1, 2, 3, 4, 5, 6, 7, 8];
export const moduleIndices = moduleNumbers.map(number => number - 1);
export const presetColumns = 8;
export const presetCount = presetColumns * 2;

/** Módulos de timbre (SF2) pelo número da tela: 1–6 e, no desktop, também 9 e 10. */
export function isTimbreModuleNumber(moduleNumber: number): boolean {
  return (moduleNumber >= 1 && moduleNumber <= 6) || (desktopPlayer && (moduleNumber === 9 || moduleNumber === 10));
}

/** Módulos com Tuner, Low Cut, Pedal Noise, Felt e Re-Pedaling: 1–4 no app; todos os de timbre no desktop. */
export function hasNoiseControls(moduleNumber: number): boolean {
  return desktopPlayer ? isTimbreModuleNumber(moduleNumber) : moduleNumber >= 1 && moduleNumber <= 4;
}
