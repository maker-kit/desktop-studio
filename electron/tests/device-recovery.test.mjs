import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { cloudConfig, cloudFixture, FixedDeviceTransport } from './helpers/cloud.mjs';

const idle = () => new Promise(resolve => setTimeout(resolve, 0));
async function scenario(action) {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-job-recovery-')), cloud = cloudFixture(), apps = [];
  const start = async () => {
    const t = new FixedDeviceTransport();
    const app = new Application({ native: new NativeRuntime(), storageRoot, fetchImpl: cloud.fetchImpl, secureStore: cloud.secureStore, deviceTransport: t });
    apps.push(app); await app.initialize(); t.session = app.connections.device;
    const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }),
      ...(method === 'device.prepare' && { preparationMotionConfirmed: true, deviceId: app.connections.device.deviceId,
        runtimeId: app.connections.device.runtime, planHash: s?.cam?.planHash }), ...args }); };
    return { app, call, t, d: app.connections.device };
  };
  try {
    const first = await start();
    await first.call('account.configure', { ...cloudConfig, sessionOnly: false }); await first.call('account.login', cloud.credentials); await first.call('account.devices');
    await first.call('studio.openExample', { id: 'lidded-storage-box' }); await first.call('studio.save'); await first.call('cam.generate');
    await first.call('device.connect', { deviceId: 'simulated-1' }); await idle();
    await first.call('device.prepare');
    await action({ first, start, storageRoot, cloud });
  } finally {
    for (const app of apps) if (app.workspace?.contexts.size || app.connections?.device.timer) { await app.shutdown(); app.connections.device.timer = null; }
    await rm(storageRoot, { recursive: true, force: true });
  }
}

test('restart restores only original principal/job observation and waits for dual authoritative terminal snapshots', () => scenario(async ({ first: a, start, storageRoot, cloud }) => {
  a.t.ackLast({ accepted: 'download', job_id: 'persisted-job' }); a.t.job('downloaded', 'persisted-job');
  a.t.ackLast({ accepted: 'load' }); a.t.job('loaded'); a.t.ackLast({ accepted: 'home' }); a.t.position('homed');
  await a.call('device.start', { preparationId: a.d.owner.id, jobId: 'persisted-job', confirmed: true }); a.t.job('running');
  const principal = a.app.connections.account.identity, record = await readFile(join(storageRoot, 'device-job.json'), 'utf8');
  assert.equal(JSON.parse(record).owner.startSent, true);
  assert.deepEqual(JSON.parse(record).owner.scope, a.d.public().preparation.scope);
  for (const secret of [principal.app_secret, cloud.token, cloud.credentials.password, 'file_url', 'mqtts:']) assert.equal(record.includes(secret), false);
  await a.app.shutdown(); a.d.timer = null;
  const b = await start();
  assert.equal(b.app.workspace.workflowLocked, true); assert.equal(b.d.owner.recovered, true); assert.equal(b.d.owner.stage, 'unknown');
  assert.deepEqual(b.d.public().preparation.scope, a.d.public().preparation.scope);
  await assert.rejects(b.call('studio.new'), { code: 'conflict' });
  await assert.rejects(b.call('device.recover'), { code: 'permission_denied' });
  await b.call('account.restore'); await b.call('account.devices');
  // Matching cloud user with a different App principal cannot assume this job.
  b.app.connections.account.identity = { ...principal, app_id: 'electron-wrong-principal' };
  await assert.rejects(b.call('device.recover'), { code: 'permission_denied' });
  b.app.connections.account.identity = principal;
  b.t.phase = 'running'; b.t.jobId = 'persisted-job';
  await b.call('device.recover'); await idle();
  assert.equal(b.d.owner.observationOnly, true); assert.equal(b.d.canStart(), false);
  assert.deepEqual(b.t.sent.map(r => r.method), ['device.device.get_status']);
  assert.equal(b.d.public().preparation.canStop, true);
  await b.call('device.stop'); assert.equal(b.d.owner.terminal, false);
  await assert.rejects(b.call('device.stop'), { code: 'conflict' });
  assert.equal(b.t.sent.filter(r => r.method === 'device.job.cancel').length, 1);
  b.t.job('finished', 'different-job'); assert.equal(b.app.workspace.workflowLocked, true);
  b.t.job('finished', 'persisted-job'); assert.equal(b.app.workspace.workflowLocked, false);
  assert.equal(b.d.owner.terminal, true);
  assert.deepEqual(b.t.sent.map(r => r.method), ['device.device.get_status', 'device.job.cancel']);
  assert.equal(JSON.parse(await readFile(join(storageRoot, 'device-job.json'))).owner.terminal, true);
  await b.app.shutdown(); b.d.timer = null;
  const c = await start(); assert.equal(c.app.workspace.workflowLocked, false); await c.call('studio.new');
}));

test('lost download identity and changed runtime never resume commands; invalid recovery record fails closed', () => scenario(async ({ first: a, start, storageRoot }) => {
  assert.equal(a.d.owner.jobId, undefined); await a.app.shutdown(); a.d.timer = null;
  const b = await start();
  await b.call('account.restore'); await b.call('account.devices');
  b.t.runtime = 'runtime-rebooted'; b.t.phase = 'finished'; b.t.jobId = 'unattributed-job';
  await b.call('device.recover'); await idle();
  assert.equal(b.d.owner.stage, 'unknown'); assert.equal(b.app.workspace.workflowLocked, true);
  assert.ok(b.d.retired.has('runtime-test-1'));
  assert.deepEqual(b.t.sent.map(r => r.method), ['device.device.get_status']);
  await b.app.shutdown(); b.d.timer = null;
  const c = await start(); assert.ok(c.d.retired.has('runtime-test-1'));
  await c.app.shutdown(); c.d.timer = null;
  await writeFile(join(storageRoot, 'device-job.json'), '{invalid');
  const d = await start(); assert.equal(d.app.workspace.workflowLocked, true); assert.match(d.d.public().recoveryError, /记录损坏/);
  await assert.rejects(d.call('studio.new'), { code: 'conflict' });
}));
