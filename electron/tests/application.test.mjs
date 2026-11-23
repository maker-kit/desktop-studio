import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { toolpathPreview, cborSequence } from '../renderer/cbor.mjs';

test('real application text, assets, surface frame, CAM, archive and reopen', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-application-'));
  const application = new Application({ native: new NativeRuntime(), storageRoot });
  const call = (method, args = {}) => {
    const s = application.workspace.snapshot();
    return application.request(method, { ...(s ? { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision } : {}), ...args });
  };
  try {
    await application.initialize();
    await call('studio.openExample', { id: 'lidded-storage-box' });
    let scene = application.workspace.current().raw.scene;
    const front = scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
    assert.ok(front);
    await call('studio.view', { mode: 'surface', nodeId: front.id });
    const shaped = await call('artwork.text', { text: 'MAKE ROOM 工作室', sizeMm: 10 });
    assert.ok(shaped.sceneObjectId);
    scene = application.workspace.current().raw.scene;
    const text = scene.objects.find(o => o.id === shaped.sceneObjectId);
    assert.match(text.outlineD, /^M/);
    const binding = scene.space3d.surfaceBindings.find(b => b.objectIds.includes(text.id));
    assert.ok(binding);
    const after = structuredClone(scene);
    await call('studio.undo'); await call('studio.redo');
    assert.deepEqual(application.workspace.current().raw.scene, after);
    const cam = await call('cam.generate', { target: 'surface' });
    assert.equal(cam.state, 'ready'); assert.equal(cam.jobAvailable, false);
    assert.equal(cam.plan.coordinateSpace, 'surface-local');
    const surfaceBytes = await call('cam.preview', { artifactId: cam.id });
    const surfacePaths = toolpathPreview(surfaceBytes, cam.plan);
    assert.ok(surfacePaths.segments.some(s => s.motion === 'work'));
    assert.throws(() => toolpathPreview(surfaceBytes, { ...cam.plan, sourceRevision: 0 }), /冻结计划/);
    assert.throws(() => toolpathPreview(surfaceBytes.subarray(0, surfaceBytes.length - 1), cam.plan), /不完整/);
    await call('studio.view', { mode: 'layout' });
    const cut = await call('cam.generate', { target: 'layout' });
    assert.equal(cut.state, 'ready'); assert.equal(cut.jobAvailable, true);
    assert.equal(cut.plan.coordinateSpace, 'sheet-layout');
    assert.ok(application.workspace.camService.artifact(application.workspace.current()).job.length);
    const cutBytes = await call('cam.preview', { artifactId: cut.id });
    assert.ok(toolpathPreview(cutBytes, cut.plan).segments.some(s => s.operation === 'cut'));
    // A valid header without its remaining complete CBOR batches is still incomplete.
    const header = cborSequence(cutBytes).next().value;
    assert.equal(header.planHash, cut.plan.planHash);
    await call('studio.save');
    const expected = structuredClone(application.workspace.current().raw.scene);
    const destination = join(storageRoot, 'export.cavo');
    await call('studio.export', { hostPath: destination });
    const imported = await call('studio.import', { hostPath: destination });
    assert.deepEqual(imported.scene, expected);
    assert.equal(imported.dirty, false);
    await assert.rejects(call('artwork.addPath', { workspaceId: 'old-project', pathD: 'M0 0 L1 1' }), { code: 'conflict' });
    await call('studio.openExample', { id: 'desk-chair' });
    const generator = application.workspace.current().raw.scene.space3d.definitions.map(d => d.extensions?.generator).find(g => g?.params);
    const routed = await call('cam.generate', { target: 'layout', router: { toolDiameterMm: 3, stockThicknessMm: generator.params.materialThicknessMm,
      stepDownMm: 2, stockAllowanceMm: 0, insideCornerRelief: 'dogbone', tabs: { widthMm: 8, heightMm: 2, countPerOuterContour: 4 } } });
    assert.equal(routed.jobAvailable, false);
    const routerPaths = toolpathPreview(await call('cam.preview', { artifactId: routed.id }), routed.plan);
    assert.ok(routerPaths.segments.length > 0);
    assert.ok(routerPaths.segments.every(s => s.operation === 'router' && s.depthMm > 0));
  } finally { if (application.workspace) await application.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
