export type ThemeChoice = 'light' | 'dark' | 'auto';

export interface Preference {
  lang: string;
  theme: ThemeChoice;
}

export interface PreferenceStorage {
  getItem(key: string): string | null;
  setItem(key: string, value: string): void;
}

export const LANGUAGES = [
  { value: 'en', label: 'English' },
  { value: 'zh', label: '中文' },
] as const;

export const LANGUAGE_KEY = 'cavo.lang';
export const THEME_KEY = 'cavo.theme';
export const RECENT_APPS_KEY = 'cavo.recentApps';
export const DEFAULT_LANGUAGE = 'en';
export const DEFAULT_THEME: ThemeChoice = 'auto';

const LANGUAGE_VALUES = LANGUAGES.map((language) => language.value) as readonly string[];
const THEME_VALUES: ThemeChoice[] = ['light', 'dark', 'auto'];

function defaultStorage(): PreferenceStorage | null {
  try {
    return typeof localStorage === 'undefined' ? null : localStorage;
  } catch {
    return null;
  }
}

export function isSupportedLanguage(value: string | null | undefined): value is string {
  return typeof value === 'string' && LANGUAGE_VALUES.includes(value);
}

export function isThemeChoice(value: string | null | undefined): value is ThemeChoice {
  return typeof value === 'string' && (THEME_VALUES as string[]).includes(value);
}

export function resolveLanguage(stored: string | null | undefined, systemLanguage: string | null | undefined): string {
  if (isSupportedLanguage(stored)) return stored;
  const normalized = (systemLanguage ?? '').toLowerCase();
  if (normalized.startsWith('zh')) return 'zh';
  if (normalized.startsWith('en')) return 'en';
  return DEFAULT_LANGUAGE;
}

export function resolveTheme(choice: ThemeChoice, systemDark: boolean): 'light' | 'dark' {
  if (choice === 'auto') return systemDark ? 'dark' : 'light';
  return choice;
}

function readItem(storage: PreferenceStorage | null, key: string): string | null {
  try {
    return storage?.getItem(key) ?? null;
  } catch {
    return null;
  }
}

export function loadPreference(
  storage: PreferenceStorage | null = defaultStorage(),
  systemLanguage: string | null = typeof navigator === 'undefined' ? null : navigator.language,
): Preference {
  const storedLanguage = readItem(storage, LANGUAGE_KEY);
  const storedTheme = readItem(storage, THEME_KEY);
  return {
    lang: resolveLanguage(storedLanguage, systemLanguage),
    theme: isThemeChoice(storedTheme) ? storedTheme : DEFAULT_THEME,
  };
}

export function saveLanguage(language: string, storage: PreferenceStorage | null = defaultStorage()): void {
  if (!isSupportedLanguage(language)) return;
  try {
    storage?.setItem(LANGUAGE_KEY, language);
  } catch {
    // Persisting is best-effort.
  }
}

export function saveTheme(theme: ThemeChoice, storage: PreferenceStorage | null = defaultStorage()): void {
  if (!isThemeChoice(theme)) return;
  try {
    storage?.setItem(THEME_KEY, theme);
  } catch {
    // Persisting is best-effort.
  }
}

/** 应用中心“最近使用”（R11）：本机偏好，只存工具 key。 */
export function loadRecentApps(storage: PreferenceStorage | null = defaultStorage()): string[] {
  try {
    const raw = storage?.getItem(RECENT_APPS_KEY);
    const parsed: unknown = raw ? JSON.parse(raw) : [];
    return Array.isArray(parsed) ? parsed.filter((item): item is string => typeof item === 'string') : [];
  } catch {
    return [];
  }
}

export function saveRecentApps(keys: string[], storage: PreferenceStorage | null = defaultStorage()): void {
  try {
    storage?.setItem(RECENT_APPS_KEY, JSON.stringify(keys));
  } catch {
    // storage unavailable: keep in memory only
  }
}
