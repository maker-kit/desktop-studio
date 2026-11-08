import { describe, expect, it } from 'vitest';
import { APPS, filterApps, pushRecent, RECENT_APPS_LIMIT } from './appRegistry';

describe('app center registry (R11)', () => {
  it('keeps implemented tools enabled and placeholders disabled', () => {
    const enabled = APPS.filter((app) => !app.disabled).map((app) => app.key);
    expect(enabled).toEqual(['square-array', 'radial-array', 'measure', 'material-test']);
    expect(new Set(APPS.map((app) => app.key)).size).toBe(APPS.length);
  });

  it('filters by the translated name and tracks recent use', () => {
    const names: Record<string, string> = { 'apps.measure': 'Measure' };
    const found = filterApps(APPS, 'meas', (entry) => names[entry.label] ?? entry.label);
    expect(found.map((app) => app.key)).toEqual(['measure']);
    expect(filterApps(APPS, '  ', (entry) => entry.label)).toHaveLength(APPS.length);

    let recent: string[] = [];
    for (const key of ['a', 'b', 'a', 'c', 'd', 'e', 'f']) recent = pushRecent(recent, key);
    expect(recent).toEqual(['f', 'e', 'd', 'c', 'a']);
    expect(recent).toHaveLength(RECENT_APPS_LIMIT);
  });
});
