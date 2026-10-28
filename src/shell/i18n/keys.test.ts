import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { describe, expect, it } from 'vitest';
import en from './en.json';
import zh from './zh.json';

type Bundle = Record<string, unknown>;

const SRC = resolve(process.cwd(), 'src');

function flatten(bundle: Bundle, prefix = ''): Map<string, string> {
  const entries = new Map<string, string>();
  for (const [key, value] of Object.entries(bundle)) {
    const path = prefix ? `${prefix}.${key}` : key;
    if (value && typeof value === 'object') {
      for (const [nestedKey, nestedValue] of flatten(value as Bundle, path)) entries.set(nestedKey, nestedValue);
    } else {
      entries.set(path, String(value));
    }
  }
  return entries;
}

function sourceFiles(dir: string): string[] {
  return readdirSync(dir).flatMap((entry) => {
    const path = join(dir, entry);
    if (statSync(path).isDirectory()) return sourceFiles(path);
    return (path.endsWith('.ts') || path.endsWith('.tsx')) && !path.endsWith('.test.ts') && !path.endsWith('.test.tsx') ? [path] : [];
  });
}

function usedKeys(): string[] {
  const keys = new Set<string>();
  for (const file of sourceFiles(SRC)) {
    const source = readFileSync(file, 'utf8');
    for (const match of source.matchAll(/data-i18n(?:-title|-aria)?="([^"]+)"/g)) keys.add(match[1]);
    for (const match of source.matchAll(/\bt\(\s*'([^']+)'/g)) keys.add(match[1]);
  }
  return [...keys].sort();
}

describe('translation resources', () => {
  const enKeys = flatten(en as Bundle);
  const zhKeys = flatten(zh as Bundle);

  it('en and zh define exactly the same keys', () => {
    expect([...zhKeys.keys()].sort()).toEqual([...enKeys.keys()].sort());
  });

  it('every key used in the UI exists in both bundles', () => {
    const keys = usedKeys();
    expect(keys.length).toBeGreaterThan(50);
    const missingEn = keys.filter((key) => !enKeys.has(key));
    const missingZh = keys.filter((key) => !zhKeys.has(key));
    expect({ missingEn, missingZh }).toEqual({ missingEn: [], missingZh: [] });
  });

  it('no bundle value is empty', () => {
    const empty = [...enKeys.entries(), ...zhKeys.entries()].filter(([, value]) => value.trim() === '');
    expect(empty).toEqual([]);
  });
});
