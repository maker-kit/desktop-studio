import { networkInterfaces } from 'node:os';
import { failure } from '../workspace/tasks.mjs';

export const localHost = hostname => ['localhost', '127.0.0.1', '[::1]', '::1'].includes(hostname);
// A development object store signs URLs with this machine's own interface address; only used when the configured service itself is plaintext loopback.
export const ownInterfaceHost = hostname => localHost(hostname) || Object.values(networkInterfaces()).flat().some(i => i && i.address === hostname.replace(/^\[|\]$/g, ''));
export function endpoint(value, { origin = false } = {}) {
  let url; try { url = new URL(value); } catch { throw failure('invalid_arguments', '服务地址无效'); }
  if (url.username || url.password || url.hash || url.search || (url.protocol !== 'https:' && !(url.protocol === 'http:' && localHost(url.hostname)))
    || (origin && !['', '/'].includes(url.pathname))) throw failure('invalid_arguments', '服务需要 HTTPS，回环开发地址可使用 HTTP');
  return url;
}
export async function boundedBody(response, limit = 2 * 1024 * 1024) {
  const chunks = []; let size = 0;
  if (!response.body) return Buffer.alloc(0);
  const reader = response.body.getReader();
  try { for (;;) { const { value, done } = await reader.read(); if (done) break; size += value.byteLength; if (size > limit) throw failure('failed', '服务数据超过读取上限'); chunks.push(value); } }
  finally { await reader.cancel().catch(() => {}); }
  return Buffer.concat(chunks, size);
}
export class HttpClient {
  constructor(fetchImpl = fetch) { this.fetch = fetchImpl; }
  async request(url, { method = 'POST', body, headers = {}, signal, limit, raw = false, timeoutMs = 15000 } = {}) {
    const deadline = AbortSignal.timeout(timeoutMs), combined = signal ? AbortSignal.any([signal, deadline]) : deadline;
    try {
      const response = await this.fetch(url, { method, body: body === undefined ? undefined : Buffer.isBuffer(body) ? body : JSON.stringify(body),
        headers: { Accept: 'application/json', ...(Buffer.isBuffer(body) ? {} : { 'Content-Type': 'application/json' }), ...headers }, signal: combined, redirect: 'error' });
      if (!response.ok) throw failure(response.status === 401 || response.status === 403 ? 'permission_denied' : 'unavailable', `服务请求未成功（HTTP ${response.status}）`);
      const bytes = await boundedBody(response, limit);
      return { value: raw ? bytes : bytes.length ? JSON.parse(bytes.toString('utf8')) : {}, headers: response.headers };
    } catch (error) {
      if (signal?.aborted) throw failure('cancelled', '服务请求已停止');
      if (deadline.aborted) throw failure('timeout', '服务请求超时；未确认的操作不会自动重放');
      if (['permission_denied', 'unavailable', 'failed'].includes(error.code)) throw error;
      throw failure('unavailable', '服务连接或响应无效，请检查配置后重试');
    }
  }
}
function rpcEnvelope(bytes, id) {
  const source = bytes.toString('utf8');
  try { const result = JSON.parse(source); if (result.id === id) return result; } catch { /* Streamable HTTP SSE. */ }
  for (const event of source.split(/\r?\n\r?\n/)) {
    const data = event.split(/\r?\n/).filter(line => line.startsWith('data:')).map(line => line.slice(5).replace(/^ /, '')).join('\n');
    try { const result = JSON.parse(data); if (result.id === id) return result; } catch { /* Ignore other SSE events. */ }
  }
  throw failure('failed', '服务没有返回匹配的 JSON-RPC 响应');
}
export class McpClient {
  constructor(url, http) { this.url = endpoint(url); this.http = http; this.sequence = 0; }
  async rpc(method, params, signal, notification = false) {
    const id = notification ? undefined : ++this.sequence;
    const result = await this.http.request(this.url, { body: { jsonrpc: '2.0', ...(id && { id }), method, params }, raw: true, signal,
      headers: { Accept: 'application/json, text/event-stream', ...(this.session && { 'Mcp-Session-Id': this.session }), ...(this.version && { 'MCP-Protocol-Version': this.version }) } });
    this.session = result.headers.get('mcp-session-id') || this.session;
    if (notification) return {};
    const envelope = rpcEnvelope(result.value, id);
    if (envelope.jsonrpc !== '2.0' || envelope.error || !envelope.result) throw failure('failed', '服务拒绝了工具请求');
    return envelope.result;
  }
  async initialize(signal) {
    if (this.version) return;
    const result = await this.rpc('initialize', { protocolVersion: '2025-11-25', capabilities: {}, clientInfo: { name: 'cavo-electron', version: '0.1.0' } }, signal);
    if (typeof result.protocolVersion !== 'string' || !/^\d{4}-\d{2}-\d{2}$/.test(result.protocolVersion)) throw failure('failed', '服务协议版本无效');
    this.version = result.protocolVersion; await this.rpc('notifications/initialized', {}, signal, true);
  }
  async call(name, args, signal) {
    await this.initialize(signal);
    const result = await this.rpc('tools/call', { name, arguments: args }, signal);
    if (result.isError) throw failure('permission_denied', '服务拒绝操作，请核对账户、权限或输入');
    if (result.structuredContent && typeof result.structuredContent === 'object') return result.structuredContent;
    for (const item of result.content || []) if (item.type === 'text') { try { const value = JSON.parse(item.text); if (value && typeof value === 'object') return value; } catch { /* Never expose arbitrary remote messages or echoed secrets. */ } }
    throw failure('failed', '服务工具结果缺少结构化数据');
  }
}
