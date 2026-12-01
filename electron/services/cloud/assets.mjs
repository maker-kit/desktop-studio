import { createHash } from 'node:crypto';
import { failure } from '../workspace/tasks.mjs';
import { localHost, ownInterfaceHost } from './http.mjs';

const digest = bytes => createHash('sha256').update(bytes).digest('hex');
export class AssetService {
  constructor(account) { this.account = account; }
  async ticket(path, body, signal, method = 'POST') {
    const a = this.account;
    if (!a.config.assetOrigin) throw failure('unavailable', '尚未配置对象存储服务');
    return (await a.http.request(new URL(path, a.config.assetOrigin), { body, signal, method, headers: { Authorization: `Bearer ${a.token()}` } })).value;
  }
  signed(ticket, method, publicOrigin) {
    let url; try { url = new URL(ticket.url); } catch { throw failure('failed', '对象存储票据地址无效'); }
    const origin = publicOrigin ?? this.account.config.assetOrigin;
    const developmentHost = (publicOrigin ? ownInterfaceHost : localHost)(url.hostname);
    if (ticket.method !== method || url.username || url.password || url.hash || (url.protocol !== 'https:'
      && !(url.protocol === 'http:' && developmentHost && origin && new URL(origin).protocol === 'http:')))
      throw failure('failed', '对象存储票据方式或安全来源无效');
    return url;
  }
  objectKey(value) { if (!/^owners\/[a-f0-9]{64}\/[a-f0-9]{32}$/.test(value || '')) throw failure('failed', '对象存储标识无效'); return value; }
  async uploadTicket(mime, signal) {
    const ticket = await this.ticket('/v1/files/uploads', { content_type: mime }, signal);
    this.signed(ticket, 'PUT'); this.objectKey(ticket.object_key);
    const headers = {};
    for (const [name, value] of Object.entries(ticket.headers || {})) {
      if (!/^(content-type|content-md5|x-amz-[a-z0-9-]+|x-oss-[a-z0-9-]+)$/i.test(name) || typeof value !== 'string' || /[\r\n]/.test(value)) throw failure('failed', '上传票据包含不支持的请求头');
      headers[name] = value;
    }
    return { ...ticket, headers };
  }
  async upload(bytes, mime, { kind = 'job', formatVersion, signal } = {}) {
    if (!bytes?.length || bytes.length > 256 * 1024 * 1024) throw failure('invalid_arguments', '上传产物为空或超过 256 MiB');
    const ticket = await this.uploadTicket(mime, signal);
    const url = this.signed(ticket, 'PUT'), key = this.objectKey(ticket.object_key), headers = {};
    Object.assign(headers, ticket.headers);
    // Account bearer credentials only go to the configured ticket service.
    await this.account.http.request(url, { method: 'PUT', body: bytes, headers, raw: true, signal, limit: 1024 * 1024, timeoutMs: 60000 });
    return { url: `cavo-object:${key}`, kind, mime_type: mime, sha256: digest(bytes), size_bytes: bytes.length, ...(formatVersion && { format_version: formatVersion }) };
  }
  async downloadTicket(artifact, signal) {
    const key = this.objectKey(String(artifact.url || '').replace(/^cavo-object:/, ''));
    const ticket = await this.ticket('/v1/files/downloads', { object_key: key }, signal);
    this.signed(ticket, 'GET'); return ticket;
  }
  async download(artifact, signal) {
    if (!/^[a-f0-9]{64}$/.test(artifact.sha256 || '') || !Number.isSafeInteger(artifact.size_bytes) || artifact.size_bytes <= 0 || artifact.size_bytes > 256 * 1024 * 1024)
      throw failure('failed', '社区产物大小或摘要无效');
    const ticket = await this.downloadTicket(artifact, signal);
    return this.readSignedDownload(artifact, ticket, signal);
  }
  async readSignedDownload(artifact, ticket, signal, publicOrigin) {
    const bytes = (await this.account.http.request(this.signed(ticket, 'GET', publicOrigin), { method: 'GET', raw: true, signal, limit: artifact.size_bytes, timeoutMs: 60000 })).value;
    if (bytes.length !== artifact.size_bytes || digest(bytes) !== artifact.sha256) throw failure('failed', '社区产物完整性验证失败，未导入工程');
    return bytes;
  }
}
