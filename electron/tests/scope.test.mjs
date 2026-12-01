import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { sceneOverview } from '../services/workspace/authority.mjs';

test('frozen selected part restricts SDK design edits and surface view', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-scope-')), app = new Application({ native: new NativeRuntime(), storageRoot });
  try {
    await app.initialize(); await app.request('studio.openExample', { id: 'lidded-storage-box' });
    const w = app.workspace, c = w.current(), scene = c.raw.scene;
    const front = scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
    const other = scene.space3d.nodes.find(n => n.id !== front.id);
    w.select({ nodeId: front.id });
    const scope = { id: c.id, epoch: c.epoch, revision: c.raw.revision, selection: structuredClone(c.selection), view: structuredClone(c.view), authority: { selection: structuredClone(c.selection), view: structuredClone(c.view) } };
    const design = { ...scene.space3d.definitions.find(d => d.extensions?.generator?.params).extensions.generator.params, kind: 'fingerJointBox' };
    const original = structuredClone(c.raw.scene), signal = new AbortController().signal;
    await assert.rejects(w.executeTool('mako__furniture__generate', { action: 'edit', scope: 'whole_project', expected_revision: scope.revision, design }, scope, signal), { code: 'permission_denied' });
    await assert.rejects(w.executeTool('mako__scene__view', { mode: 'surface', node_id: other.id }, scope, signal), { code: 'permission_denied' });
    await assert.rejects(w.executeTool('mako__furniture__generate', { action: 'edit', scope: 'selected_part', expected_revision: scope.revision, node_id: front.id, design: { ...design, widthMm: design.widthMm + 1 } }, scope, signal), { code: 'permission_denied' });
    assert.deepEqual(c.raw.scene, original);
    const edited = await w.executeTool('mako__furniture__generate', { action: 'edit', scope: 'selected_part', expected_revision: scope.revision, node_id: front.id,
      design: { ...design, holeArrays: [...design.holeArrays, { id: 'front-test', partRole: 'front', rows: 2, columns: 3, holeDiameterMm: 4, rowSpacingMm: 12, columnSpacingMm: 12, originXMm: 30, originYMm: 30, edgeMarginMm: 4 }] } }, scope, signal);
    assert.ok(edited.confirmedRevision > scope.revision); scope.revision = edited.confirmedRevision;
    await w.executeTool('mako__scene__view', { mode: 'surface', node_id: front.id }, scope, signal);
    await assert.rejects(w.executeTool('mako__project__apply', { edits: [{ kind: 'setProjectTitle', title: 'outside scope' }] }, scope, signal), { code: 'permission_denied' });
    const overview = sceneOverview(c.raw);
    assert.ok(overview.designs.length); assert.ok(overview.scene.objects.every(o => o.d === undefined && o.outlineD === undefined));
    assert.ok(overview.scene.space3d.definitions.every(d => !d.extensions.generator.params));
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
