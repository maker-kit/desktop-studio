import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { cloudConfig, cloudFixture, FixedDeviceTransport } from './helpers/cloud.mjs';

async function fixture(action) {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-device-')), cloud = cloudFixture(), transport = new FixedDeviceTransport();
  const app = new Application({ native: new NativeRuntime(), storageRoot, fetchImpl: cloud.fetchImpl, deviceTransport: transport });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize(); transport.session = app.connections.device;
    await call('account.configure', cloudConfig); await call('account.login', cloud.credentials); await call('account.devices');
    await call('studio.openExample', { id: 'lidded-storage-box' }); await call('cam.generate', { target: 'layout' });
    await call('device.connect', { deviceId: 'simulated-1' }); await new Promise(resolve => setTimeout(resolve, 0));
    await action({ app, call, transport, device: app.connections.device, cloud });
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
}

test('real SDK job → upload → authority download/load/home → explicit once-only start and terminal', () => fixture(async ({ app, call, transport: t, device: d }) => {
  const prepared = await call('device.prepare'); assert.equal(prepared.preparation.stage, 'awaiting_acceptance');
  assert.equal(app.workspace.workflowLocked, true);
  await assert.rejects(call('studio.new'), { code: 'conflict' });
  await assert.rejects(call('artwork.addPath', { pathD: 'M0 0 L1 1' }), { code: 'conflict' });
  await assert.rejects(call('device.start', { preparationId: prepared.preparation.id, jobId: 'job-1', confirmed: true }), { code: 'conflict' });
  t.ackLast({ accepted: 'download', job_id: 'job-1' }); assert.equal(d.owner.stage, 'awaiting_downloaded');
  assert.equal(t.sent.filter(r => r.method === 'device.job.load').length, 0);
  t.job('downloaded', 'job-1'); assert.equal(t.sent.at(-1).method, 'device.job.load');
  t.ackLast({ accepted: 'load' }); assert.equal(d.owner.stage, 'awaiting_loaded');
  t.job('loaded'); assert.equal(t.sent.at(-1).method, 'device.device.home');
  t.ackLast({ accepted: 'home' }); assert.equal(d.canStart(), false);
  const oldSeq = d.positionSeq;
  d.receive({ type: 'event', method: 'device.jog.position', params: { runtime_id: t.runtime, device_seq: oldSeq, homing: 'homed' } });
  assert.equal(d.canStart(), false); t.position('homed'); assert.equal(d.canStart(), true);
  const confirmation = { preparationId: d.owner.id, jobId: 'job-1', confirmed: true };
  await call('device.start', confirmation); assert.equal(d.owner.stage, 'awaiting_running');
  t.ackLast({ accepted: 'start' }); assert.equal(d.owner.stage, 'awaiting_running');
  await assert.rejects(call('device.start', confirmation), { code: 'conflict' });
  assert.equal(t.sent.filter(r => r.method === 'device.job.start').length, 1);
  t.job('running', 'job-1', { progress: { mode: 'determinate', percent: 23 } });
  assert.equal(d.owner.stage, 'running'); assert.equal(d.job.progress.percent, 23);
  await call('device.stop'); t.ackLast({ accepted: 'cancel' }); assert.equal(d.owner.stage, 'awaiting_cancelled');
  assert.equal(app.workspace.workflowLocked, true);
  t.job('cancelled'); assert.equal(d.owner.stage, 'cancelled'); assert.equal(app.workspace.workflowLocked, false);
  assert.equal(t.sent.filter(r => r.method === 'device.job.cancel').length, 1);
}));

test('physical device, retired runtimes, ACK-only timeout and recovery never replay side effects', () => fixture(async ({ app, call, transport: t, device: d }) => {
  t.simulated = false; t.job('empty'); await assert.rejects(call('device.prepare'), { code: 'permission_denied' });
  t.simulated = true; t.job('empty'); await call('device.prepare'); t.ackLast({ accepted: 'download', job_id: 'job-test' });
  const requestCount = t.sent.length; d.owner.deadline = Date.now() - 1; d.tick();
  assert.equal(d.owner.stage, 'unknown'); assert.equal(app.workspace.workflowLocked, true);
  await call('device.sync'); await new Promise(resolve => setTimeout(resolve, 0));
  assert.equal(t.sent.slice(requestCount).filter(r => r.method !== 'device.device.get_status').length, 0);
  await assert.rejects(call('device.connect', { deviceId: 'simulated-1' }), { code: 'conflict' });
  t.job('finished', 'job-test'); assert.equal(d.owner.terminal, true); assert.equal(app.workspace.workflowLocked, false);
  await call('device.prepare'); t.ackLast({ accepted: 'download', job_id: 'job-new' });
  const previous = t.runtime; t.runtime = 'runtime-test-2'; t.job('loaded', 'job-new');
  assert.equal(d.owner.stage, 'unknown'); assert.equal(d.retired.has(previous), true);
  const accepted = d.job;
  d.receive({ type: 'event', method: 'device.job.state', params: { runtime_id: previous, device_seq: 99999, phase: 'finished', job_id: 'job-new', simulated: true } });
  assert.deepEqual(d.job, accepted); assert.equal(app.workspace.workflowLocked, true);
  assert.equal(t.sent.filter(r => r.method === 'device.job.start').length, 0);
}));

test('only an unstarted simulated preparation on a changed runtime can be explicitly abandoned', () => fixture(async ({ app, call, transport: t, device: d }) => {
  await call('device.prepare'); t.ackLast({ accepted: 'download', job_id: 'old-preparation' });
  t.runtime = 'runtime-new-attempt'; t.job('empty', ''); t.position('unhomed');
  assert.equal(d.canAbandon(), true);
  const confirmation = () => ({ confirmed: true, preparationId: d.owner.id, runtimeId: d.runtime, jobSequence: d.jobSeq, positionSequence: d.positionSeq });
  const stale = confirmation(); t.position('unhomed');
  await assert.rejects(call('device.abandon', stale), { code: 'conflict' });
  t.simulated = false; t.job('empty', ''); assert.equal(d.canAbandon(), false);
  await assert.rejects(call('device.abandon', confirmation()), { code: 'conflict' });
  t.simulated = true; t.job('empty', ''); d.owner.startSent = true; assert.equal(d.canAbandon(), false); d.owner.startSent = false;
  const sent = t.sent.length; await call('device.abandon', confirmation());
  assert.equal(d.owner.stage, 'abandoned'); assert.notEqual(d.owner.terminal, true); assert.equal(app.workspace.workflowLocked, false);
  assert.equal(t.sent.length, sent); // Local release never sends cancellation or a new download.
  await call('device.prepare'); assert.equal(d.owner.runtime, t.runtime);
  assert.equal(t.sent.filter(r => r.method === 'device.job.start').length, 0);
}));
