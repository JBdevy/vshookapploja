import { Capacitor } from '@capacitor/core';

export const mobilePlayer = Capacitor.isNativePlatform() && ['android', 'ios'].includes(Capacitor.getPlatform());
export const moduleNumbers = mobilePlayer ? [1, 2, 3, 4, 7, 8] : [1, 2, 3, 4, 5, 6, 7, 8];
export const moduleIndices = moduleNumbers.map(number => number - 1);
export const presetColumns = 8;
export const presetCount = presetColumns * 2;
