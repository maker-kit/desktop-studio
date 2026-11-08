import { describe, expect, it } from 'vitest';
import { applyThemeTo, getResolvedTheme, getThemeChoice, initTheme, onThemeChange, setThemeChoice } from './theme';

function installDom(systemDark: boolean) {
  const dataset: Record<string, string> = {};
  let handler: ((event: { matches: boolean }) => void) | null = null;
  const media = {
    matches: systemDark,
    addEventListener: (_type: string, listener: (event: { matches: boolean }) => void) => { handler = listener; },
  };
  Object.defineProperty(globalThis, 'document', {
    value: { documentElement: { dataset } },
    configurable: true,
    writable: true,
  });
  Object.defineProperty(globalThis, 'window', {
    value: { matchMedia: () => media },
    configurable: true,
    writable: true,
  });
  return {
    dataset,
    setSystemDark(value: boolean) { media.matches = value; handler?.({ matches: value }); },
  };
}

describe('applyThemeTo', () => {
  it('writes the resolved theme to data-theme', () => {
    const root = { dataset: {} as Record<string, string> };
    expect(applyThemeTo(root, 'auto', true)).toBe('dark');
    expect(root.dataset.theme).toBe('dark');
    expect(applyThemeTo(root, 'auto', false)).toBe('light');
    expect(root.dataset.theme).toBe('light');
    expect(applyThemeTo(root, 'light', true)).toBe('light');
    expect(root.dataset.theme).toBe('light');
  });
});

describe('theme controller', () => {
  it('defaults to auto and follows the system scheme', () => {
    const dom = installDom(false);
    initTheme();
    expect(getThemeChoice()).toBe('auto');
    expect(getResolvedTheme()).toBe('light');
    expect(dom.dataset.theme).toBe('light');

    dom.setSystemDark(true);
    expect(getResolvedTheme()).toBe('dark');
    expect(dom.dataset.theme).toBe('dark');
  });

  it('stops following the system when a fixed theme is chosen', () => {
    const dom = installDom(false);
    initTheme();
    setThemeChoice('light');
    expect(dom.dataset.theme).toBe('light');

    dom.setSystemDark(true);
    expect(dom.dataset.theme).toBe('light');

    setThemeChoice('dark');
    expect(dom.dataset.theme).toBe('dark');
    dom.setSystemDark(false);
    expect(dom.dataset.theme).toBe('dark');
  });

  it('notifies subscribers on theme changes', () => {
    installDom(false);
    initTheme();
    const seen: string[] = [];
    const off = onThemeChange((theme) => seen.push(theme));
    setThemeChoice('dark');
    expect(seen).toContain('dark');
    off();
    setThemeChoice('light');
    expect(seen).not.toContain('light');
  });
});
