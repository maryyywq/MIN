import en from './translations/en';
import ru from './translations/ru';

export const translations = { en, ru };
export type Language = keyof typeof translations;
export type TranslationKeys = typeof en;