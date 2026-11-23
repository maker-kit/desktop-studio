import { randomUUID } from 'node:crypto';
import { failure } from './tasks.mjs';

const equal = (a, b) => JSON.stringify(a) === JSON.stringify(b);
export class GlassService {
  constructor(workspace) { this.workspace = workspace; }
  target(context, input = {}) {
    const space = context.raw.scene.space3d;
    const node = space?.nodes.find(n => n.id === (input.nodeId || input.node_id || context.selection.nodeId))
      || space?.nodes.find(n => space.definitions.find(d => d.id === n.definitionId)?.kind === 'pointSet');
    const definition = space?.definitions.find(d => d.id === node?.definitionId);
    if (definition?.kind !== 'pointSet') throw failure('invalid_arguments', '请选择真实点集；网格需要先通过 SDK 采样');
    return { node, definition, setup: space.pointEngravingSetups?.find(s => s.nodeId === node.id) };
  }
  setup(context, input) {
    const { node, setup } = this.target(context, input);
    const result = context.apply([{ kind: 'setPointEngravingSetup', id: setup?.id || `glass-${randomUUID()}`,
      setup: { nodeId: node.id, materialBoundsMm: input.materialBoundsMm, marginMm: input.marginMm } }]);
    context.selection.nodeId = node.id; return result;
  }
  async generate(context, input = {}, signal) {
    const w = this.workspace, { node, definition, setup } = this.target(context, input);
    if (!setup) throw failure('invalid_arguments', '请先保存玻璃材料范围与安全边距');
    const frozen = { id: context.id, epoch: context.epoch, revision: context.raw.revision };
    context.cam = { state: 'running', sourceRevision: frozen.revision, target: 'glass' }; w.publish();
    try {
      const artifact = await w.tasks.run(context.handle, 'startEngravePoints', { schemaVersion: 1, sourceRevision: frozen.revision, setupId: setup.id }, undefined,
        { signal, consume: async (task, poll) => {
          w.guard(context, frozen); signal?.throwIfAborted();
          const plan = w.native.invoke('maker', 'takePlan', task).value;
          if (plan.schemaVersion !== 2 || plan.sourceRevision !== frozen.revision || poll.sourceRevision !== frozen.revision
            || plan.planHash !== poll.planHash || !/^sha256:[a-f0-9]{64}$/.test(plan.planHash || '')
            || plan.setupId !== setup.id || plan.sourceNodeId !== node.id || plan.definitionId !== definition.id
            || plan.assetHash !== definition.assetHash || !equal(plan.materialBoundsMm, setup.materialBoundsMm) || plan.marginMm !== setup.marginMm
            || plan.pointCount !== definition.pointCount || plan.unit !== 'mm' || plan.coordinateSystem !== 'right-handed-z-up'
            || plan.ordering !== 'source' || plan.pointStream?.assetHash !== definition.assetHash || plan.pointStream?.encoding !== 'cavo-points-csv-v1'
            || plan.physicalMachine !== false || poll.physicalMachine !== false || plan.validation !== 'virtual-runtime-only' || poll.validation !== 'virtual-runtime-only')
            throw failure('conflict', 'SDK 点集计划与冻结工程、玻璃材料或点资产不一致');
          const preview = await w.tasks.read(w.native.invoke('maker', 'takePreview', task).handle, 128 * 1024 * 1024);
          w.guard(context, frozen); signal?.throwIfAborted();
          return { id: randomUUID(), frozen, plan, poll, preview, job: null, target: 'glass' };
        } });
      w.camService.artifacts.set(context.id, artifact);
      context.cam = { state: 'ready', id: artifact.id, sourceRevision: frozen.revision, target: 'glass', planHash: artifact.plan.planHash,
        plan: artifact.plan, jobAvailable: false, previewBytes: artifact.preview.length, message: '玻璃内雕软件预览 · 暂不支持设备下发' };
      w.publish(); return context.cam;
    } catch (error) { context.cam = { state: signal?.aborted ? 'cancelled' : 'error', target: 'glass', sourceRevision: frozen.revision, message: error.message }; w.publish(); throw error; }
  }
}
