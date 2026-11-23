import { readFile } from 'node:fs/promises';
import { basename } from 'node:path';
import { failure } from './tasks.mjs';

export class ModelService {
  constructor(workspace) { this.workspace = workspace; }
  async import(context, args, signal, suppliedBytes) {
    if (!args.hostPath && !suppliedBytes) return null;
    const mode = args.mode || 'strict', w = this.workspace;
    if (!w.capabilities.scene3d?.gltfImportModes?.includes(mode)) throw failure('unavailable', '当前 SDK 不支持所选模型导入方式');
    if (context.view.mode === 'surface') throw failure('permission_denied', '请先退出局部板面编辑，再导入模型');
    const frozen = context.raw.revision, before = context.read();
    const data = suppliedBytes || await readFile(args.hostPath); signal?.throwIfAborted(); context.assertRevision(frozen);
    if (!data.length || data.length > 64 * 1024 * 1024) throw failure('invalid_arguments', '模型为空或超过 64 MiB');
    const result = await w.tasks.run(context.handle, 'startImportGltf', { schemaVersion: 1, expectedRevision: frozen,
      name: args.name || basename(args.hostPath), mode }, data, { signal });
    context.read(); context.history.record(before, result, context.raw); context.cam = undefined;
    context.modelImportWarnings = result.warnings || [];
    const added = context.raw.scene.space3d.nodes.filter(n => !before.scene.space3d?.nodes.some(old => old.id === n.id));
    if (added.length) context.selection = { nodeId: added.find(n => !added.some(parent => parent.id === n.parentId))?.id || added[0].id };
    return result;
  }
  delete(context, args) {
    if (args.confirmed !== true || !args.id || args.id !== context.selection.nodeId || context.view.mode === 'surface')
      throw failure('conflict', '所选模型或删除确认已变化，请重新选择');
    if (!this.workspace.capabilities.scene3d?.subtreeDeletion?.checkpointed) throw failure('unavailable', '当前 SDK 不支持可撤销的模型删除');
    const result = context.apply([{ kind: 'delete3dNodeSubtree', id: args.id }]);
    context.selection = {}; return result;
  }
}
