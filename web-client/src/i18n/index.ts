import en from './translations/en';
import ru from './translations/ru';
import be from './translations/be';
import kk from './translations/kz';
import fr from './translations/fr';

export const translations = { en, ru, be, kk, fr };
export type Language = keyof typeof translations;
export type TranslationKeys = typeof en;