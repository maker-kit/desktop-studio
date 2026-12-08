import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { defaultAssignments, digests, readSetup, setupEdits, setupNode } from '../services/fdm/setup.mjs';

import { buildModel } from '../services/fdm/solids.mjs';

// The labelled sample has the print_model shape the assistant authors.
const rocketSample = JSON.parse(await readFile(new URL('../config/fdm-sample.json', import.meta.url), 'utf8'));

test('two-colour FDM chain: generated parts, slot mapping, real slice, preflight gates and virtual printer receipt', async t => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-fdm-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  const state = () => app.workspace.snapshot();
  const call = (method, args = {}) => { const s = state(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize();
    try { await app.workspace.fdm.slicer.locate(); } catch (error) { t.skip(error.message); return; }
    await call('studio.new');
    const source = state(), scope = { id: source.id, epoch: source.epoch, revision: source.revision };
    const proposal = await app.workspace.executeTool('mako__furniture__generate', { expected_revision: source.revision, scope: 'whole_project', params: { print_model: rocketSample } }, scope, new AbortController().signal);
    assert.equal(proposal.partCount, 2); assert.equal(proposal.sizeMm[2], 80);
    assert.equal(app.workspace.current().raw.revision, source.revision, 'the source project is untouched before Apply');
    assert.equal(state().proposal.kind, 'model'); assert.equal(state().fdm.parts.length, 2);
    await call('proposal.apply', { id: proposal.proposal_id });
    assert.notEqual(state().id, source.id);
    const parts = Object.fromEntries(state().fdm.parts.map(part => [part.name, part]));
    assert.equal(parts['主体'].color, '#1F5FFF'); assert.equal(parts['底座'].color, '#FF7A00');
    assert.equal(parts['主体'].slot, 0); assert.equal(parts['底座'].slot, 1);
    assert.deepEqual(state().fdm.slots.map(slot => slot.material), ['pla', 'pla']);
    assert.deepEqual(state().fdm.issues, []);
    // Parts, colours and slots are SDK project facts: they survive save and reopen.
    await call('studio.save'); const root = state().root; await call('studio.close', { confirmed: true }); await app.request('studio.open', { hostPath: root });
    assert.deepEqual(state().fdm.parts.map(part => [part.name, part.color, part.slot]).sort(), [['主体', '#1F5FFF', 0], ['底座', '#FF7A00', 1]].sort());
    assert.ok(setupNode(state().scene).extensions.cavoFdm.source.request.parts.length === 2);

    await call('fdm.setup', { vase: true });
    assert.ok(state().fdm.issues.some(issue => issue.code === 'vase_requires_single_part'));
    await assert.rejects(call('fdm.slice'), { code: 'invalid_arguments' });
    await call('studio.undo');

    const sliced = await call('fdm.slice'); let job = state().fdm.job;
    assert.equal(job.id, sliced.jobId); assert.equal(job.stale, false); assert.equal(job.stats.printerModel, 'XL2IS');
    assert.ok(job.stats.tools.length === 2 && job.stats.tools.every(tool => tool.modelExtrusionMm > 100), 'both tools extrude model material');
    assert.ok(job.stats.toolChanges >= 1 && job.stats.layers === 400 && job.stats.estimatedTime);
    const preview = await call('fdm.preview', { jobId: job.id });
    assert.deepEqual(preview.groups.map(group => group.kind).sort(), ['custom', 'extrude', 'extrude', 'toolchange', 'tower', 'tower', 'travel']);
    assert.equal(state().fdm.canDispatch, true);

    const receipt = await call('fdm.dispatch', { jobId: job.id, deviceId: state().fdm.device.id });
    const spooled = await readFile(join(storageRoot, 'fdm', 'virtual-printer', `${job.id}.gcode`));
    assert.equal(receipt.state, 'received'); assert.equal(receipt.virtual, true); assert.equal(receipt.sha256, job.sha256);
    assert.equal(createHash('sha256').update(spooled).digest('hex'), job.sha256, 'the printer holds the bytes the preview was parsed from');
    assert.equal(spooled.length, job.size);
    await assert.rejects(call('fdm.start', { jobId: job.id, receiptId: receipt.receiptId }), { code: 'conflict' });
    app.workspace.fdm.printer.printMs = 600;
    assert.equal((await call('fdm.start', { jobId: job.id, receiptId: receipt.receiptId, confirmed: true })).state, 'printing');
    await assert.rejects(call('fdm.start', { jobId: job.id, receiptId: receipt.receiptId, confirmed: true }), { code: 'failed' });
    for (let i = 0; i < 40 && state().fdm.receipt.state !== 'finished'; i++) await new Promise(resolve => setTimeout(resolve, 100));
    assert.equal(state().fdm.receipt.state, 'finished'); assert.equal(state().fdm.receipt.progress.simulated, true);

    // Changing filament makes the old job stale and blocks dispatch.
    await call('fdm.setup', { slots: [{ material: 'pla', color: '#1F5FFF' }, { material: null, color: '#FF7A00' }] });
    assert.equal(state().fdm.job.stale, true); assert.ok(state().fdm.issues.some(issue => issue.code === 'filament_missing'));
    await assert.rejects(call('fdm.dispatch', { jobId: job.id, deviceId: receipt.deviceId }), { code: 'conflict' });
    await assert.rejects(call('fdm.slice'), { code: 'invalid_arguments' });
    await call('studio.undo'); assert.equal(state().fdm.job.stale, false);

    // Moving the model off the bed is located to its parts and blocks slicing and dispatch.
    await call('fdm.place', { x: 355, y: 180 });
    assert.equal(state().fdm.job.stale, true); assert.ok(state().fdm.issues.every(issue => issue.code === 'out_of_bed' && issue.target.nodeId));
    await assert.rejects(call('fdm.dispatch', { jobId: job.id, deviceId: receipt.deviceId }), { code: 'conflict' });
    await assert.rejects(call('fdm.slice'), { code: 'invalid_arguments' });
    await call('fdm.place', { x: 120, y: 200 });
    assert.equal(state().fdm.job.stale, true); assert.deepEqual(state().fdm.issues, []); assert.equal(state().fdm.canDispatch, false);
    await call('fdm.slice'); assert.notEqual(state().fdm.job.id, job.id); assert.equal(state().fdm.canDispatch, true);
    const slots = [{ material: 'petg', color: '#223344' }, { material: null, color: '#556677' }];
    await call('fdm.setup', { slots, parts: { [parts['主体'].nodeId]: 1, [parts['底座'].nodeId]: null } });
    assert.equal(state().fdm.job.stale, true);
    await call('studio.undo');
    assert.equal(state().fdm.job.stale, false);
    await call('studio.redo');
    const config = app.workspace.fdm.config;
    const digest = digests(readSetup(state().scene, config), config).configDigest;
    await call('studio.save'); await call('studio.close', { confirmed: true }); await app.request('studio.open', { hostPath: root });
    assert.deepEqual(state().fdm.slots, slots);
    assert.deepEqual(state().fdm.parts.map(part => [part.name, part.slot]).sort(), [['主体', 1], ['底座', null]].sort());
    assert.deepEqual(state().fdm.issues.map(issue => issue.code).sort(), ['filament_missing', 'slot_unassigned']);
    assert.equal(digests(readSetup(state().scene, config), config).configDigest, digest);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});

test('3DBenchy regression: single mesh import slices on one slot', async t => {
  const path = process.env.CAVO_BENCHY_GLB || '/private/tmp/xt-line-3dbenchy-corrected/3DBenchy.glb';
  const bytes = await readFile(path).catch(() => null);
  if (!bytes) { t.skip('未提供 3DBenchy GLB（CAVO_BENCHY_GLB）'); return; }
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-fdm-benchy-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  const state = () => app.workspace.snapshot();
  const call = (method, args = {}) => { const s = state(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize();
    try { await app.workspace.fdm.slicer.locate(); } catch (error) { t.skip(error.message); return; }
    await call('studio.new'); await call('model.import', { hostPath: path, mode: 'geometryOnly' });
    assert.equal(state().fdm.parts.length, 1); assert.equal(state().fdm.parts[0].slot, 0);
    await call('fdm.place'); assert.deepEqual(state().fdm.issues, []);
    await call('fdm.slice'); const { stats } = state().fdm.job;
    assert.ok(stats.tools.length === 1 && stats.tools[0].tool === 0 && stats.tools[0].modelExtrusionMm > 1000);
    assert.ok(stats.layers > 200 && stats.toolChanges === 0); assert.equal(state().fdm.canDispatch, true);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});

test('default allocation reserves exact matches before assigning new colours', () => {
  const slots = [{ material: 'pla', color: '#1F5FFF' }, { material: 'pla', color: '#FF7A00' }];
  const input = ['#000001', '#ff7a00', '#FF7A00', '#000002', null].map(color => ({ color }));
  const defaults = defaultAssignments(input, slots);
  assert.deepEqual(defaults.parts.map(part => part.slot), [0, 1, 1, null, 0]);
  assert.deepEqual(defaults.slots.map(slot => slot.color), ['#000001', '#FF7A00']);
  assert.equal(slots[0].color, '#1F5FFF');
  assert.deepEqual(defaultAssignments([{ color: null }, { color: null }], slots).parts.map(part => part.slot), [0, 0]);
});

test('reopening an untouched legacy print setup fills only the original placeholders', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-fdm-legacy-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  const state = () => app.workspace.snapshot();
  const call = (method, args = {}) => {
    const s = state();
    return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args });
  };
  try {
    await app.initialize();
    await call('studio.new');
    const model = buildModel(rocketSample), hostPath = join(storageRoot, 'legacy.glb');
    await writeFile(hostPath, model.glb);
    const imported = await call('model.import', { hostPath });
    await call('fdm.place');
    const context = app.workspace.current(), config = app.workspace.fdm.config;
    const setup = readSetup(context.raw.scene, config);
    const parts = setup.parts.map(part => ({ ...part, slot: null, color: model.parts.find(source => source.name === part.name).color }));
    context.apply(setupEdits(context.raw.scene, { slots: setup.slots, parts,
      source: { kind: 'cavo-fdm-solids-v1', sourceAssetHash: imported.sourceAssetHash, request: { title: model.title, parts: rocketSample.parts } } }));
    const root = state().root;
    const reopen = async () => {
      await call('studio.save');
      await call('studio.close', { confirmed: true });
      await app.request('studio.open', { hostPath: root });
    };
    await reopen();
    const observed = () => Object.fromEntries(state().fdm.parts.map(part => [part.color, part.slot]));
    assert.deepEqual(observed(), { '#1F5FFF': 0, '#FF7A00': 1 });
    assert.deepEqual(state().fdm.issues, []);
    assert.equal(state().dirty, false);
    assert.equal(state().fdm.canDispatch, false);
    const stored = setupNode(state().scene);
    assert.equal(stored.id, 'cavo-fdm-setup-1');
    assert.ok(Object.values(stored.extensions.cavoFdm.parts).every(part => part.slot === null));
    const slots = [setup.slots[0], { ...setup.slots[1], material: null }];
    const blue = parts.find(part => part.color === '#1F5FFF'), orange = parts.find(part => part.color === '#FF7A00');
    await call('fdm.setup', { slots, parts: { [blue.nodeId]: null, [orange.nodeId]: 1 } });
    await reopen();
    assert.deepEqual(observed(), { '#1F5FFF': null, '#FF7A00': 1 });
    assert.deepEqual(state().fdm.slots, slots);
    assert.deepEqual(state().fdm.issues.map(issue => issue.code).sort(), ['filament_missing', 'slot_unassigned']);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});

test('vase mode slices a single solid with rising extrusion and keeps layer preview', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-fdm-vase-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  const call = (method, args = {}) => {
    const state = app.workspace.snapshot();
    return app.request(method, { ...(state && { workspaceId: state.id, epoch: state.epoch, expectedRevision: state.revision }), ...args });
  };
  try {
    await app.initialize();
    await call('studio.new');
    const model = buildModel({ title: 'Vase', parts: [{ name: 'Body', color: '#1F5FFF',
      solids: [{ shape: 'revolve', profile: [[20, 0], [23, 15], [19, 30]] }] }] });
    const hostPath = join(storageRoot, 'vase.glb');
    await writeFile(hostPath, model.glb);
    await call('model.import', { hostPath });
    await call('fdm.place');
    await call('fdm.setup', { vase: true });
    const { jobId } = await call('fdm.slice');
    const job = app.workspace.snapshot().fdm.job;
    assert.equal(job.vase, true);
    assert.ok(job.stats.layers > 100);
    assert.equal(job.stats.toolChanges, 0);
    const { groups } = await call('fdm.preview', { jobId });
    const extrusion = groups.find(group => group.kind === 'extrude');
    const start = extrusion.layerEnds[49], end = extrusion.layerEnds[50];
    assert.ok(end > start + 10);
    let rising = 0;
    for (let i = start; i < end; i++) if (extrusion.positions[i * 6 + 5] > extrusion.positions[i * 6 + 2]) rising++;
    assert.ok(rising > 10);
    await call('fdm.setup', { vase: false });
    assert.equal(app.workspace.snapshot().fdm.job.stale, true);
    await call('studio.undo');
    assert.equal(app.workspace.snapshot().fdm.job.stale, false);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
