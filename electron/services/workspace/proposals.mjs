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
  async generate(args, scope, signal) {
    const workspace = this.workspace, source = workspace.current();
    workspace.guard(source, scope);
    if (workspace.contextBusy(source) || workspace.workflowLocked) throw failure('conflict', '当前工程正在执行操作');
    source.busy = true;
    const id = randomUUID(), frozen = { id: source.id, epoch: source.epoch, revision: source.raw.revision };
    const entry = { id, source, frozen, state: 'generating', title: args.design ? '规则盒方案' : '单板桌方案' };
    this.entries.set(id, entry); source.proposal = this.summary(entry); workspace.publish();
    try {
      await mkdir(join(workspace.storageRoot, 'candidates'), { recursive: true });
      signal?.throwIfAborted(); workspace.guard(source, frozen);
      entry.root = await mkdtemp(join(workspace.storageRoot, 'candidates', 'proposal-'));
      entry.context = await workspace.openContext(entry.root, true);
      signal?.throwIfAborted(); workspace.guard(source, frozen);
      const generated = entry.context.request('generateFurniture', args.design ? { design: args.design } : { params: args.params });
      entry.context.apply([{ kind: 'setProjectTitle', title: entry.title }]);
      signal?.throwIfAborted(); workspace.guard(source, frozen);
      entry.context.request('save');
      entry.state = 'ready'; entry.partCount = generated.partCount;
      source.proposal = this.summary(entry);
      workspace.publish();
      return { proposal_id: id, state: 'ready', source_revision: frozen.revision, opens_new_project: true,
        partCount: entry.partCount, summary: '独立方案已在画布预览，等待用户应用或拒绝' };
    } catch (error) {
      entry.state = signal?.aborted ? 'discarded' : 'error'; entry.message = error.message;
      source.proposal = this.summary(entry);
      workspace.publish(); throw error;
    } finally { source.busy = false; workspace.publish(); }
  }
  summary(entry) {
    return { id: entry.id, title: entry.title, state: entry.state, sourceRevision: entry.frozen.revision,
      partCount: entry.partCount, message: entry.message || (entry.state === 'ready' ? '生成预览 · 尚未应用' : entry.state) };
  }
  async apply(id) {
    const workspace = this.workspace, entry = this.get(id);
    if (entry.state === 'opened') throw failure('conflict', '该方案已经应用');
    if (entry.state !== 'ready') throw failure('conflict', '该方案当前无法应用');
    workspace.guard(entry.source, entry.frozen);
    if (workspace.contextBusy(entry.source) || workspace.workflowLocked || workspace.agentBusy?.()) throw failure('conflict', '请等待当前操作结束后应用');
    entry.state = 'opening'; entry.source.busy = true;
    let context, destination;
    try {
      destination = join(workspace.storageRoot, 'projects', randomUUID());
      await mkdir(join(workspace.storageRoot, 'projects'), { recursive: true });
      await copyProject(entry.root, destination);
      workspace.guard(entry.source, entry.frozen);
      context = await workspace.openContext(destination, false);
      workspace.guard(entry.source, entry.frozen);
      await workspace.adoptConversation?.(entry.source, context);
      await workspace.remember(context);
      workspace.contexts.set(context.id, context);
      workspace.activeId = context.id;
      entry.state = 'opened'; entry.source.proposal = this.summary(entry); context.proposal = this.summary(entry);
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
    entry.state = 'discarded'; entry.source.proposal = this.summary(entry);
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
