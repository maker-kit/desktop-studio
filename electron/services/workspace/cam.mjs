import { randomUUID, createHash } from 'node:crypto';
import { failure } from './tasks.mjs';

const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const authorityHash = artifact => createHash('sha256').update(JSON.stringify({ target: artifact.target,
  plan: artifact.plan, poll: artifact.poll, jobMetadata: artifact.jobMetadata })).digest('hex');
const scopeMatches = (context, artifact) => artifact.target === 'surface'
  ? context.view.mode === 'surface' && context.selection.surfaceBindingId === artifact.plan.surfaceBinding?.id
  : context.view.mode !== 'surface';

function jobMetadata(job, poll, plan, target) {
  const sha256 = createHash('sha256').update(job).digest('hex');
  const coordinateSpace = plan.coordinateSpace || 'project-canvas';
  if (!job.length || poll.jobBytes !== job.length || poll.jobMime !== 'text/x-gcode' || poll.jobExtension !== '.gcode'
    || (target === 'surface' && [poll.jobSha256, poll.jobProfile, poll.jobCoordinateSpace, poll.jobUnit].some(value => value === undefined))
    || (poll.jobSha256 !== undefined && poll.jobSha256 !== sha256)
    || (poll.jobProfile !== undefined && (poll.jobProfile?.id !== plan.machineProfile.id || poll.jobProfile?.version !== plan.machineProfile.version))
    || (poll.jobCoordinateSpace !== undefined && poll.jobCoordinateSpace !== coordinateSpace)
    || (poll.jobUnit !== undefined && poll.jobUnit !== plan.unit))
    throw failure('conflict', 'SDK 作业字节、摘要、机型或坐标范围不一致');
  return { sha256, sizeBytes: job.length, mime: poll.jobMime, profile: plan.machineProfile,
    target, coordinateSpace, unit: plan.unit, sdkDigestVerified: poll.jobSha256 !== undefined,
    ...(plan.surfaceBinding ? { surfaceBindingId: plan.surfaceBinding.id } : {}) };
}

