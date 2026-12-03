import { failure } from './tasks.mjs';

const equal = (a, b) => JSON.stringify(a) === JSON.stringify(b);
function restoreEdits(from, to) {
  const edits = [];
  const before = from.scene, target = to.scene;
  for (const binding of before.space3d?.surfaceBindings || []) edits.push({ kind: 'setSurfaceBinding', id: binding.id, binding: null });
  if (before.objects?.length) edits.push({ kind: 'deleteObjects', ids: before.objects.map(object => object.id) });
  for (const object of target.objects || []) edits.push({ kind: 'addObject', object });
  for (const { id, ...binding } of target.space3d?.surfaceBindings || []) edits.push({ kind: 'setSurfaceBinding', id, binding });
  const previous = new Map((before.space3d?.nodes || []).map(node => [node.id, node]));
  for (const node of target.space3d?.nodes || []) {
    if (previous.has(node.id) && !equal(previous.get(node.id).localTransform, node.localTransform))
      edits.push({ kind: 'set3dNodeTransform', id: node.id, localTransform: node.localTransform });
  }
  // Definition-less data nodes (FDM print setup) are added one per checkpoint.
  // The SDK deletes a node only in a transaction of its own.
  const kept = new Set((target.space3d?.nodes || []).map(node => node.id));
  for (const node of target.space3d?.nodes || []) if (!previous.has(node.id) && !node.definitionId) edits.push({ kind: 'add3dNode', node });
  for (const node of before.space3d?.nodes || []) if (!kept.has(node.id) && !node.definitionId) edits.push({ kind: 'delete3dNodeSubtree', id: node.id });
  for (const setup of before.space3d?.pointEngravingSetups || [])
    if (!target.space3d?.pointEngravingSetups?.some(s => s.id === setup.id)) edits.push({ kind: 'setPointEngravingSetup', id: setup.id, setup: null });
  for (const { id, ...setup } of target.space3d?.pointEngravingSetups || []) edits.push({ kind: 'setPointEngravingSetup', id, setup });
  if (from.projectTitle !== to.projectTitle) edits.push({ kind: 'setProjectTitle', title: to.projectTitle });
  return edits;
}

export class ProjectHistory {
  constructor(native, context) { this.native = native; this.context = context; this.undo = []; this.redo = []; }
  record(before, result, after, assets = []) {
    if (before.revision === after.revision) return;
    this.undo.push({ before, after, checkpoint: result.undoCheckpoint ? result.checkpointId : null,
      assets: assets.filter(value => value.undoCheckpoint).map(value => value.checkpointId) });
    this.redo = [];
  }
  async replay(undo) {
    const source = undo ? this.undo : this.redo, destination = undo ? this.redo : this.undo;
    const entry = source.at(-1);
    if (!entry) throw failure('unavailable', undo ? '没有可撤销的修改' : '没有可重做的修改');
    const context = this.context;
    const current = context.read(), expected = undo ? entry.after : entry.before;
    if (!equal(current.scene, expected.scene) || current.projectTitle !== expected.projectTitle)
      throw failure('conflict', '当前内容与历史记录不一致，未覆盖外部修改');
    const steps = undo ? [null, ...entry.assets.toReversed()] : [...entry.assets, null];
    const completed = [];
    const replay = (checkpoint, direction) => {
      const current = context.read();
      if (checkpoint || entry.checkpoint) return this.native.invoke('maker', 'apply', context.handle, {
        schemaVersion: 1, expectedRevision: current.revision, action: direction ? 'undoTransaction' : 'redoTransaction',
        expectedCheckpointId: checkpoint || entry.checkpoint,
      }).value;
      const checkpointRedo = this.redo.flatMap(value => [value.checkpoint, ...value.assets]).filter(Boolean).at(-1);
      return this.native.invoke('maker', 'apply', context.handle, {
        schemaVersion: 1, expectedRevision: current.revision,
        edits: restoreEdits(current, direction ? entry.before : entry.after),
        ...(checkpointRedo ? { historyReplay: { preserveRedoCheckpointId: checkpointRedo } } : {}),
      }).value;
    };
    try {
      for (const step of steps) { replay(step, undo); completed.push(step); }
    } catch (error) {
      for (const step of completed.toReversed()) {
        try { replay(step, !undo); } catch (recovery) {
          this.undo = []; this.redo = [];
          throw failure('failed', '历史恢复失败；已保留当前真实工程，请检查后保存', { error: error.message, recovery: recovery.message });
        }
      }
      throw error;
    }
    destination.push(source.pop());
    context.cam = undefined; return context.read();
  }
}
