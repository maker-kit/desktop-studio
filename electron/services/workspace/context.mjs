import { randomUUID } from 'node:crypto';
import { ProjectHistory } from './history.mjs';
import { legacySurfaceEdits } from './surfaces.mjs';
import { failure } from './tasks.mjs';

// Presentation sequence over SDK-authored parts; no geometry is generated here.
export function assemblySteps(scene) {
  const definitions = new Map((scene.space3d?.definitions || []).map(d => [d.id, d]));
  const nodes = (scene.space3d?.nodes || []).filter(n => definitions.has(n.definitionId));
  const generator = [...definitions.values()].map(d => d.extensions?.generator).find(g => ['finger-joint-box', 'single-sheet-table'].includes(g?.id));
  if (!generator) return [];
  const role = node => node.extensions?.furnitureRole || definitions.get(node.definitionId)?.extensions?.generator?.role || '';
  const roles = nodes.map(role), box = generator.id === 'finger-joint-box';
  const divider = roles.some(r => r.startsWith('divider-'));
  const labels = box ? ['放置底板', '装入左右侧板', '装入前后板', ...(divider ? ['装入分隔板'] : []), ...(roles.includes('lid') ? ['装入盒盖'] : [])]
    : ['立起侧腿板', '横梁榫片插入腿板', '桌板套入顶部榫头'];
  const stage = node => {
    const r = role(node);
    if (box) return ['left', 'right'].includes(r) ? 1 : ['front', 'back'].includes(r) ? 2 : r.startsWith('divider-') ? 3 : r === 'lid' ? 3 + Number(divider) : 0;
    return r === 'top' ? 2 : r.startsWith('rail-') ? 1 : 0;
  };
  return labels.map((label, step) => ({ label, nodeIds: nodes.filter(n => stage(n) <= step).map(n => n.id) }));
}

export class ProjectContext {
  constructor(native, handle, root) {
    this.native = native; this.handle = handle; this.root = root;
    this.id = randomUUID(); this.epoch = randomUUID(); this.selection = {};
    this.view = { mode: 'whole', explosion: 0.5, assemblyStep: 0 };
    this.history = new ProjectHistory(native, this); this.busy = false;
    this.read();
  }
  read() { this.raw = this.native.invoke('maker', 'scene', this.handle).value; return this.raw; }
  selectObjects(ids) { this.selection = { ...this.selection, objectId: ids.at(-1) || '', objectIds: ids }; }
  snapshot() {
    const steps = assemblySteps(this.raw.scene);
    return { id: this.id, epoch: this.epoch, root: this.root, title: this.raw.projectTitle,
      revision: this.raw.revision, dirty: this.raw.dirty, headToken: this.raw.headToken,
      scene: this.raw.scene, formatVersion: this.raw.formatVersion,
      selection: this.selection, view: { ...this.view, assemblyStep: Math.min(this.view.assemblyStep, Math.max(0, steps.length - 1)), assemblySteps: steps }, busy: this.busy,
      canUndo: this.history.undo.length > 0, canRedo: this.history.redo.length > 0, cam: this.cam, proposal: this.proposal, checkout: this.checkout,
      modelImportWarnings: this.modelImportWarnings };
  }
  async upgradeLegacy() {
    const edits = legacySurfaceEdits(this.raw.scene);
    if (!edits.length) return;
    this.native.invoke('maker', 'apply', this.handle, { schemaVersion: 1, expectedRevision: this.raw.revision, edits });
    this.read(); this.surfaceUpgradeCount = edits.length;
  }
  assertRevision(revision = this.raw.revision) {
    const current = this.read();
    if (!Number.isSafeInteger(revision) || current.revision !== revision)
      throw failure('conflict', '工程已变化，请按当前版本重试', { expectedRevision: revision, revision: current.revision });
  }
  apply(edits, { expectedRevision = this.raw.revision, before = this.read(), assets = [] } = {}) {
    if (this.hasNativeTask?.()) throw failure('conflict', '原生任务尚未释放，不能继续修改工程');
    const result = this.native.invoke('maker', 'apply', this.handle, { schemaVersion: 1, expectedRevision, edits }).value;
    this.read(); this.history.record(before, result, this.raw, assets); this.cam = undefined;
    return result;
  }
  request(method, request = {}, { history = false, expectedRevision = this.raw.revision } = {}) {
    if (this.hasNativeTask?.()) throw failure('conflict', '原生任务尚未释放，不能继续操作工程');
    const before = this.read();
    const result = this.native.invoke('maker', method, this.handle, { schemaVersion: 1, expectedRevision, ...request }).value;
    this.read();
    if (history) { this.history.record(before, result, this.raw); this.cam = undefined; }
    return result;
  }
}
