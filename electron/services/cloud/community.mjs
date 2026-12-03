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
  async cover({ id, sha256, size_bytes, mime_type }, signal) {
    if (typeof id !== 'string' || !id || id.length > 128 || !/^[a-f0-9]{64}$/.test(sha256 || '')
      || !Number.isSafeInteger(size_bytes) || size_bytes <= 0 || size_bytes > 16 * 1024 * 1024
      || !['image/png', 'image/jpeg'].includes(mime_type))
      throw failure('invalid_arguments', '封面标识或格式无效');
    const bytes = await this.downloadPublicArtifact(id, { kind: 'thumbnail', sha256, size_bytes, mime_type }, signal);
    const signature = mime_type === 'image/png' ? Buffer.from('89504e470d0a1a0a', 'hex') : Buffer.from('ffd8ff', 'hex');
    if (!bytes.subarray(0, signature.length).equals(signature)) throw failure('failed', '社区封面字节与格式不一致');
    return { src: `data:${mime_type};base64,${bytes.toString('base64')}` };
  }
  async downloadPublicArtifact(id, expected, signal) {
    const { kind, sha256, size_bytes, mime_type, format_version } = expected;
    if (!/^[a-f0-9]{64}$/.test(sha256 || '') || !Number.isSafeInteger(size_bytes) || size_bytes <= 0 || size_bytes > 256 * 1024 * 1024)
      throw failure('failed', '社区产物大小或摘要无效');
    const result = await this.tool('work.artifact_download', { work_id: id, artifact_kind: kind, artifact_sha256: sha256 }, signal);
    const artifact = result.artifact;
    if (result.work_id !== id || artifact?.kind !== kind || artifact.sha256 !== sha256 || artifact.size_bytes !== size_bytes
      || artifact.mime_type !== mime_type || artifact.format_version !== format_version || !(Date.parse(result.download?.expires_at) > Date.now()))
      throw failure('failed', '社区下载票据与作品不一致');
    return this.assets.readSignedDownload(artifact, result.download, signal, this.account.config.communityMcp);
  }
  async detail(id, signal) {
    if (typeof id !== 'string' || !id || id.length > 128) throw failure('invalid_arguments', '作品标识无效');
    const result = await this.tool('work.get', { work_id: id }, signal);
    if (result.work_id !== id || !Array.isArray(result.artifacts)) throw failure('failed', '社区返回的作品与请求不一致');
    return result;
  }
  async open(id, signal, options = {}) {
    const w = this.workspace;
    if (w.workflowLocked || w.agentBusy?.() || w.hasWork()) throw failure('conflict', '请先结束当前操作');
    const detail = await this.detail(id, signal);
    if (detail.support === 'asset') return this.openModel(detail, options, signal);
    const artifact = detail.artifacts.find(a => a.kind === 'project' && a.mime_type === 'application/zip' && Number.isInteger(a.format_version));
    if (!artifact) throw failure('unavailable', '此作品没有可编辑的 SDK 工程归档');
    const bytes = await this.downloadPublicArtifact(id, artifact, signal);
    const root = join(this.storageRoot, 'projects', randomUUID()), path = join(this.storageRoot, 'transfers', `${randomUUID()}.zip`);
    await mkdir(join(this.storageRoot, 'transfers'), { recursive: true }); await writeFile(path, bytes, { mode: 0o600, flag: 'wx' });
    try { await w.tasks.run(0, 'startImportArchive', { schemaVersion: 1, archive: path, root }, undefined, { signal, consume: (_task, poll) => poll }); return await w.open(root); }
    finally { await rm(path, { force: true }); }
  }
  async openModel(detail, options, signal) {
    const models = detail.artifacts.filter(a => a.kind === 'model'), artifact = models[0], w = this.workspace;
    if (models.length !== 1 || detail.artifacts.length !== 2 || detail.artifacts.filter(a => a.kind === 'thumbnail').length !== 1
      || !['model/gltf-binary', 'model/gltf+json'].includes(artifact.mime_type) || Object.hasOwn(artifact, 'format_version'))
      throw failure('unavailable', '此素材没有唯一可导入的 glTF 模型');
    if (options.artifactHash !== artifact.sha256) throw failure('conflict', '素材已变化，请重新选择作品');
    const bytes = await this.downloadPublicArtifact(detail.work_id, artifact, signal), root = join(this.storageRoot, 'projects', randomUUID());
    const context = await w.openContext(root, true); let activated = false;
    try {
      await w.models.import(context, { name: artifact.mime_type === 'model/gltf-binary' ? 'community.glb' : 'community.gltf', mode: options.mode || 'strict' }, signal, bytes);
      signal?.throwIfAborted(); context.apply([{ kind: 'setProjectTitle', title: String(detail.title || '社区模型素材').slice(0, 160) }]); context.request('save');
      await w.remember(context); w.contexts.set(context.id, context); w.activeId = context.id; activated = true; w.publish(); return w.snapshot();
    } finally {
      if (!activated) {
        if (w.tasks.hasPending(context.handle)) { w.contexts.set(context.id, context); w.publish(); }
        else { w.native.invoke('maker', 'releaseProject', context.handle); await rm(root, { recursive: true, force: true }); }
      }
    }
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
