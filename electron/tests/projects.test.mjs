import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rename, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';

test('SDK checkout/refresh binds token and revision; recent relocation/removal leaves project files intact', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-projects-')), app = new Application({ native: new NativeRuntime(), storageRoot });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize(); await call('studio.new'); await call('artwork.addPath', { pathD: 'M0 0 L10 0 L10 5 Z' });
    const before = structuredClone(app.workspace.current().raw.scene), checkout = await call('studio.checkout'), root = app.workspace.current().root;
    assert.equal((await call('studio.check')).state, 'unchanged');
    const path = join(root, 'workspace', 'scene.json'), external = JSON.parse(await readFile(path)); external.objects[0].transform[4] += 7;
    await writeFile(path, JSON.stringify(external)); assert.equal((await call('studio.check')).state, 'changed');
    await call('studio.refresh', { workspaceBaseToken: checkout.workspaceBaseToken }); assert.equal(app.workspace.current().raw.scene.objects[0].transform[4], before.objects[0].transform[4] + 7);
    await call('studio.undo'); assert.deepEqual(app.workspace.current().raw.scene, before); await call('studio.redo');
    await call('studio.rename', { title: '外部工作区验收' });
    await assert.rejects(call('studio.refresh', { workspaceBaseToken: checkout.workspaceBaseToken }), { code: 'conflict' });
    await call('studio.save'); await call('studio.close', { confirmed: true });
    const moved = root + '-moved'; await rename(root, moved);
    assert.equal((await call('app.bootstrap')).recent.find(r => r.root === root).missing, true);
    await assert.rejects(call('studio.relocate', { root, hostPath: join(storageRoot, 'invalid') }));
    assert.ok(app.workspace.recent.some(r => r.root === root));
    const restored = await call('studio.relocate', { root, hostPath: moved }); assert.equal(restored.title, '外部工作区验收');
    assert.equal(app.workspace.recent.some(r => r.root === root), false);
    const savedHead = await readFile(join(moved, 'HEAD'));
    await assert.rejects(call('studio.removeRecent', { root: moved }), { code: 'invalid_arguments' });
    await call('studio.removeRecent', { root: moved, confirmed: true }); assert.equal(app.workspace.recent.length, 0);
    assert.deepEqual(await readFile(join(moved, 'HEAD')), savedHead);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
