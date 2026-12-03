import { randomUUID } from 'node:crypto';
import { cp, mkdir, mkdtemp, rm, lstat } from 'node:fs/promises';
import { basename, join } from 'node:path';
import { failure } from './tasks.mjs';

export async function copyProject(source, destination) {
  await cp(source, destination, { recursive: true, errorOnExist: true, force: false,
    filter: async path => {
      if (['workspace', '.git'].includes(basename(path))) return false;
      if ((await lstat(path)).isSymbolicLink()) throw failure('invalid_arguments', '工程中包含符号链接，无法复制');
      return true;
    } });
}

export class ProposalService {
  constructor(workspace) { this.workspace = workspace; this.entries = new Map(); }
  get(id) {
    const entry = this.entries.get(id);
    if (!entry) throw failure('unavailable', '生成方案不存在');
    return entry;
  }
  assertCurrent(entry) {
    this.workspace.guard(entry.source, entry.frozen);
    if (entry.source.proposal?.id !== entry.id || entry.source.proposalLease !== entry.id)
      throw failure('conflict', '生成方案已被新对话或新候选替代');
  }
  release(entry) {
    if (entry.context && !this.workspace.contextBusy(entry.context)) {
      this.workspace.native.invoke('maker', 'releaseProject', entry.context.handle);
      entry.context = null;
    }
  }
  retire(entry, state, message) {
    entry.state = state; entry.message = message;
    if (entry.source.proposal?.id === entry.id) {
      entry.source.proposal = this.summary(entry); entry.source.proposalLease = null;
    }
    // No release of running SDK tasks. Their owning run must cancel/drain;
    // retained handles are reclaimed after terminal or during shutdown.
    this.release(entry);
    this.workspace.emit({ type: 'agent', payload: { type: 'proposal', projectId: entry.source.id, proposal: this.summary(entry) } });
  }
  invalidate(source, message) {
    for (const entry of this.entries.values()) if (entry.source === source && ['generating', 'ready', 'error'].includes(entry.state))
      this.retire(entry, 'expired', message);
  }
  async generate(args, scope, signal) {
    const workspace = this.workspace, source = workspace.current();
    workspace.guard(source, scope);
    if (workspace.contextBusy(source) || workspace.workflowLocked) throw failure('conflict', '当前工程正在执行操作');
    this.invalidate(source, '已有后续候选，旧候选已过期');
    source.busy = true;
    const id = randomUUID(), frozen = { id: source.id, epoch: source.epoch, revision: source.raw.revision };
    const entry = { id, source, frozen, state: 'generating', kind: args.model ? 'model' : 'furniture', title: args.model ? '打印模型方案' : '家具方案' };
    this.entries.set(id, entry); source.proposalLease = id; source.proposal = this.summary(entry); workspace.publish();
    try {
      await mkdir(join(workspace.storageRoot, 'candidates'), { recursive: true });
      signal?.throwIfAborted(); this.assertCurrent(entry);
      entry.root = await mkdtemp(join(workspace.storageRoot, 'candidates', 'proposal-'));
      entry.context = await workspace.openContext(entry.root, true);
      signal?.throwIfAborted(); this.assertCurrent(entry);
      const generated = args.model ? await workspace.fdm.generate(entry.context, args.model, signal)
        : entry.context.request('generateFurniture', args.design ? { design: args.design } : { params: args.params });
      entry.title = generated.title || { 'finger-joint-box': '规则盒方案', 'single-sheet-table': '单板桌方案',
        'explicit-panel-composition': '板件组合方案' }[generated.generator] || entry.title;
      entry.context.apply([{ kind: 'setProjectTitle', title: entry.title }]);
      signal?.throwIfAborted(); this.assertCurrent(entry);
      entry.context.request('save');
      entry.state = 'ready'; entry.partCount = generated.partCount;
      source.proposal = this.summary(entry);
      workspace.publish();
      return { proposal_id: id, state: 'ready', source_revision: frozen.revision, opens_new_project: true,
        generator: generated.generator, designId: generated.designId, partCount: entry.partCount, ...(args.model ? { sizeMm: generated.sizeMm, parts: generated.parts } : {}), summary: '独立方案已在画布预览，等待用户应用或拒绝' };
    } catch (error) {
      if (entry.state !== 'expired') {
        entry.state = signal?.aborted ? 'discarded' : 'error'; entry.message = error.message;
        if (source.proposalLease === id) source.proposal = this.summary(entry);
      }
      workspace.publish(); throw error;
    } finally { if (['expired', 'discarded', 'error'].includes(entry.state)) this.release(entry); source.busy = false; workspace.publish(); }
  }
  summary(entry) {
    return { id: entry.id, kind: entry.kind, title: entry.title, state: entry.state, sourceRevision: entry.frozen.revision,
      partCount: entry.partCount, message: entry.message || (entry.state === 'ready' ? '生成预览 · 尚未应用' : entry.state) };
  }
  async apply(id) {
    const workspace = this.workspace, entry = this.get(id);
    if (entry.state === 'opened') throw failure('conflict', '该方案已经应用');
    if (entry.state !== 'ready') throw failure('conflict', '该方案当前无法应用');
    this.assertCurrent(entry);
    if (workspace.contextBusy(entry.source) || workspace.workflowLocked || workspace.agentBusy?.()) throw failure('conflict', '请等待当前操作结束后应用');
    entry.state = 'opening'; entry.source.busy = true;
    let context, destination;
    try {
      destination = join(workspace.storageRoot, 'projects', randomUUID());
      await mkdir(join(workspace.storageRoot, 'projects'), { recursive: true });
      await copyProject(entry.root, destination);
      this.assertCurrent(entry);
      context = await workspace.openContext(destination, false);
      this.assertCurrent(entry);
      await workspace.adoptConversation?.(entry.source, context);
      await workspace.remember(context);
      workspace.contexts.set(context.id, context);
      workspace.activeId = context.id;
      entry.state = 'opened'; entry.source.proposalLease = null; entry.source.proposal = this.summary(entry); context.proposal = this.summary(entry);
      this.release(entry);
      workspace.emit({ type: 'conversation_adopted', payload: { sourceId: entry.source.id, targetId: context.id } });
      workspace.publish();
      return workspace.snapshot();
    } catch (error) {
      if (context && !workspace.contexts.has(context.id)) workspace.native.invoke('maker', 'releaseProject', context.handle);
      if (destination && (!context || !workspace.contexts.has(context.id))) await rm(destination, { recursive: true, force: true });
      entry.state = 'ready'; entry.source.proposal = this.summary(entry); throw error;
    } finally { entry.source.busy = false; workspace.publish(); }
  }
  reject(id) {
    const entry = this.get(id);
    if (entry.source !== this.workspace.current() || !['ready', 'error'].includes(entry.state))
      throw failure('conflict', '该方案当前无法拒绝');
    if (entry.source.proposalLease !== id || entry.source.proposal?.id !== id) throw failure('conflict', '生成方案已过期');
    this.retire(entry, 'discarded', '已拒绝生成方案');
    this.workspace.publish(); return this.workspace.snapshot();
  }
  async shutdown() {
    for (const entry of this.entries.values()) {
      if (entry.context) this.workspace.native.invoke('maker', 'releaseProject', entry.context.handle);
      if (entry.root) await rm(entry.root, { recursive: true, force: true });
    }
    this.entries.clear();
  }
}
