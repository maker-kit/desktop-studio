import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, rm, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { createHash } from 'node:crypto';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { Application } from '../services/application.mjs';
import { NativeRuntime, workspaceRoot } from '../services/native-runtime.mjs';
import { cloudConfig, cloudFixture, FixedDeviceTransport } from './helpers/cloud.mjs';

async function fixture(action) {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-device-')), cloud = cloudFixture(), transport = new FixedDeviceTransport();
  const app = new Application({ native: new NativeRuntime(), storageRoot, fetchImpl: cloud.fetchImpl, deviceTransport: transport });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }),
      ...(method === 'device.prepare' && { preparationMotionConfirmed: true, deviceId: app.connections.device.deviceId,
        runtimeId: app.connections.device.runtime, planHash: s?.cam?.planHash }), ...args }); };
  try {
    await app.initialize(); transport.session = app.connections.device;
    await call('account.configure', cloudConfig); await call('account.login', cloud.credentials); await call('account.devices');
    await call('studio.openExample', { id: 'lidded-storage-box' }); await call('cam.generate', { target: 'layout' });
    await call('device.connect', { deviceId: 'simulated-1' }); await new Promise(resolve => setTimeout(resolve, 0));
    await action({ app, call, transport, device: app.connections.device, cloud });
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
}

