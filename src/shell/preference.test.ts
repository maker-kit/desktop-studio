import { describe, expect, it } from 'vitest';
import {
  DEFAULT_THEME,
  LANGUAGE_KEY,
  THEME_KEY,
  loadPreference,
  resolveLanguage,
  resolveTheme,
  saveLanguage,
  saveTheme,
  type PreferenceStorage,
} from './preference';

function memoryStorage(initial: Record<string, string> = {}): PreferenceStorage & { values: Record<string, string> } {
  const values = { ...initial };
  return {
    values,
    getItem: (key) => (key in values ? values[key] : null),
    setItem: (key, value) => { values[key] = value; },
  };
}

describe('language resolution', () => {
  it('prefers a supported stored language', () => {
    expect(resolveLanguage('zh', 'en-US')).toBe('zh');
    expect(resolveLanguage('en', 'zh-CN')).toBe('en');
  });

  it('follows the system language when unset', () => {
    expect(resolveLanguage(null, 'zh-CN')).toBe('zh');
    expect(resolveLanguage(undefined, 'zh-Hant-TW')).toBe('zh');
    expect(resolveLanguage(null, 'en-GB')).toBe('en');
  });

  it('falls back to en for unsupported or unknown languages', () => {
    expect(resolveLanguage(null, 'fr-FR')).toBe('en');
    expect(resolveLanguage('de', 'de-DE')).toBe('en');
    expect(resolveLanguage(null, null)).toBe('en');
  });
});

describe('theme resolution', () => {
  it('resolves auto against the system preference', () => {
    expect(resolveTheme('auto', true)).toBe('dark');
    expect(resolveTheme('auto', false)).toBe('light');
  });

  it('keeps explicit choices regardless of the system', () => {
    expect(resolveTheme('light', true)).toBe('light');
    expect(resolveTheme('dark', false)).toBe('dark');
  });
});

describe('preference persistence', () => {
  it('defaults to system language and auto theme', () => {
    const preference = loadPreference(memoryStorage(), 'zh-CN');
    expect(preference).toEqual({ lang: 'zh', theme: DEFAULT_THEME });
  });

  it('reads stored values', () => {
    const storage = memoryStorage({ [LANGUAGE_KEY]: 'en', [THEME_KEY]: 'light' });
    expect(loadPreference(storage, 'zh-CN')).toEqual({ lang: 'en', theme: 'light' });
  });

  it('ignores invalid stored values', () => {
    const storage = memoryStorage({ [LANGUAGE_KEY]: 'de', [THEME_KEY]: 'sepia' });
    expect(loadPreference(storage, 'zh-CN')).toEqual({ lang: 'zh', theme: 'auto' });
  });

  it('writes valid values and ignores invalid ones', () => {
    const storage = memoryStorage();
    saveLanguage('zh', storage);
    saveTheme('dark', storage);
    expect(storage.values).toEqual({ [LANGUAGE_KEY]: 'zh', [THEME_KEY]: 'dark' });

    saveLanguage('de', storage);
    saveTheme('sepia' as 'dark', storage);
    expect(storage.values).toEqual({ [LANGUAGE_KEY]: 'zh', [THEME_KEY]: 'dark' });
  });

  it('survives a storage that throws', () => {
    const storage: PreferenceStorage = {
      getItem: () => { throw new Error('denied'); },
      setItem: () => { throw new Error('denied'); },
    };
    expect(() => loadPreference(storage, 'en')).not.toThrow();
    expect(() => saveLanguage('en', storage)).not.toThrow();
    expect(() => saveTheme('auto', storage)).not.toThrow();
  });
});
