import be from './translations/be';
import en from './translations/en';
import fr from './translations/fr';
import kk from './translations/kz';
import ru from './translations/ru';

/** Every language must provide the same keys as English: a missing one is a compile error. */
export type Translation = typeof en;

/** Dotted path to a string, such as "chat.save". */
export type TranslationKey = {
  [S in keyof Translation]: Translation[S] extends string ? S : `${S}.${keyof Translation[S] & string}`
}[keyof Translation];

export const languages = {
  en: { label: 'English', locale: 'en-GB', translation: en },
  ru: { label: 'Русский', locale: 'ru-RU', translation: ru },
  be: { label: 'Беларуская', locale: 'be-BY', translation: be },
  kk: { label: 'Қазақша', locale: 'kk-KZ', translation: kk },
  fr: { label: 'Français', locale: 'fr-FR', translation: fr },
};

export type Language = keyof typeof languages;
