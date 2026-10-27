import i18next from 'i18next';
import en from './en.json';
import zh from './zh.json';
import { LANGUAGES } from '../preference';

export { LANGUAGES };

export function initI18n(language: string): void {
  i18next.init({
    lng: language,
    fallbackLng: 'en',
    supportedLngs: ['en', 'zh'],
    load: 'languageOnly',
    resources: {
      en: { translation: en },
      zh: { translation: zh },
    },
    interpolation: { escapeValue: false },
    initImmediate: false,
  });
  if (typeof document !== 'undefined') {
    document.documentElement.lang = language;
    document.title = t('app.title');
  }
}

export function t(key: string, vars?: Record<string, unknown>): string {
  return String(i18next.t(key, vars));
}

export function currentLanguage(): string {
  return i18next.resolvedLanguage ?? i18next.language ?? 'en';
}

export async function changeLanguage(language: string): Promise<void> {
  await i18next.changeLanguage(language);
  if (typeof document !== 'undefined') {
    document.documentElement.lang = language;
    document.title = t('app.title');
    applyDom();
  }
}

export function applyDom(root: ParentNode = document): void {
  root.querySelectorAll<HTMLElement>('[data-i18n]').forEach((element) => {
    element.textContent = t(element.dataset.i18n ?? '');
  });
  root.querySelectorAll<HTMLElement>('[data-i18n-title]').forEach((element) => {
    element.title = t(element.dataset.i18nTitle ?? '');
  });
  root.querySelectorAll<HTMLElement>('[data-i18n-aria]').forEach((element) => {
    element.setAttribute('aria-label', t(element.dataset.i18nAria ?? ''));
  });
}
