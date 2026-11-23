import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
const require = createRequire(import.meta.url);
const { confirmClose } = require('../main/closing.cjs');
const { validate } = require('../main/protocol.cjs');

test('close guard saves all real SDK projects, rejects stale confirmation and freezes new work', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-close-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  try {
    await app.initialize();
    await app.workspace.newProject('作品一'); await app.workspace.newProject('作品二');
    let state = await app.request('app.closeState');
    assert.equal(state.dirty.length, 2);
    app.workspace.current().apply([{ kind: 'setProjectTitle', title: '修改标题' }]);
    await assert.rejects(app.request('app.prepareClose', { token: state.token, action: 'save' }), { code: 'conflict' });
    assert.equal(app.lifecycle.prepared, false);
    const reports = [];
    const request = async (method, args) => { try { return { ok: true, value: await app.request(method, args) }; } catch (error) { return { ok: false, error }; } };
    assert.equal(await confirmClose({ request, choose: async () => 0, report: (...args) => reports.push(args) }), false);
    assert.equal(app.lifecycle.prepared, false);
    assert.equal((await app.request('app.closeState')).dirty.length, 2);
    assert.equal(await confirmClose({ request, choose: async options => { assert.match(options.detail, /作品一/); return 1; }, report: (...args) => reports.push(args) }), true);
    assert.deepEqual(reports, []);
    assert.equal([...app.workspace.contexts.values()].every(context => context.read().dirty === false), true);
    await assert.rejects(app.request('studio.new'), { code: 'conflict' });
    assert.throws(() => validate('app.prepareClose', {}), { code: 'permission_denied' });
  } finally { if (app.workspace) await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});

test('unreleased SDK tasks and unknown device ownership prevent edit, switch, close and shutdown approval', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-drain-'));
  const app = new Application({ native: new NativeRuntime(), storageRoot });
  try {
    await app.initialize(); await app.workspace.newProject();
    const w = app.workspace, context = w.current();
    const scope = { workspaceId: context.id, epoch: context.epoch, expectedRevision: context.raw.revision };
    w.tasks.pending.set(9999, { project: context.handle, requiresWorkerRestart: true });
    assert.equal(w.snapshot().readOnly, true);
    await assert.rejects(app.request('artwork.addPath', { ...scope, pathD: 'M0 0 L1 1' }), { code: 'conflict' });
    await assert.rejects(app.request('studio.switch', { id: context.id }), { code: 'conflict' });
    await assert.rejects(app.request('studio.close', { ...scope, confirmed: true }), { code: 'conflict' });
    assert.throws(() => context.request('save'), { code: 'conflict' });
    let state = await app.request('app.closeState');
    assert.ok(state.blockers.some(message => message.includes('SDK')));
    await assert.rejects(app.request('app.prepareClose', { token: state.token, action: 'discard' }), { code: 'conflict' });
    w.tasks.pending.clear(); w.setWorkflowLock(true);
    state = await app.request('app.closeState');
    assert.ok(state.blockers.some(message => message.includes('权威终态')));
    await assert.rejects(app.request('app.prepareClose', { token: state.token, action: 'discard' }), { code: 'conflict' });
    w.setWorkflowLock(false);
    state = await app.request('app.closeState');
    await app.request('app.prepareClose', { token: state.token, action: 'discard' });
    assert.equal(context.read().dirty, true);
  } finally { if (app.workspace) { app.workspace.tasks.pending.clear(); await app.shutdown(); } await rm(storageRoot, { recursive: true, force: true }); }
});
