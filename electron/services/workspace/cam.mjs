import { randomUUID } from 'node:crypto';
import { failure } from './tasks.mjs';

const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
export class CamService {
  constructor(workspace) { this.workspace = workspace; this.artifacts = new Map(); }
  async generate(context, input = {}, signal) {
    const workspace = this.workspace;
    workspace.layout.guard(context);
    const frozen = { id: context.id, epoch: context.epoch, revision: context.raw.revision };
    const scene = context.raw.scene;
    const layout = scene.layers?.map(l => l.cavoFurnitureLayout).find(Boolean);
    const target = input.target || ({ selected_surface: 'surface', box_virtual: 'layout', table_router: 'layout', nameplate: 'canvas' })[input.kind] || (context.view.mode === 'surface' ? 'surface' : layout ? 'layout' : 'canvas');
    if (input.kind === 'glass_points' || input.target === 'glass') return workspace.glass.generate(context, input, signal);
    const router = target === 'layout' && layout?.generator?.id === 'single-sheet-table';
    const request = { schemaVersion: 1, sourceRevision: frozen.revision, toleranceMm: 0.05,
      machineProfile: { id: router ? 'cavo-virtual-router-v1' : 'cavo-virtual-c-v1', version: '1' } };
    let binding;
    if (target === 'surface') {
      binding = scene.space3d?.surfaceBindings?.find(b => b.id === context.selection.surfaceBindingId);
      if (!binding) throw failure('invalid_arguments', '请先向选中板面添加内容');
      request.surfaceBindingId = binding.id;
    } else if (target === 'layout') {
      if (!layout?.layoutId) throw failure('invalid_arguments', '没有有效的板件排版');
      request[router ? 'furnitureLayoutId' : 'panelLayoutId'] = layout.layoutId;
      if (router) {
        if (!input.router) throw failure('invalid_arguments', '整板刀路需要明确刀具、板厚、分层与连接桥参数');
        request.router = input.router;
      }
    } else if (target !== 'canvas') throw failure('invalid_arguments', '加工范围无效');
    context.cam = { state: 'running', sourceRevision: frozen.revision, target }; workspace.publish();
    try {
      const artifact = await workspace.tasks.run(context.handle, 'startCam', request, undefined, { signal,
        consume: async (task, poll) => {
          workspace.guard(context, frozen); signal?.throwIfAborted();
          const plan = workspace.native.invoke('maker', 'takePlan', task).value;
          workspace.layout.validatePlan(context, plan);
          const expectedSchema = request.panelLayoutId || router ? 3 : binding ? 2 : 1;
          const validation = router ? 'virtual-geometry-only' : 'virtual-runtime-only';
          if (poll.sourceRevision !== frozen.revision || plan.sourceRevision !== frozen.revision
            || plan.planHash !== poll.planHash || !/^sha256:[0-9a-f]{64}$/.test(plan.planHash || '')
            || plan.machineProfile?.id !== request.machineProfile.id || plan.machineProfile?.version !== request.machineProfile.version || plan.schemaVersion !== expectedSchema
            || (!router && plan.unit !== 'mm') || plan.physicalMachine !== false || poll.physicalMachine !== false
            || plan.validation !== validation || poll.validation !== validation)
            throw failure('conflict', 'SDK 计划与冻结工程、机型或任务不一致');
          if (binding && (!same(plan.surfaceBinding, binding) || plan.coordinateSpace !== 'surface-local' || poll.surfaceBindingId !== binding.id))
            throw failure('conflict', '板面加工范围不一致');
          if (request.panelLayoutId) {
            const expected = [...new Set(layout.parts.map(p => p.layoutObjectId))].sort();
            const actual = [...new Set(plan.operations.map(op => op.sourceObjectId))].sort();
            if (plan.panelLayoutId !== layout.layoutId || poll.panelLayoutId !== layout.layoutId || plan.coordinateSpace !== 'sheet-layout' || !same(expected, actual))
              throw failure('conflict', '切割计划与排版审计不一致');
          }
          if (router && (plan.process !== 'router2.5d' || poll.process !== 'router2.5d' || plan.furnitureLayoutId !== layout.layoutId
            || poll.furnitureLayoutId !== layout.layoutId || plan.tool?.diameterMm !== request.router.toolDiameterMm
            || plan.stock?.thicknessMm !== request.router.stockThicknessMm || plan.stepDownMm !== request.router.stepDownMm
            || !same(plan.requestedTabs, request.router.tabs) || !same(plan.insideCornerRelief, request.router.insideCornerRelief)))
            throw failure('conflict', '整板刀路与冻结刀具或排版不一致');
          const preview = await workspace.tasks.read(workspace.native.invoke('maker', 'takePreview', task).handle);
          const job = !router && !binding ? await workspace.tasks.read(workspace.native.invoke('maker', 'takeJob', task).handle) : null;
          workspace.guard(context, frozen); signal?.throwIfAborted();
          return { id: randomUUID(), frozen, plan, poll, preview, job, target };
        } });
      this.artifacts.set(context.id, artifact);
      context.cam = { state: 'ready', id: artifact.id, sourceRevision: frozen.revision, planHash: artifact.plan.planHash,
        target, plan: artifact.plan, jobAvailable: Boolean(artifact.job), previewBytes: artifact.preview.length,
        message: binding || router ? '软件预览 · 暂不支持设备下发' : '虚拟加工计划已准备' };
      workspace.publish(); return context.cam;
    } catch (error) { context.cam = { state: signal?.aborted ? 'cancelled' : 'error', message: error.message, sourceRevision: frozen.revision }; workspace.publish(); throw error; }
  }
  artifact(context) {
    this.workspace.layout.guard(context);
    const value = this.artifacts.get(context.id);
    if (!value || context.cam?.state !== 'ready' || value.frozen.epoch !== context.epoch || value.frozen.revision !== context.read().revision)
      throw failure('conflict', '加工产物已过期，请重新生成');
    return value;
  }
}
