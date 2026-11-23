import { randomUUID } from 'node:crypto';
import { mkdir, readFile, rm, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { failure } from '../workspace/tasks.mjs';

export class CommunityService {
  constructor({ account, assets, workspace, storageRoot }) { Object.assign(this, { account, assets, workspace, storageRoot }); this.publications = new Map(); }
  async tool(name, args, signal) { if (!this.account.community) throw failure('unavailable', '尚未配置社区服务'); return this.account.community.call(name, args, signal); }
  async list({ offset = 0, limit = 24 } = {}, signal) {
    if (!Number.isSafeInteger(offset) || offset < 0 || !Number.isSafeInteger(limit) || limit < 1 || limit > 50) throw failure('invalid_arguments', '分页参数无效');
    const result = await this.tool('work.list', { offset, limit }, signal);
    if (!Array.isArray(result.items) || result.items.length > limit || result.items.some(item => typeof item.work_id !== 'string' || !item.work_id)) throw failure('failed', '社区列表无效');
    return { items: result.items, nextOffset: offset + result.items.length, hasMore: result.items.length === limit };
  }
  async detail(id, signal) {
    if (typeof id !== 'string' || !id || id.length > 128) throw failure('invalid_arguments', '作品标识无效');
    const result = await this.tool('work.get', { work_id: id }, signal);
    if (result.work_id !== id || !Array.isArray(result.artifacts)) throw failure('failed', '社区返回的作品与请求不一致');
    return result;
  }
  async open(id, signal) {
    const w = this.workspace;
    if (w.workflowLocked || w.agentBusy?.() || [...w.contexts.values()].some(c => c.busy)) throw failure('conflict', '请先结束当前操作');
    const detail = await this.detail(id, signal), artifact = detail.artifacts.find(a => a.kind === 'project' && a.mime_type === 'application/zip' && Number.isInteger(a.format_version));
    if (!artifact) throw failure('unavailable', '此作品没有可编辑的 SDK 工程归档');
    const bytes = await this.assets.download(artifact, signal);
    const root = join(this.storageRoot, 'projects', randomUUID()), path = join(this.storageRoot, 'transfers', `${randomUUID()}.zip`);
    await mkdir(join(this.storageRoot, 'transfers'), { recursive: true }); await writeFile(path, bytes, { mode: 0o600, flag: 'wx' });
    try { await w.tasks.run(0, 'startImportArchive', { schemaVersion: 1, archive: path, root }, undefined, { signal, consume: (_task, poll) => poll }); return await w.open(root); }
    finally { await rm(path, { force: true }); }
  }
  async publish(context, input, signal) {
    if (!input.title?.trim()) throw failure('invalid_arguments', '请输入作品名称');
    const w = this.workspace, frozen = { id: context.id, epoch: context.epoch, revision: context.raw.revision }, account = this.account.token();
    const key = `${context.id}:${context.epoch}:${frozen.revision}:${this.account.session.userId}:${input.title}:${input.description || ''}`;
    let publication = this.publications.get(key);
    if (!publication) { publication = { id: randomUUID(), artifacts: null }; this.publications.set(key, publication); }
    if (publication.result) return publication.result;
    if (!publication.artifacts) {
      const metadata = context.raw.cover;
      if (context.raw.dirty || metadata?.state !== 'current') throw failure('unavailable', '请先保存工程并选择 PNG 作品封面');
      const cover = await w.tasks.read(w.native.invoke('maker', 'openCover', context.handle, { schemaVersion: 1, sourceHeadToken: metadata.sourceHeadToken, imageHash: metadata.imageHash }).handle, 16 * 1024 * 1024);
      if (!cover.subarray(0, 8).equals(Buffer.from([137,80,78,71,13,10,26,10]))) throw failure('unavailable', '请先选择一张真实 PNG 作品封面');
      const path = join(this.storageRoot, 'transfers', `${randomUUID()}.zip`); await mkdir(join(this.storageRoot, 'transfers'), { recursive: true });
      try {
        await w.tasks.run(context.handle, 'startExportArchive', { schemaVersion: 1, destination: path }, undefined, { signal, consume: (_task, poll) => poll });
        w.guard(context, frozen); signal?.throwIfAborted();
        const bytes = await readFile(path);
        const project = await this.assets.upload(bytes, 'application/zip', { kind: 'project', formatVersion: context.raw.formatVersion, signal });
        const thumbnail = await this.assets.upload(cover, 'image/png', { kind: 'thumbnail', signal });
        publication.artifacts = [project, thumbnail];
      } finally { await rm(path, { force: true }); }
    }
    w.guard(context, frozen); signal?.throwIfAborted(); if (account !== this.account.token()) throw failure('conflict', '发布账户已变化');
    const result = await this.tool('work.publish', { token: account, title: input.title.trim(), description: input.description || '', artifacts: publication.artifacts, client_publish_id: publication.id }, signal);
    if (typeof result.work_id !== 'string' || !result.work_id) throw failure('failed', '发布未返回作品标识，可使用同一请求重试');
    publication.result = { workId: result.work_id, published: true }; return publication.result;
  }
}
