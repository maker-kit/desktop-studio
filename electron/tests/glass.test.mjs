import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { Application } from '../services/application.mjs';
import { pointPreview } from '../renderer/cbor.mjs';

test('real glass setup, SDK point stream, invalid volume, undo and stale preview', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-glass-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize(); await call('studio.openExample', { id: 'glass-engraving' });
    const plan = await call('cam.generate', { target: 'glass' });
    assert.equal(plan.jobAvailable, false); assert.equal(plan.plan.pointCount, 420);
    const stream = await call('cam.preview', { artifactId: plan.id });
    const preview = pointPreview(stream, plan.plan);
    assert.equal(preview.positions.length, 1260);
    assert.throws(() => pointPreview(stream, { ...plan.plan, sourceRevision: 999 }), /不一致/);
    assert.throws(() => pointPreview(stream.subarray(0, stream.length - 1), plan.plan), /完整/);
    const original = structuredClone(app.workspace.current().raw.scene);
    const bounds = { min: [-40, -30, 0], max: [40, 30, 90] };
    await call('glass.setup', { nodeId: 'mountain-instance', materialBoundsMm: bounds, marginMm: 2 });
    await assert.rejects(call('cam.preview'), { code: 'conflict' });
    assert.deepEqual(app.workspace.current().raw.scene.space3d.pointEngravingSetups[0].materialBoundsMm, bounds);
    await call('studio.undo'); assert.deepEqual(app.workspace.current().raw.scene, original);
    await call('studio.redo');
    const next = await call('cam.generate', { kind: 'glass_points' });
    assert.deepEqual(next.plan.materialBoundsMm, bounds); assert.equal(next.plan.marginMm, 2);
    const node = app.workspace.current().raw.scene.space3d.nodes[0], transform = [...node.localTransform]; transform[12] = 200;
    await call('model.transform', { id: node.id, localTransform: transform });
    await assert.rejects(call('cam.generate', { target: 'glass' }), /outside/);
    assert.equal(app.workspace.current().cam.state, 'error');
    await call('studio.undo');
    const recovered = await call('cam.generate', { target: 'glass' });
    assert.equal(recovered.state, 'ready');
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
