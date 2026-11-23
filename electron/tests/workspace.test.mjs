import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { WorkspaceService } from '../services/workspace/service.mjs';

test('real workspace candidate apply, rejection, stale scope and history', async t => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-workspace-'));
  const workspace = new WorkspaceService({ native: new NativeRuntime(), storageRoot, examplesRoot: new URL('../../example/proj', import.meta.url).pathname });
  const fixture = JSON.parse(await readFile(new URL('../../../maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json', import.meta.url)));
  const scope = () => structuredClone(workspace.snapshot());
  const signal = new AbortController().signal;
  try {
    await workspace.newProject();
    const source = workspace.current(), before = structuredClone(source.raw);
    const generated = await workspace.proposals.generate(fixture, scope(), signal);
    assert.equal(workspace.snapshot().readOnly, true);
    assert.equal(workspace.snapshot().proposalId, generated.proposal_id);
    for (const mode of ['layout', 'explode', 'assembly', 'whole', 'surface'])
      assert.throws(() => workspace.view({ mode }), { code: 'conflict' });
    assert.equal(source.view.mode, 'whole');
    assert.deepEqual(source.read(), before);
    const applied = await workspace.proposals.apply(generated.proposal_id);
    assert.notEqual(applied.id, source.id);
    assert.equal(applied.readOnly, false);
    assert.ok(applied.scene.space3d.nodes.length >= 5);
    assert.deepEqual(source.read(), before);
    await assert.rejects(workspace.proposals.apply(generated.proposal_id), { code: 'conflict' });
    await t.test('canonical manual path, undo and redo preserve geometry', async () => {
      const current = workspace.current(), frozen = scope();
      await workspace.mutate({ workspaceId: frozen.id, epoch: frozen.epoch, expectedRevision: frozen.revision }, c => workspace.artwork.addPath(c, { pathD: 'M10 10 L30 10 L30 30 Z' }));
      const after = structuredClone(current.read().scene);
      assert.ok(after.objects.some(o => o.d === 'M10 10 L30 10 L30 30 Z'));
      await current.history.replay(true);
      assert.equal(current.read().scene.objects.length, after.objects.length - 1);
      await current.history.replay(false);
      assert.deepEqual(current.read().scene, after);
      await assert.rejects(workspace.mutate({ workspaceId: source.id, epoch: source.epoch, expectedRevision: current.raw.revision }, () => assert.fail('cross-project mutation')), { code: 'conflict' });
    });
    const second = await workspace.proposals.generate(fixture, scope(), signal);
    const replacement = await workspace.proposals.generate(fixture, scope(), signal);
    assert.equal(workspace.proposals.get(second.proposal_id).state, 'expired');
    assert.equal(workspace.proposals.get(second.proposal_id).context, null);
    await assert.rejects(workspace.proposals.apply(second.proposal_id), { code: 'conflict' });
    workspace.proposals.reject(replacement.proposal_id);
    assert.equal(workspace.snapshot().proposalId, undefined);
    await assert.rejects(workspace.proposals.apply(second.proposal_id), { code: 'conflict' });
    const third = await workspace.proposals.generate(fixture, scope(), signal);
    workspace.current().apply([{ kind: 'setProjectTitle', title: 'external write' }]);
    await assert.rejects(workspace.proposals.apply(third.proposal_id), { code: 'conflict' });
  } finally { await workspace.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
