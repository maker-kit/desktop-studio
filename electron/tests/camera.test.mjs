import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { Application } from '../services/application.mjs';
import { NativeRuntime, workspaceRoot } from '../services/native-runtime.mjs';
import { cloudConfig, cloudFixture } from './helpers/cloud.mjs';
import { CameraTransport } from './helpers/camera.mjs';

const until = async predicate => { const limit = Date.now() + 5000; while (!predicate() && Date.now() < limit) await new Promise(resolve => setTimeout(resolve, 2)); assert.ok(predicate()); };
async function fixture(action) {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-camera-')), cloud = cloudFixture();
  const bytes = await readFile(join(workspaceRoot, 'iot-kit/sdk/device-sdk/c/fixtures/camera/bed-main-v1.jpg'));
  const t = new CameraTransport(cloud, bytes), app = new Application({ native: new NativeRuntime(), storageRoot, fetchImpl: cloud.fetchImpl,
    deviceTransport: t, inspectImage: async value => { assert.deepEqual(value, bytes); return { width: 500, height: 300 }; } });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }),
      ...(method === 'device.prepare' && { preparationMotionConfirmed: true, deviceId: app.connections.device.deviceId,
        runtimeId: app.connections.device.runtime, planHash: s?.cam?.planHash }), ...args }); };
  try {
    await app.initialize(); t.session = app.connections.device;
    await call('account.configure', cloudConfig); await call('account.login', cloud.credentials); await call('account.devices'); await call('studio.new');
    await call('device.connect', { deviceId: 'simulated-1' }); await until(() => t.session.connection === 'connected');
    await call('camera.list'); await call('camera.connect', { id: 'camera-test-1' }); await until(() => app.connections.camera.haveState);
    await action({ app, call, t, cloud, bytes });
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
}

test('authoritative camera JPEG → cloud registration → integrity → SDK background, placement lock and persistence', () => fixture(async ({ app, call, t, cloud }) => {
  await call('layout.addMaterial'); const c = app.workspace.current(), revision = c.raw.revision;
  const capture = call('camera.capture'); await until(() => app.connections.camera.active?.sent);
  await new Promise(resolve => setTimeout(resolve, 5));
  assert.equal(c.raw.revision, revision); assert.equal(c.raw.scene.objects.some(o => o.extensions?.cavoPhotoContext), false);
  t.camera('uploading'); assert.equal(c.raw.revision, revision);
  t.camera('ready'); const result = await capture;
  const photo = c.raw.scene.objects.find(o => o.id === result.photoId);
  assert.equal(photo.output, false); assert.equal(photo.laser, null); assert.deepEqual(photo.transform, [1,0,0,1,0,0]);
  assert.equal(app.workspace.snapshot().layout.photo.valid, true);
  await assert.rejects(call('artwork.properties', { id: photo.id, output: true }), { code: 'permission_denied' });
  await assert.rejects(call('cam.generate'), { code: 'conflict' });
  await call('layout.lock'); assert.equal(app.workspace.snapshot().layout.locked, true);
  const plan = await call('cam.generate'); assert.equal(plan.state, 'ready');
  assert.equal(plan.plan.operations.some(op => op.sourceObjectId === photo.id), false);
  const material = c.raw.scene.objects.find(o => o.extensions?.cavoRole === 'nameplate');
  await assert.rejects(call('artwork.transform', { id: material.id, transform: [1,0,0,1,1,1] }), { code: 'conflict' });
  await assert.rejects(app.workspace.executeTool('mako__project__apply', { edits: [{ kind: 'translateObjects', ids: [material.id], dxMm: 1, dyMm: 0 }] },
    { id: c.id, epoch: c.epoch, revision: c.raw.revision, selection: { objectId: material.id }, view: c.view }, new AbortController().signal), { code: 'conflict' });
  await call('studio.save'); const root = c.root;
  await call('layout.unlock'); await call('artwork.transform', { id: material.id, transform: [1,0,0,1,2,3] });
  assert.equal(app.workspace.snapshot().layout.locked, false); await assert.rejects(call('cam.generate'), { code: 'conflict' });
  await call('studio.undo'); await call('studio.save');
  await call('studio.close', { confirmed: true }); await call('studio.open', { hostPath: root });
  assert.equal(app.workspace.snapshot().layout.photo.capture_id, result.captureId); assert.equal(app.workspace.snapshot().layout.locked, false);
  await call('layout.lock'); await call('cam.generate'); await call('device.prepare');
  t.ackLast({ accepted: 'download', job_id: 'camera-job' }); t.job('cancelled', 'camera-job');
  assert.equal(app.workspace.snapshot().layout.photo.valid, false);
  await assert.rejects(call('layout.lock'), { code: 'conflict' });
  // A repeated old calibration/placement snapshot cannot revive a pre-machining image.
  t.camera('idle'); await assert.rejects(call('layout.lock'), { code: 'conflict' });
  const previous = t.cameraRuntime; t.cameraRuntime = 'camera-runtime-2'; t.camera('idle');
  assert.equal(app.workspace.snapshot().layout.photo.valid, false);
  t.session.receive({ type: 'event', method: 'device.camera.state', params: { ...t.last, runtime_id: previous, device_seq: 99999, phase: 'ready' } }, 'camera');
  assert.equal(app.connections.camera.runtime, 'camera-runtime-2');
  assert.ok(cloud.calls.some(call => call.url.endsWith('/v1/photos/complete')));
}));

test('camera ACK does not complete capture or cancel; invalid calibration cannot enter the project', () => fixture(async ({ app, call, t }) => {
  const c = app.workspace.current(), initial = structuredClone(c.raw.scene), revision = c.raw.revision;
  const capture = call('camera.capture'), rejected = assert.rejects(capture, { code: 'cancelled' });
  await until(() => app.connections.camera.active?.sent); await call('connections.cancel');
  await until(() => app.connections.camera.active.cancelSent); assert.equal(c.busy, true);
  assert.equal(app.connections.camera.active.terminal, undefined); t.camera('cancelled'); await rejected;
  assert.equal(c.raw.revision, revision); assert.deepEqual(c.raw.scene, initial);
  const second = call('camera.capture'), invalid = assert.rejects(second, { code: 'conflict' });
  await until(() => app.connections.camera.active?.sent && app.connections.camera.active.id !== t.last.capture_id);
  const calibration = t.calibration(); calibration.valid_for.device_config_revision = 'wrong-config'; t.camera('ready', { calibration }); await invalid;
  assert.equal(c.raw.revision, revision); assert.deepEqual(c.raw.scene, initial);
}));
