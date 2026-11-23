import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { assertObjectScope } from '../services/workspace/authority.mjs';

test('batch SDK transactions preserve complete history, frozen multiselection and surface bindings', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-batch-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  const call = (method, args = {}) => { const c = app.workspace.current(); return app.request(method, { workspaceId: c.id, epoch: c.epoch, expectedRevision: c.raw.revision, ...args }); };
  try {
    await app.initialize(); await app.workspace.newProject();
    const one = (await call('artwork.addPath', { pathD: 'M0 0 L10 0 L10 5 Z' })).sceneObjectId;
    const two = (await call('artwork.addPath', { pathD: 'M0 0 L8 0 L8 4 Z', transform: [1, 0, 0, 1, 20, 25] })).sceneObjectId;
    await call('studio.select', { objectIds: [one, two] });
    const c = app.workspace.current(), initial = structuredClone(c.raw.scene), rev = c.raw.revision;
    const scope = { selection: structuredClone(c.selection), view: structuredClone(c.view) };
    assert.doesNotThrow(() => assertObjectScope(c, scope, one)); assert.doesNotThrow(() => assertObjectScope(c, scope, two));
    assert.throws(() => assertObjectScope(c, scope, 'outside'), { code: 'permission_denied' });
    await call('artwork.batch', { action: 'translate', ids: [one, two], dxMm: 5, dyMm: 9 });
    assert.equal(c.raw.revision, rev + 1);
    assert.deepEqual(c.raw.scene.objects.map(o => o.transform.slice(4)), [[5, 9], [25, 34]]);
    await call('studio.undo'); assert.deepEqual(c.raw.scene, initial); await call('studio.redo');
    await assert.rejects(call('artwork.batch', { action: 'translate', ids: [one, two], dxMm: 1, dyMm: 1, expectedRevision: rev }), { code: 'conflict' });
    const moved = structuredClone(c.raw.scene);
    await call('artwork.batch', { action: 'duplicate', ids: [one, two] });
    assert.equal(c.raw.scene.objects.length, 4); assert.equal(c.selection.objectIds.length, 2);
    await call('studio.undo'); assert.deepEqual(c.raw.scene, moved);
    await assert.rejects(call('artwork.batch', { action: 'transforms', ids: [one, two], transforms: [{ id: two, transform: [1,0,0,1,0,0] }] }), { code: 'invalid_arguments' });
    await call('artwork.batch', { action: 'delete', ids: [one, two], confirmed: true });
    assert.equal(c.raw.scene.objects.length, 0); await call('studio.undo'); assert.deepEqual(c.raw.scene, moved);
    await call('studio.openExample', { id: 'lidded-storage-box' });
    const box = app.workspace.current(), front = box.raw.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
    await call('studio.view', { mode: 'surface', nodeId: front.id });
    const text = (await call('artwork.text', { text: '批量文字' })).sceneObjectId;
    const before = structuredClone(box.raw.scene);
    await call('artwork.batch', { action: 'duplicate', ids: [text] });
    const copy = box.selection.objectId;
    assert.ok(box.raw.scene.space3d.surfaceBindings.some(b => b.nodeId === front.id && b.objectIds.includes(text) && b.objectIds.includes(copy)));
    await call('artwork.batch', { action: 'delete', ids: [text, copy], confirmed: true });
    assert.equal((box.raw.scene.space3d.surfaceBindings || []).some(b => b.objectIds.includes(text) || b.objectIds.includes(copy)), false);
    await call('studio.undo'); await call('studio.undo'); assert.deepEqual(box.raw.scene, before);
    const outside = box.raw.scene.objects.find(o => o.id !== text);
    await assert.rejects(call('artwork.batch', { action: 'translate', ids: [outside.id], dxMm: 1, dyMm: 1 }), { code: 'permission_denied' });
  } finally { if (app.workspace) await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