test('real SDK job → upload → authority download/load/home → explicit once-only start and terminal', () => fixture(async ({ app, call, transport: t, device: d }) => {
  await assert.rejects(call('device.prepare', { preparationMotionConfirmed: false }), { code: 'permission_denied' });
  await assert.rejects(call('device.prepare', { runtimeId: 'old-runtime' }), { code: 'conflict' });
  await assert.rejects(call('device.prepare', { planHash: 'old-plan' }), { code: 'conflict' });
  assert.equal(t.sent.some(r => r.method === 'device.job.download'), false);
  const prepared = await call('device.prepare'); assert.equal(prepared.preparation.stage, 'awaiting_acceptance');
  assert.equal(app.workspace.workflowLocked, true);
  await assert.rejects(call('studio.new'), { code: 'conflict' });
  await assert.rejects(call('artwork.addPath', { pathD: 'M0 0 L1 1' }), { code: 'conflict' });
  await assert.rejects(call('device.start', { preparationId: prepared.preparation.id, jobId: 'job-1', confirmed: true }), { code: 'conflict' });
  t.ackLast({ accepted: 'download', job_id: 'job-1' }); assert.equal(d.owner.stage, 'awaiting_downloaded');
  assert.equal(t.sent.filter(r => r.method === 'device.job.load').length, 0);
  t.job('downloaded', 'job-1'); assert.equal(t.sent.at(-1).method, 'device.job.load');
  t.ackLast({ accepted: 'load' }); assert.equal(d.owner.stage, 'awaiting_loaded');
  t.job('loading'); assert.equal(d.public().job.phase, 'loading');
  assert.equal(t.sent.some(r => r.method === 'device.device.home'), false);
  assert.equal(d.canStart(), false);
  t.job('loaded'); assert.equal(t.sent.at(-1).method, 'device.device.home');
  t.position('homing'); assert.equal(d.public().position.homing, 'homing');
  assert.equal(d.canStart(), false);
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

async function runSurfaceRuntime(storageRoot, job, ...args) {
  const runtimeRoot = join(workspaceRoot, 'iot-kit/sdk/device-sdk/c'), runner = join(storageRoot, 'surface-runtime');
  const jobPath = join(storageRoot, 'surface.gcode'), run = promisify(execFile);
  await writeFile(jobPath, job);
  await run('cc', ['-std=c99', '-Wall', '-Wextra', '-Werror', '-I', join(runtimeRoot, 'include'), '-I', join(runtimeRoot, 'src'),
    new URL('./helpers/surface-runtime.c', import.meta.url).pathname,
    ...['iot_device', 'iot_gcode', 'iot_projection', 'iot_runtime'].map(name => join(runtimeRoot, 'src', `${name}.c`)), '-lm', '-o', runner]);
  return (await run(runner, [jobPath, ...args])).stdout;
}

test('front-bound SDK engraving uploads exact local-mm job and follows authoritative stop', () => fixture(async ({ app, call, transport: t, device: d, cloud }) => {
  const front = app.workspace.snapshot().scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  await call('studio.view', { mode: 'surface', nodeId: front.id });
  await call('artwork.text', { text: 'MAKE ROOM', sizeMm: 8, transform: [1, 0, 0, 1, 12, 12] });
  const cam = await call('cam.generate', { target: 'surface' });
  const artifact = app.workspace.camService.artifact(app.workspace.current());
  const binding = cam.plan.surfaceBinding;
  assert.equal(cam.jobAvailable, true); assert.equal(cam.job.coordinateSpace, 'surface-local'); assert.equal(cam.job.unit, 'mm');
  assert.equal(cam.job.surfaceBindingId, binding.id); assert.equal(binding.nodeId, front.id);
  assert.ok(cam.plan.operations.length); assert.ok(cam.plan.operations.every(op => binding.objectIds.includes(op.sourceObjectId) && ['engraveLine', 'engraveFill', 'raster'].includes(op.mode)));
  assert.equal(cam.plan.panelLayoutId, undefined); assert.equal(cam.plan.physicalMachine, false);
  assert.equal(cam.job.sha256, createHash('sha256').update(artifact.job).digest('hex'));
  assert.equal(cam.job.sizeBytes, artifact.job.length); assert.equal(cam.job.mime, 'text/x-gcode');
  assert.equal(cam.job.sdkDigestVerified, artifact.poll.jobSha256 !== undefined);
  assert.equal(cam.job.sdkDigestVerified, true); assert.equal(cam.plan.surfacePlacement.coordinateSpace, 'surface-local');
  assert.equal(cam.plan.surfacePlacement.sheetLayout.executionCoordinates, false);
  const stdout = await runSurfaceRuntime(app.storageRoot, artifact.job);
  assert.match(stdout, /exact SDK bytes loaded, homed, running, progressed, cancelled/);
  const runtimeJob = JSON.parse(stdout.split('\n')[0]).state.job;
  assert.equal(runtimeJob.phase, 'running'); assert.ok(runtimeJob.progress.percent > 0 && runtimeJob.progress.percent < 100);
  artifact.job[0] ^= 1; await assert.rejects(call('device.prepare'), { code: 'conflict' }); artifact.job[0] ^= 1;
  t.simulated = false; t.job('empty'); await assert.rejects(call('device.prepare'), { code: 'permission_denied' });
  t.simulated = true; t.job('empty'); await call('device.prepare');
  assert.deepEqual([...cloud.objects.values()], [artifact.job]);
  assert.deepEqual(d.public().preparation.scope, { target: 'surface', coordinateSpace: 'surface-local', unit: 'mm',
    profile: { id: 'cavo-virtual-c-v1', version: '1' }, surfaceBindingId: binding.id });
  t.ackLast({ accepted: 'download', job_id: 'board-job' }); assert.equal(d.owner.stage, 'awaiting_downloaded');
  t.job('downloaded', 'board-job'); t.ackLast({ accepted: 'load' }); assert.equal(d.owner.stage, 'awaiting_loaded');
  t.job('loaded'); t.ackLast({ accepted: 'home' }); assert.equal(d.canStart(), false);
  t.position('homed'); assert.equal(d.canStart(), true);
  await call('device.start', { preparationId: d.owner.id, jobId: 'board-job', confirmed: true });
  t.ackLast({ accepted: 'start' }); assert.equal(d.owner.stage, 'awaiting_running');
  t.job('running', 'board-job', { progress: { mode: 'determinate', percent: 23 } }); assert.equal(d.public().job.progress.percent, 23);
  await call('device.stop'); t.ackLast({ accepted: 'cancel' }); assert.equal(app.workspace.workflowLocked, true);
  t.job('cancelled', 'board-job', { reason: 'controlled virtual stop' });
  assert.equal(d.owner.stage, 'cancelled'); assert.equal(d.public().job.reason, 'controlled virtual stop');
  assert.equal(d.owner.message, 'controlled virtual stop'); assert.equal(app.workspace.workflowLocked, false);
  assert.equal(t.sent.filter(r => r.method === 'device.job.start').length, 1);
}));

test('SDK reader bytes must match declared job size, digest, profile and coordinate metadata', () => fixture(async ({ app, call }) => {
  const front = app.workspace.snapshot().scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  await call('studio.view', { mode: 'surface', nodeId: front.id });
  await call('artwork.text', { text: 'MAKE ROOM', sizeMm: 8, transform: [1, 0, 0, 1, 12, 12] });
  const native = app.native, invoke = native.invoke.bind(native);
  let patch, missingPlacement = false;
  native.invoke = (...args) => {
    const result = invoke(...args);
    if (args[0] === 'maker' && args[1] === 'pollTask' && result.value?.state === 'succeeded' && result.value.jobBytes && patch)
      return { ...result, value: { ...result.value, ...patch } };
    if (args[0] === 'maker' && args[1] === 'takePlan' && missingPlacement)
      return { ...result, value: { ...result.value, surfacePlacement: undefined } };
    return result;
  };
  try {
    for (patch of [{ jobBytes: 1 }, { jobSha256: '0'.repeat(64) }, { jobProfile: { id: 'physical', version: '1' } },
      { jobCoordinateSpace: 'world' }, { jobUnit: 'inch' }, { jobSha256: undefined }]) {
      await assert.rejects(call('cam.generate', { target: 'surface' }), { code: 'conflict' });
      assert.equal(app.workspace.tasks.pending.size, 0);
      await assert.rejects(call('device.prepare'), { code: 'conflict' });
    }
    patch = undefined; missingPlacement = true;
    await assert.rejects(call('cam.generate', { target: 'surface' }), { code: 'conflict' });
  } finally { native.invoke = invoke; }
}));

test('changing from sheet layout to a plate invalidates dispatch before upload or download', () => fixture(async ({ app, call, transport, cloud }) => {
  const before = app.workspace.snapshot(), front = before.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  const surface = await call('studio.view', { mode: 'surface', nodeId: front.id });
  assert.equal(surface.revision, before.revision);
  assert.equal(surface.cam.state, 'stale'); assert.equal(surface.cam.jobAvailable, false);
  await assert.rejects(call('device.prepare'), { code: 'conflict' });
  assert.equal(cloud.objects.size, 0);
  assert.equal(transport.sent.some(request => request.method === 'device.job.download'), false);
}));

test('surface authority remains frozen through preparation and the single start confirmation', () => fixture(async ({ app, call, transport: t, device: d, cloud }) => {
  const front = app.workspace.snapshot().scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  await call('studio.view', { mode: 'surface', nodeId: front.id });
  await call('artwork.text', { text: 'MY MAKER BOX', sizeMm: 8, transform: [1, 0, 0, 1, 12, 12] });
  await call('cam.generate', { target: 'surface' });
  const artifact = app.workspace.camService.artifact(app.workspace.current());
  const original = structuredClone({ plan: artifact.plan, poll: artifact.poll, jobMetadata: artifact.jobMetadata });
  for (const mutate of [
    value => { value.plan.surfacePlacement.instances[0].definitionToWorld[12] += 1; },
    value => { value.plan.surfacePlacement.sheetLayout.executionCoordinates = true; },
    value => { value.plan.operations[0].sourceObjectId = 'another-board'; },
    value => { value.jobMetadata.coordinateSpace = 'sheet-layout'; },
    value => { value.jobMetadata.profile.id = 'physical'; },
    value => { value.poll.sourceRevision += 1; }
  ]) {
    mutate(artifact);
    await assert.rejects(call('device.prepare'), { code: 'conflict' });
    assert.equal(cloud.objects.size, 0);
    Object.assign(artifact, structuredClone(original));
  }
  await call('device.prepare');
  t.ackLast({ accepted: 'download', job_id: 'frozen-front' }); t.job('downloaded', 'frozen-front');
  t.ackLast({ accepted: 'load' }); t.job('loaded'); t.ackLast({ accepted: 'home' }); t.position('homed');
  assert.equal(d.canStart(), true);
  const confirmation = { preparationId: d.owner.id, jobId: d.owner.jobId, confirmed: true };
  artifact.plan.surfacePlacement.instances[0].definitionToWorld[12] += 1;
  assert.equal(d.canStart(), false);
  await assert.rejects(call('device.start', confirmation), { code: 'conflict' });
  assert.equal(t.sent.some(request => request.method === 'device.job.start'), false);
  Object.assign(artifact, structuredClone(original));
  await call('device.start', confirmation);
  t.ackLast({ accepted: 'start' }); t.job('running', 'frozen-front', { progress: { mode: 'determinate', percent: 17 } });
  assert.equal(d.owner.stage, 'running');
  t.job('finished', 'frozen-front', { progress: { mode: 'determinate', percent: 100 } });
  assert.equal(d.owner.stage, 'finished'); assert.equal(d.owner.terminal, true);
  assert.equal(app.workspace.workflowLocked, false); assert.equal(d.job.progress.percent, 100);
  assert.equal(t.sent.filter(request => request.method === 'device.job.start').length, 1);
}));

test('authority changes while OSS upload is pending never reach device download', () => fixture(async ({ app, call, transport, cloud }) => {
  const front = app.workspace.snapshot().scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  await call('studio.view', { mode: 'surface', nodeId: front.id });
  await call('artwork.text', { text: 'MY MAKER BOX', sizeMm: 8, transform: [1, 0, 0, 1, 12, 12] });
  await call('cam.generate', { target: 'surface' });
  const artifact = app.workspace.camService.artifact(app.workspace.current());
  const assets = app.connections.assets, upload = assets.upload.bind(assets);
  assets.upload = async (...args) => {
    const result = await upload(...args);
    artifact.plan.surfacePlacement.origin.uvMm[0] = 1;
    return result;
  };
  await assert.rejects(call('device.prepare'), { code: 'conflict' });
  assert.equal(cloud.objects.size, 1);
  assert.equal(transport.sent.some(request => request.method === 'device.job.download'), false);
  assert.equal(app.connections.device.owner.stage, 'preparation_failed');
  assert.equal(app.workspace.workflowLocked, false);
}));
test('download ACK before the new job event does not mistake the previous terminal job for a mismatch', () => fixture(async ({ call, transport: t, device: d }) => {
  t.job('finished', 'job-0'); const prepared = await call('device.prepare'); assert.equal(prepared.preparation.stage, 'awaiting_acceptance');
  t.ackLast({ accepted: 'download', job_id: 'job-2' }); assert.equal(d.owner.stage, 'awaiting_downloaded'); assert.equal(d.owner.observationOnly, undefined);
  t.job('downloading', 'job-2'); t.job('downloaded', 'job-2'); assert.equal(t.sent.at(-1).method, 'device.job.load'); assert.equal(d.owner.stage, 'awaiting_loaded');
}));
test('a different non-terminal authoritative job still blocks the prepared job', () => fixture(async ({ call, transport: t, device: d }) => {
  t.job('finished', 'job-0'); await call('device.prepare'); t.ackLast({ accepted: 'download', job_id: 'job-2' });
  t.job('downloading', 'job-other'); assert.equal(d.owner.stage, 'unknown');
}));

test('tabletop grain dispatches the surface artifact from the same table, separate from router preview', () => fixture(async ({ app, call, transport, device, cloud }) => {
  await call('studio.openExample', { id: 'desk-chair' });
  const table = app.workspace.snapshot();
  const top = table.scene.space3d.nodes.find(node => table.scene.space3d.definitions.some(definition =>
    definition.id === node.definitionId && definition.extensions?.generator?.role === 'top'));
  assert.ok(top);
  const router = await call('cam.generate', { target: 'layout', router: { toolDiameterMm: 3, stockThicknessMm: 18,
    stepDownMm: 2, stockAllowanceMm: 0, insideCornerRelief: 'dogbone', tabs: { widthMm: 8, heightMm: 2, countPerOuterContour: 4 } } });
  assert.equal(router.jobAvailable, false);
  await call('studio.view', { mode: 'surface', nodeId: top.id });
  const image = await call('artwork.image', { hostPath: new URL('../../docs/recording-assets/tabletop-grain.png', import.meta.url).pathname,
    widthMm: 240, heightMm: 84, transform: [1, 0, 0, 1, 480, 300] });
  await call('artwork.properties', { id: image.sceneObjectId, laser: { mode: 'raster', powerPercent: 18, feedMmMin: 1200,
    repeat: 1, airAssist: false, lineIntervalMm: 0.8 } });
  const cam = await call('cam.generate');
  assert.equal(app.workspace.snapshot().id, table.id);
  assert.equal(cam.plan.surfaceBinding.nodeId, top.id);
  assert.ok(cam.plan.operations.some(operation => operation.mode === 'raster' && operation.sourceObjectId === image.sceneObjectId));
  const artifact = app.workspace.camService.artifact(app.workspace.current());
  assert.match(await runSurfaceRuntime(app.storageRoot, artifact.job, '--finish'), /finished 100%/);
  await call('device.prepare');
  assert.deepEqual([...cloud.objects.values()], [artifact.job]);
  transport.ackLast({ accepted: 'download', job_id: 'tabletop-job' });
  transport.job('downloaded', 'tabletop-job');
  transport.job('loading');
  transport.job('loaded', 'tabletop-job', { readiness: { ready_seq: null } });
  assert.equal(device.canStart(), false);
  transport.position('homed');
  assert.equal(device.canStart(), false);
  transport.job('loaded', 'tabletop-job', { readiness: { ready_seq: '9007199254740993' } });
  assert.equal(device.canStart(), true);
  await call('device.start', { preparationId: device.owner.id, jobId: 'tabletop-job', confirmed: true });
  assert.deepEqual(transport.sent.at(-1).params, { job_id: 'tabletop-job', runtime_id: transport.runtime, ready_seq: '9007199254740993' });
  transport.job('running');
  transport.job('finished', 'tabletop-job', { progress: { mode: 'determinate', percent: 100 } });
  assert.equal(device.public().preparation.stage, 'finished');
  assert.equal(device.public().preparation.step, 6);
  assert.equal(device.public().job.progress.percent, 100);
}));
