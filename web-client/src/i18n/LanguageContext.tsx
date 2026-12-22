import React, { createContext, useCallback, useContext, useEffect, useMemo, useState } from 'react';
import { languages, type Language, type TranslationKey } from './index';

export type Translate = (key: TranslationKey, params?: Record<string, string>) => string;

interface LanguageContextValue {
  language: Language;
  /** Locale for dates and times. */
  locale: string;
  setLanguage: (language: Language) => void;
  t: Translate;
}

const STORAGE_KEY = 'language';
const LanguageContext = createContext<LanguageContextValue | null>(null);

function initialLanguage(): Language {
  const candidates = [localStorage.getItem(STORAGE_KEY), navigator.language.split('-')[0]];
  return candidates.find((code): code is Language => !!code && code in languages) ?? 'en';
}

export const LanguageProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const [language, setLanguageState] = useState(initialLanguage);
  const { translation, locale } = languages[language];

  useEffect(() => { document.documentElement.lang = language; }, [language]);

  const setLanguage = useCallback((next: Language) => {
    localStorage.setItem(STORAGE_KEY, next);
    setLanguageState(next);
  }, []);

  const t = useCallback<Translate>((key, params = {}) => {
    const [section, name] = key.split('.');
    const group = translation[section as keyof typeof translation] as string | Record<string, string>;
    const text = typeof group === 'string' ? group : group[name];
    return text.replace(/\{(\w+)\}/g, (match, param: string) => params[param] ?? match);
  }, [translation]);

  const value = useMemo(() => ({ language, locale, setLanguage, t }), [language, locale, setLanguage, t]);
  return <LanguageContext.Provider value={value}>{children}</LanguageContext.Provider>;
};

export const useLanguage = () => {
  const ctx = useContext(LanguageContext);
  if (!ctx) throw new Error('useLanguage must be used within LanguageProvider');
  return ctx;
};
