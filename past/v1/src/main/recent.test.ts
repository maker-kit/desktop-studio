import { mkdtempSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { describe, expect, it } from 'vitest';
import { addRecent, listRecent, RECENT_LIMIT, removeRecent } from './recent';

describe('recent projects (R12)', () => {
  it('keeps most recent first, de-duplicates, caps the list and reports missing files', async () => {
    const dir = mkdtempSync(join(tmpdir(), 'cavo-recent-'));
    const file = join(dir, 'recent.json');
    const a = join(dir, 'a.cavo');
    const b = join(dir, 'b.cavo');
    writeFileSync(a, 'x');
    await addRecent(file, a, new Date('2026-01-01T00:00:00Z'));
    await addRecent(file, b, new Date('2026-01-02T00:00:00Z'));
    await addRecent(file, a, new Date('2026-01-03T00:00:00Z'));

    const list = await listRecent(file);
    expect(list.map((entry) => [entry.name, entry.exists])).toEqual([['a.cavo', true], ['b.cavo', false]]);
    expect(list[0].openedAt).toBe('2026-01-03T00:00:00.000Z');

    await removeRecent(file, b);
    expect((await listRecent(file)).map((entry) => entry.name)).toEqual(['a.cavo']);

    for (let index = 0; index < RECENT_LIMIT + 3; index += 1) await addRecent(file, join(dir, `p${index}.cavo`));
    expect(await listRecent(file)).toHaveLength(RECENT_LIMIT);
  });

  it('treats a missing or corrupt file as an empty list', async () => {
    const dir = mkdtempSync(join(tmpdir(), 'cavo-recent-'));
    expect(await listRecent(join(dir, 'none.json'))).toEqual([]);
    writeFileSync(join(dir, 'bad.json'), '{not json');
    expect(await listRecent(join(dir, 'bad.json'))).toEqual([]);
  });
});
