import { randomUUID } from 'node:crypto';
import { ProjectHistory } from './history.mjs';
import { legacySurfaceEdits } from './surfaces.mjs';
import { failure } from './tasks.mjs';

export class ProjectContext {
  constructor(native, handle, root) {
    this.native = native; this.handle = handle; this.root = root;
    this.id = randomUUID(); this.epoch = randomUUID(); this.selection = {};
    this.view = { mode: 'whole', explosion: 0, assemblyStep: 0 };
    this.history = new ProjectHistory(native, this); this.busy = false;
    this.read();
  }
  read() { this.raw = this.native.invoke('maker', 'scene', this.handle).value; return this.raw; }
  selectObjects(ids) { this.selection = { ...this.selection, objectId: ids.at(-1) || '', objectIds: ids }; }
  snapshot() {
    return { id: this.id, epoch: this.epoch, root: this.root, title: this.raw.projectTitle,
      revision: this.raw.revision, dirty: this.raw.dirty, headToken: this.raw.headToken,
      scene: this.raw.scene, formatVersion: this.raw.formatVersion,
      selection: this.selection, view: this.view, busy: this.busy,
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
