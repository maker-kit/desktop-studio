import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';

test('real image properties, read-only trace, explicit addition, history and SDK borders', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-artwork-')), app = new Application({ native: new NativeRuntime(), storageRoot });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize(); await call('studio.new');
    const imported = await call('artwork.image', { hostPath: fileURLToPath(new URL('../../example/proj/open-tray/thumbnails/cover.png', import.meta.url)), widthMm: 60, heightMm: 40 });
    const c = app.workspace.current(), id = imported.sceneObjectId;
    const adjusted = { ...c.raw.scene.objects.find(o => o.id === id).adjustments, grayscale: true, gamma: 1.2 };
    await call('artwork.properties', { id, adjustments: adjusted });
    const before = structuredClone(c.raw.scene), preview = await call('artwork.trace', { id });
    assert.equal(preview.state, 'preview'); assert.deepEqual(c.raw.scene, before);
    await call('artwork.traceApply', { id: preview.id });
    assert.equal(c.raw.scene.objects.find(o => o.id === id).output, false);
    assert.ok(c.raw.scene.objects.some(o => o.id === preview.id && o.kind === 'path'));
    await assert.rejects(call('artwork.traceApply', { id: preview.id }), { code: 'conflict' });
    await call('studio.undo'); assert.deepEqual(c.raw.scene, before);
    await call('studio.redo');
    const pattern = await call('artwork.pattern', { key: 'star' });
    await call('artwork.border', { id: pattern.sceneObjectId, border: { style: { kind: 'double', spacingMm: 1.5 }, paddingMm: 3, output: false } });
    assert.match(c.raw.scene.objects.find(o => o.id === pattern.sceneObjectId).border.pathD, /^M/);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
