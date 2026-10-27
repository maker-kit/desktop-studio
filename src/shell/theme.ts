import { loadPreference, resolveTheme, saveTheme, type ThemeChoice } from './preference';

export type ResolvedTheme = 'light' | 'dark';

interface ThemeRoot {
  dataset: Record<string, string | undefined>;
}

let choice: ThemeChoice = 'auto';
let resolved: ResolvedTheme = 'dark';
let media: MediaQueryList | null = null;
const listeners = new Set<(theme: ResolvedTheme) => void>();

function systemPrefersDark(): boolean {
  return media?.matches ?? false;
}

function onSystemChange(): void {
  if (choice === 'auto') applyTheme();
}

function applyTheme(): void {
  resolved = applyThemeTo(document.documentElement, choice, systemPrefersDark());
  for (const listener of listeners) listener(resolved);
}

export function applyThemeTo(root: ThemeRoot, next: ThemeChoice, systemDark: boolean): ResolvedTheme {
  const theme = resolveTheme(next, systemDark);
  root.dataset.theme = theme;
  return theme;
}

export function initTheme(): void {
  choice = loadPreference().theme;
  if (typeof window !== 'undefined' && typeof window.matchMedia === 'function') {
    media = window.matchMedia('(prefers-color-scheme: dark)');
    if (typeof media.addEventListener === 'function') {
      media.addEventListener('change', onSystemChange);
    } else if (typeof (media as unknown as { addListener?: (listener: () => void) => void }).addListener === 'function') {
      (media as unknown as { addListener: (listener: () => void) => void }).addListener(onSystemChange);
    }
  }
  applyTheme();
}

export function getThemeChoice(): ThemeChoice {
  return choice;
}

export function getResolvedTheme(): ResolvedTheme {
  return resolved;
}

export function setThemeChoice(next: ThemeChoice): void {
  choice = next;
  saveTheme(next);
  applyTheme();
}

export function onThemeChange(listener: (theme: ResolvedTheme) => void): () => void {
  listeners.add(listener);
  return () => listeners.delete(listener);
}
