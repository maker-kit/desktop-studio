import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { modelFixture } from './helpers/model.mjs';
import { cloudConfig, cloudFixture } from './helpers/cloud.mjs';

test('explicit model modes, SDK warnings, checkpointed subtree delete and independent community model import', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-models-')), cloud = cloudFixture();
  const app = new Application({ native: new NativeRuntime(), storageRoot, fetchImpl: cloud.fetchImpl });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize(); await call('studio.new');
    const path = join(storageRoot, 'fixture.glb'), plain = modelFixture(), appearance = modelFixture({ appearance: true });
    await writeFile(path, plain); await call('model.import', { hostPath: path, mode: 'strict' });
    assert.equal(app.workspace.current().raw.scene.space3d.nodes.length, 3);
    const original = structuredClone(app.workspace.current().raw.scene), rootId = app.workspace.current().selection.nodeId;
    await call('model.delete', { id: rootId, confirmed: true }); assert.equal(app.workspace.current().raw.scene.space3d.nodes.length, 0);
    await call('studio.undo'); assert.deepEqual(app.workspace.current().raw.scene, original);
    await call('studio.redo'); await call('studio.undo');
    await writeFile(path, appearance); const revision = app.workspace.current().raw.revision;
    await assert.rejects(call('model.import', { hostPath: path, mode: 'strict' })); assert.equal(app.workspace.current().raw.revision, revision);
    await call('model.import', { hostPath: path, mode: 'geometryOnly' });
    assert.ok(app.workspace.snapshot().modelImportWarnings.some(w => w.code === 'gltf-materials-omitted'));
    await call('account.configure', cloudConfig); await call('account.login', cloud.credentials);
    const artifact = await app.connections.assets.upload(appearance, 'model/gltf-binary', { kind: 'model' });
    const cover = await readFile(new URL('../../example/proj/open-tray/thumbnails/cover.png', import.meta.url));
    const thumbnail = await app.connections.assets.upload(cover, 'image/png', { kind: 'thumbnail' });
    cloud.publications.set('model-fixture', { work_id: 'model-fixture', title: '社区模型验收', support: 'asset', artifacts: [artifact, thumbnail] });
    await call('account.logout');
    const source = app.workspace.snapshot();
    await assert.rejects(call('community.open', { id: 'model-fixture', mode: 'geometryOnly', artifactHash: 'changed' }), { code: 'conflict' });
    await assert.rejects(call('community.open', { id: 'model-fixture', mode: 'strict', artifactHash: artifact.sha256 }));
    assert.equal(app.workspace.current().id, source.id); assert.equal(app.workspace.current().raw.revision, source.revision);
    const imported = await call('community.open', { id: 'model-fixture', mode: 'geometryOnly', artifactHash: artifact.sha256 });
    assert.notEqual(imported.id, source.id); assert.equal(imported.title, '社区模型验收'); assert.equal(imported.dirty, false);
    assert.equal(imported.scene.space3d.nodes.length, 3); assert.ok(imported.modelImportWarnings.length);
    assert.equal(cloud.calls.filter(call => new URL(call.url).pathname === '/v1/files/downloads').length, 0);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
