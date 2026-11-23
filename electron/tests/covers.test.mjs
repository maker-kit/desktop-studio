import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, mkdir, writeFile, symlink, rm } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { coverData } from '../services/workspace/covers.mjs';

test('project covers are bounded images confined to the authorized root', async () => {
  const base = await mkdtemp(join(tmpdir(), 'cavo-covers-')), root = join(base, 'project');
  try {
    await mkdir(join(root, 'thumbnails'), { recursive: true });
    const image = Buffer.from([137, 80, 78, 71]);
    await writeFile(join(root, 'thumbnails/cover.png'), image);
    assert.equal(await coverData(root), 'data:image/png;base64,' + image.toString('base64'));
    await writeFile(join(base, 'private.png'), image);
    await symlink(join(base, 'private.png'), join(root, 'linked.png'));
    assert.equal(await coverData(root, '../private.png'), null);
    assert.equal(await coverData(root, 'linked.png'), null);
    await writeFile(join(root, 'notes.txt'), 'not a cover');
    assert.equal(await coverData(root, 'notes.txt'), null);
    await writeFile(join(root, 'large.png'), Buffer.alloc(2 * 1024 * 1024 + 1));
    assert.equal(await coverData(root, 'large.png'), null);
    assert.equal(await coverData(root, 'missing.png'), null);
  } finally { await rm(base, { recursive: true, force: true }); }
});