function validateSurfacePlacement(plan, binding, scene) {
  const placement = plan.surfacePlacement;
  const definitionId = binding.scope === 'definition' ? binding.definitionId : scene.space3d.nodes.find(n => n.id === binding.nodeId)?.definitionId;
  const plane = binding.planeToDefinition;
  const instances = scene.space3d.nodes.filter(n => n.definitionId === definitionId && (binding.scope === 'definition' || n.id === binding.nodeId));
  if (placement?.schemaVersion !== 1 || placement.coordinateSpace !== 'surface-local' || placement.unit !== 'mm'
    || placement.origin?.kind !== 'binding-plane' || !same(placement.origin.uvMm, [0, 0])
    || placement.targetDefinitionId !== definitionId
    || !same(placement.axes?.uInDefinition, plane.slice(0, 3)) || !same(placement.axes?.vInDefinition, plane.slice(4, 7))
    || !same(placement.axes?.outwardInDefinition, plane.slice(8, 11))
    || !Array.isArray(placement.instances) || !same(placement.instances.map(n => n.nodeId).sort(), instances.map(n => n.id).sort())
    || placement.instances.some(n => n.definitionToWorld?.length !== 16 || n.definitionToWorld.some(v => !Number.isFinite(v))))
    throw failure('conflict', 'SDK 板面定位与冻结绑定不一致');
  const sheet = placement.sheetLayout;
  if (sheet && (sheet.mapping !== 'audited-finger-joint-translation-v1' || sheet.executionCoordinates !== false
    || sheet.surfaceToSheet?.length !== 6 || sheet.surfaceToSheet.some(v => !Number.isFinite(v))
    || !scene.layers.some(l => l.cavoFurnitureLayout?.layoutId === sheet.layoutId
      && l.cavoFurnitureLayout.parts.some(p => p.partId === sheet.partId && p.layoutObjectId === sheet.layoutObjectId))))
    throw failure('conflict', 'SDK 板面排版映射与工程审计不一致');
}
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
          if (binding) validateSurfacePlacement(plan, binding, scene);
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
          const job = !router ? await workspace.tasks.read(workspace.native.invoke('maker', 'takeJob', task).handle) : null;
          const metadata = job ? jobMetadata(job, poll, plan, target) : null;
          workspace.guard(context, frozen); signal?.throwIfAborted();
          const value = { id: randomUUID(), frozen, plan, poll, preview, job, jobMetadata: metadata, target };
          value.authorityHash = authorityHash(value);
          return value;
        } });
      this.artifacts.set(context.id, artifact);
      context.cam = { state: 'ready', id: artifact.id, sourceRevision: frozen.revision, planHash: artifact.plan.planHash,
        target, plan: artifact.plan, jobAvailable: Boolean(artifact.job), job: artifact.jobMetadata, previewBytes: artifact.preview.length,
        message: router ? '软件预览 · 暂不支持设备下发' : binding ? '板面雕刻作业已准备 · 局部毫米坐标 · 仅虚拟设备' : '虚拟加工计划已准备' };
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
  invalidateScope(context) {
    const value = this.artifacts.get(context.id);
    if (context.cam?.state === 'ready' && value && !scopeMatches(context, value))
      context.cam = { ...context.cam, state: 'stale', jobAvailable: false, message: '加工范围已变化，请为当前范围重新生成加工预览。' };
  }
  dispatchArtifact(context) {
    const value = this.artifact(context), plan = value.plan, scene = context.raw.scene;
    if (!scopeMatches(context, value)) throw failure('conflict', '当前板面与加工范围不一致，请重新生成加工预览');
    if (!value.job) throw failure('permission_denied', '当前加工计划没有可执行作业，不能下发预览数据');
    if (value.authorityHash !== authorityHash(value) || plan.planHash !== context.cam.planHash
      || plan.sourceRevision !== value.frozen.revision || value.poll.sourceRevision !== value.frozen.revision
      || plan.physicalMachine !== false || value.poll.physicalMachine !== false
      || plan.validation !== 'virtual-runtime-only' || value.poll.validation !== 'virtual-runtime-only'
      || !same(plan.machineProfile, { id: 'cavo-virtual-c-v1', version: '1' }) || plan.unit !== 'mm'
      || !same(jobMetadata(value.job, value.poll, plan, value.target), value.jobMetadata))
      throw failure('conflict', 'SDK 作业、计划或冻结元数据已变化，请重新生成');
    if (value.target === 'surface') {
      const binding = scene.space3d?.surfaceBindings?.find(b => b.id === context.selection.surfaceBindingId);
      if (plan.schemaVersion !== 2 || plan.coordinateSpace !== 'surface-local' || !same(plan.surfaceBinding, binding)
        || plan.panelLayoutId !== undefined || plan.furnitureLayoutId !== undefined || plan.panelProcess !== undefined
        || !binding?.objectIds?.length || !plan.operations?.length
        || plan.operations.some(op => !binding.objectIds.includes(op.sourceObjectId) || !['engraveLine', 'engraveFill', 'raster'].includes(op.mode)))
        throw failure('conflict', '板面作业与当前绑定或雕刻范围不一致');
      validateSurfacePlacement(plan, binding, scene);
    } else if (value.target === 'layout') {
      const layout = scene.layers?.map(layer => layer.cavoFurnitureLayout).find(Boolean);
      const expected = [...new Set(layout?.parts.map(part => part.layoutObjectId) || [])].sort();
      const actual = [...new Set(plan.operations?.map(op => op.sourceObjectId) || [])].sort();
      if (plan.schemaVersion !== 3 || plan.coordinateSpace !== 'sheet-layout' || plan.panelLayoutId !== layout?.layoutId
        || plan.surfaceBinding !== undefined || plan.furnitureLayoutId !== undefined || !expected.length || !same(expected, actual))
        throw failure('conflict', '切割作业与当前排版范围不一致');
    } else if (value.target !== 'canvas' || plan.schemaVersion !== 1 || plan.surfaceBinding !== undefined || plan.panelLayoutId !== undefined)
      throw failure('conflict', '当前加工范围不支持设备下发');
    return value;
  }
}
