import { coverData } from './covers.mjs';
import { randomUUID } from 'node:crypto';
import { mkdir, mkdtemp, readFile, readdir, writeFile, rename, stat } from 'node:fs/promises';
import { join, basename } from 'node:path';
import { ProjectContext, assemblySteps } from './context.mjs';
import { TaskPool, failure } from './tasks.mjs';
import { ArtworkService } from './artwork.mjs';
import { ProposalService, copyProject } from './proposals.mjs';
import { surfaceTarget } from './surfaces.mjs';
import { CamService } from './cam.mjs';
import { GlassService } from './glass.mjs';
import { sceneOverview, frozenAuthority, assertObjectScope, furnitureDirectory, furnitureSchema, furnitureToolRequest } from './authority.mjs';
import { BatchArtwork } from './batch-artwork.mjs';
import { LayoutService } from './layout.mjs';
import { ModelService } from './models.mjs';
import { FdmService, printModelKind } from '../fdm/service.mjs';

export class WorkspaceService {
  constructor({ native, storageRoot, examplesRoot, settings = {}, emit = () => {} }) {
    Object.assign(this, { native, storageRoot, examplesRoot, settings, emit });
    this.contexts = new Map(); this.activeId = null; this.workflowLocked = false;
    this.tasks = new TaskPool(native); this.artwork = new ArtworkService(this); this.proposals = new ProposalService(this);
    this.camService = new CamService(this);
    this.batchArtwork = new BatchArtwork(this);
    this.layout = new LayoutService(this);
    this.glass = new GlassService(this);
    this.models = new ModelService(this);
    this.fdm = new FdmService(this);
    this.recent = []; this.assets = new Map();
    this.capabilities = native.invoke('maker', 'capabilities').value;
  }
  current() { const context = this.contexts.get(this.activeId); if (!context) throw failure('unavailable', '请先新建或打开工程'); return context; }
  contextBusy(context) { return context.busy || this.tasks.hasPending(context.handle); }
  hasWork() { return this.tasks.hasPending() || [...this.contexts.values()].some(c => c.busy); }
  snapshot() {
    if (!this.activeId) return null;
    const context = this.current(), result = context.snapshot(), proposal = context.proposal;
    if (proposal?.state === 'ready' || proposal?.state === 'opening') {
      const candidate = this.proposals.get(proposal.id).context;
      return { ...result, scene: candidate.raw.scene, fdm: this.fdm.snapshot(candidate), proposalId: proposal.id, readOnly: true, cam: undefined,
        selection: {}, canUndo: false, canRedo: false, view: { ...result.view, mode: 'whole' } };
    }
    return { ...result, layout: this.layout.snapshot(context), fdm: this.fdm.snapshot(context), busy: this.contextBusy(context), readOnly: Boolean(this.contextBusy(context) || this.workflowLocked || this.agentBusy?.()) };
  }
  tabs() { return [...this.contexts.values()].map(c => ({ id: c.id, title: c.raw.projectTitle || basename(c.root), dirty: c.raw.dirty })); }
  publish() { this.emit({ type: 'workspace', payload: this.snapshot() }); this.emit({ type: 'tabs', payload: this.tabs() }); }
  guard(context, frozen = {}) {
    if (this.activeId !== context.id || (frozen.id && frozen.id !== context.id) || (frozen.epoch && frozen.epoch !== context.epoch))
      throw failure('conflict', '工程会话已变化，未写入其他工程');
    context.assertRevision(frozen.revision ?? context.raw.revision);
  }
  async openContext(root, create) {
    const { handle } = this.native.invoke('maker', 'open', 0, { schemaVersion: 1, root, create });
    try { const context = new ProjectContext(this.native, handle, root); context.hasNativeTask = () => this.tasks.hasPending(handle); await context.upgradeLegacy(); return context; }
    catch (error) { this.native.invoke('maker', 'releaseProject', handle); throw error; }
  }
  async open(root, create = false) {
    if (this.workflowLocked) throw failure('conflict', '设备作业尚无权威终态，请保留当前工程');
    if (this.agentBusy?.() || this.hasWork()) throw failure('conflict', '请先停止当前操作并等待原生任务释放');
    const existing = [...this.contexts.values()].find(c => c.root === root);
    const context = existing || await this.openContext(root, create);
    this.contexts.set(context.id, context); this.activeId = context.id;
    await this.remember(context); this.publish(); return this.snapshot();
  }
  async newProject(title = '未命名作品') {
    const base = join(this.storageRoot, 'projects'); await mkdir(base, { recursive: true });
    const root = await mkdtemp(join(base, 'project-'));
    await this.open(root, true);
    this.current().apply([{ kind: 'setProjectTitle', title }]); await this.remember(this.current()); this.publish(); return this.snapshot();
  }
  async examples() {
    const entries = await readdir(this.examplesRoot, { withFileTypes: true });
    const result = [];
    for (const item of entries) {
      if (!item.isDirectory()) continue;
      try { const meta = JSON.parse(await readFile(join(this.examplesRoot, item.name, 'example.json'), 'utf8'));
        if (meta.support === 'editable') result.push({ id: item.name, title: meta.title, description: meta.description, order: meta.sort_order || 0, mediaKind: meta.media_kind, coverData: await coverData(join(this.examplesRoot, item.name), meta.cover || 'thumbnails/cover.png') });
      } catch (error) { if (error.code !== 'ENOENT') throw error; }
    }
    return result.sort((a, b) => a.order - b.order);
  }
  async openExample(id) {
    if (!(await this.examples()).some(e => e.id === id)) throw failure('invalid_arguments', '未找到可编辑范例');
    const destination = join(this.storageRoot, 'projects', randomUUID());
    await mkdir(join(this.storageRoot, 'projects'), { recursive: true });
    await copyProject(join(this.examplesRoot, id), destination); return this.open(destination);
  }
  async remember(context) {
    this.recent = [{ root: context.root, title: context.raw.projectTitle || basename(context.root) }, ...this.recent.filter(c => c.root !== context.root)].slice(0, 24);
    await this.saveRecent();
  }
  async saveRecent() {
    await mkdir(this.storageRoot, { recursive: true });
    const pending = join(this.storageRoot, `.recent-${randomUUID()}.json`);
    await writeFile(pending, JSON.stringify(this.recent), { mode: 0o600 }); await rename(pending, join(this.storageRoot, 'recent.json'));
  }
  async recentEntries() {
    const file = async path => { try { return (await stat(path)).isFile(); } catch (error) { if (['ENOENT', 'ENOTDIR', 'EACCES'].includes(error.code)) return false; throw error; } };
    return Promise.all(this.recent.map(async entry => {
      try {
        const present = (await stat(entry.root)).isDirectory(), active = [...this.contexts.values()].some(c => c.root === entry.root);
        const [head, manifest, scene] = await Promise.all(['HEAD', 'manifest.json', 'scene.json'].map(name => file(join(entry.root, name))));
        return { ...entry, missing: !present || !(active || head || (manifest && scene)), coverData: await coverData(entry.root) };
      }
      catch (error) { if (['ENOENT', 'ENOTDIR', 'EACCES'].includes(error.code)) return { ...entry, missing: true }; throw error; }
    }));
  }
  async removeRecent(root) {
    if (!this.recent.some(entry => entry.root === root)) throw failure('conflict', '最近工程记录已变化');
    this.recent = this.recent.filter(entry => entry.root !== root); await this.saveRecent(); return this.recentEntries();
  }
  async relocate(root, destination) {
    if (!this.recent.some(entry => entry.root === root)) throw failure('conflict', '原工程记录已变化');
    if ([...this.contexts.values()].some(context => context.root === root)) throw failure('conflict', '请先关闭原目录的工程视图，再重新定位');
    const result = await this.open(destination);
    if (root !== destination) await this.removeRecent(root);
    return result;
  }
  async loadRecent() { try { this.recent = JSON.parse(await readFile(join(this.storageRoot, 'recent.json'), 'utf8')); } catch (error) { if (error.code !== 'ENOENT') throw error; } }
  switch(id) {
    if (this.workflowLocked) throw failure('conflict', '设备作业尚无权威终态，不能切换工程');
    if (!this.contexts.has(id)) throw failure('invalid_arguments', '工程已关闭');
    if (this.agentBusy?.() || this.hasWork()) throw failure('conflict', '请先停止当前操作并等待原生任务释放');
    this.activeId = id; this.publish(); return this.snapshot();
  }
  async mutate(args, action, { allowPreview = false, scope, signal } = {}) {
    const context = this.current();
    this.guard(context, scope || { id: args.workspaceId, epoch: args.epoch, revision: args.expectedRevision });
    if (this.contextBusy(context) || this.workflowLocked) throw failure('conflict', '当前工程正在执行操作或等待原生任务释放');
    if (!allowPreview && ['ready', 'opening', 'generating'].includes(context.proposal?.state)) throw failure('conflict', '请先应用或拒绝生成预览');
    signal?.throwIfAborted(); context.busy = true; this.publish();
    const initialRevision = context.raw.revision;
    try { const value = await action(context); context.read(); return { ...value, confirmedRevision: context.raw.revision }; }
    catch (error) {
      context.read();
      error.details = { ...error.details, execution: { projectId: context.id, epoch: context.epoch, confirmedRevision: context.raw.revision,
        partialMutation: context.raw.revision !== initialRevision } };
      throw error;
    }
    finally { context.busy = false; context.read(); this.publish(); }
  }
  select(args) {
    const context = this.current();
    if (this.contextBusy(context) || this.workflowLocked || context.proposal?.state === 'ready') return this.snapshot();
    const ids = args.objectIds || (args.objectId ? [args.objectId] : []);
    if (!Array.isArray(ids) || ids.length > 256 || new Set(ids).size !== ids.length || ids.some(id => !context.raw.scene.objects.some(o => o.id === id))) throw failure('invalid_arguments', '选择对象不存在或数量无效');
    if (ids.some(id => context.raw.scene.objects.find(o => o.id === id)?.extensions?.cavoPhotoContext)) throw failure('permission_denied', '定位照片不能被选择为加工对象');
    if (args.nodeId && !context.raw.scene.space3d?.nodes.some(n => n.id === args.nodeId)) throw failure('invalid_arguments', '板件不存在');
    context.selection = { objectId: ids.at(-1) || '', objectIds: ids, nodeId: context.view.mode === 'surface' ? context.selection.nodeId : args.nodeId || '',
      surfaceBindingId: context.view.mode === 'surface' ? context.selection.surfaceBindingId : '' };
    this.publish(); return this.snapshot();
  }
  view(args) {
    const context = this.current();
    if (args.workspaceId) this.guard(context, { id: args.workspaceId, epoch: args.epoch, revision: args.expectedRevision });
    if (['generating', 'ready', 'opening'].includes(context.proposal?.state)) throw failure('conflict', '候选为独立只读预览，请先应用或拒绝，不能修改原工程视图');
    if (this.contextBusy(context) || this.workflowLocked) throw failure('conflict', '当前工程正在执行操作或等待原生任务释放');
    if (!['whole', 'explode', 'layout', 'assembly', 'surface'].includes(args.mode)) throw failure('invalid_arguments', '视图无效');
    const explosion = args.explosion === undefined ? context.view.explosion : Number(args.explosion);
    const step = args.assemblyStep === undefined ? context.view.assemblyStep : Number(args.assemblyStep);
    if (!Number.isFinite(explosion) || !Number.isSafeInteger(step)) throw failure('invalid_arguments', '爆炸程度或装配步骤无效');
    if (args.mode === 'surface') { const surface = surfaceTarget(context.raw.scene, args.nodeId || context.selection.nodeId);
      context.selection = { nodeId: surface.nodeId, surfaceBindingId: surface.id, objectId: '' }; }
    context.view = { mode: args.mode, explosion: Math.max(0, Math.min(1, explosion)),
      assemblyStep: Math.max(0, Math.min(Math.max(0, assemblySteps(context.raw.scene).length - 1), step)) };
    this.camService.invalidateScope(context);
    this.publish(); return this.snapshot();
  }
  setWorkflowLock(value) { this.workflowLocked = Boolean(value); this.publish(); }
  async asset(args) {
    const proposal = args.proposalId ? this.proposals.get(args.proposalId) : null;
    if (proposal && (proposal.source !== this.current() || !['ready', 'opening'].includes(proposal.state))) throw failure('conflict', '生成预览已变化');
    const context = proposal ? proposal.context : this.current();
    if (args.id && args.id !== this.current().id) throw failure('conflict', '资产工程已切换');
    if (!/^sha256:[a-f0-9]{64}$/.test(args.hash || '') && !/^[a-f0-9]{64}$/.test(args.hash || '')) throw failure('invalid_arguments', '资产摘要无效');
    const { handle } = this.native.invoke('maker', 'openAsset', context.handle, { schemaVersion: 1, sourceRevision: context.raw.revision, assetHash: args.hash });
    return this.tasks.read(handle);
  }
  async executeTool(name, args, scope, signal) {
    const context = this.current(); this.guard(context, scope); signal.throwIfAborted();
    if (args.expected_revision !== undefined && args.expected_revision !== scope.revision) throw failure('conflict', '工具使用了过期的工程版本');
    if (name === 'mako__studio__status') return { project_id: context.id, revision: context.raw.revision, selection: context.selection, view: context.view };
    if (name === 'mako__project__scene') {
      if (args.furniture_schema === printModelKind) return this.fdm.grammar;
      if (Object.hasOwn(args, 'furniture_schema') || Object.hasOwn(args, 'schema_property'))
        return furnitureSchema(this.capabilities, args.furniture_schema, args.schema_property);
      const overview = sceneOverview(context.read(), args.detail === true);
      const generators = furnitureDirectory(this.capabilities.scene3d?.parametricFurniture);
      return generators.length ? { ...overview, furniture_generators: generators } : overview;
    }
    if (name === 'mako__project__check') return context.request('check');
    if (name === 'mako__cam__status') return context.cam || { state: 'missing' };
    if (name === 'mako__cam__cancel') { for (const task of this.tasks.pending.values()) if (task.project === context.handle) this.native.invoke('maker', 'cancelTask', task.handle); return { stopping: true }; }
    if (name === 'mako__furniture__generate' && args.params?.print_model) {
      if (args.action === 'edit') throw failure('invalid_arguments', '打印模型请生成新方案，再由用户应用');
      return this.proposals.generate({ model: args.params.print_model }, scope, signal);
    }
    let furniture;
    if (name === 'mako__furniture__generate') {
      furniture = furnitureToolRequest(context, args, scope, this.capabilities);
      if (args.action !== 'edit') return this.proposals.generate(furniture, scope, signal);
    }
    if (name === 'mako__scene__view') {
      const authority = frozenAuthority(scope), selected = authority.selection.nodeId;
      if (authority.view.mode === 'surface' && args.mode !== 'surface') throw failure('permission_denied', '本轮不能离开提交时的板面范围');
      if (args.mode === 'surface' && selected && args.node_id && args.node_id !== selected) throw failure('permission_denied', '板面与提交时选中部件不一致');
      this.view({ mode: args.mode, nodeId: args.node_id, explosion: args.explosion, assemblyStep: args.assembly_step });
      scope.selection = structuredClone(context.selection); scope.view = structuredClone(context.view); return { view: context.view, selection: context.selection };
    }
    return this.mutate({}, async current => {
      if (name === 'mako__project__apply') {
        if (args.ink) { if (args.ink.id) assertObjectScope(current, scope, args.ink.id); return this.ink.store(current, args.ink, { signal, scope }); }
        if (args.text !== undefined || args.object_id) {
          if (args.object_id) assertObjectScope(current, scope, args.object_id);
          else if (frozenAuthority(scope).selection.objectId) throw failure('permission_denied', '请使用提交时选中文字的 object_id');
          const result = await this.artwork.text(current, args, { signal, scope });
          return { revision: current.raw.revision, sceneObjectId: result.sceneObjectId };
        }
        const allowed = new Set(['setObjectTransform', 'setObjectBorder', 'replacePath', 'offsetPath', 'setRoundedRectangleGeometry', 'adoptRoundedRectangle', 'translateObjects']);
        if (!Array.isArray(args.edits) || !args.edits.length || args.edits.some(e => !allowed.has(e.kind))) throw failure('permission_denied', '此编辑需要专用 SDK 工具或界面确认');
        for (const edit of args.edits) for (const id of edit.kind === 'translateObjects' ? edit.ids || [] : [edit.id]) assertObjectScope(current, scope, id);
        for (const edit of args.edits) if (['translateObjects', 'setObjectTransform'].includes(edit.kind))
          this.batchArtwork.objects(current, edit.kind === 'translateObjects' ? edit.ids : [edit.id]);
        return current.apply(args.edits, { expectedRevision: scope.revision });
      }
      if (name === 'mako__project__history') {
        if (args.action === 'save') return current.request('save');
        await current.history.replay(args.action === 'undo'); return { revision: current.raw.revision };
      }
      if (furniture) {
        const { generator, designId, partCount } = current.request('generateFurniture', furniture,
          { history: true, expectedRevision: scope.revision });
        return { revision: current.raw.revision, generator, designId, partCount };
      }
      if (name === 'mako__project__checkout') return current.request('checkout');
      if (name === 'mako__project__refresh') return current.request('refresh', { workspaceBaseToken: args.workspace_base_token }, { history: true });
      if (name === 'mako__image__trace') { assertObjectScope(current, scope, args.object_id); return this.artwork.trace(current, args, { signal, scope }); }
      if (name === 'mako__image__import') {
        const path = this.assets.get(args.asset_id); if (!path) throw failure('permission_denied', '请先通过系统选择器选择图片');
        return this.artwork.image(current, { path, widthMm: args.width_mm, heightMm: args.height_mm }, { signal, scope });
      }
      if (name === 'mako__cam__generate') {
        const layout = current.raw.scene.layers?.map(layer => layer.cavoFurnitureLayout).find(Boolean);
        if (args.kind === 'table_router' || (args.kind === 'box_virtual' && layout?.generator?.id === 'single-sheet-table'))
          throw failure('invalid_arguments', '请在加工面板设置单板桌的刀具、板厚、分层与连接桥，再生成预览');
        if (!['box_virtual', 'nameplate', 'selected_surface', 'glass_points'].includes(args.kind))
          throw failure('invalid_arguments', '未指定有效的加工预览类型');
        const mode = current.view.mode;
        if (frozenAuthority(scope).view.mode === 'surface' && args.kind !== 'selected_surface')
          throw failure('permission_denied', '本轮加工预览仅限提交时选中的板面');
        if (args.kind === 'selected_surface' && (mode !== 'surface' || (args.node_id && args.node_id !== current.selection.nodeId)))
          throw failure('permission_denied', '加工预览需要当前板面及对应部件');
        return this.generateCam(current, { kind: args.kind, nodeId: args.node_id }, signal);
      }
      throw failure('unavailable', `尚未接通的宿主工具：${name}`);
    }, { scope, signal });
  }
  generateCam(context, args, signal) { return this.camService.generate(context, args, signal); }
  async shutdown() { await this.fdm.shutdown(); await this.tasks.shutdown(); await this.proposals.shutdown(); for (const context of this.contexts.values()) this.native.invoke('maker', 'releaseProject', context.handle); this.contexts.clear(); }
}
