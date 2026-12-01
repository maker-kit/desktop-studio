import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';

export const cloudConfig = { userMcp: 'https://cloud.invalid/user', communityMcp: 'https://cloud.invalid/community', iotOrigin: 'https://cloud.invalid', assetOrigin: 'https://cloud.invalid', sessionOnly: true };
export function cloudFixture() {
  const objects = new Map(), publications = new Map(), calls = []; let objectId = 0;
  const cameras = [{ camera_id: 'camera-test-1', device_id: 'simulated-1', status: 'active', binding_revision: 'binding-test-1',
    capabilities: { capture_still: true, content_types: ['image/jpeg'], max_width_px: 1920, max_height_px: 1080 },
    profile: { workspace_id: 'bed-main', width_mm: 500, height_mm: 300, origin: 'device_profile', axes: 'device_profile', device_config_revision: 'sim-config-v1' } }];
  const userId = 'local-test-user', name = 'contract', password = 'test-only-password';
  const token = `${Buffer.from(JSON.stringify({ alg: 'EdDSA' })).toString('base64url')}.${Buffer.from(JSON.stringify({ sub: userId, exp: Math.floor(Date.now() / 1000) + 3600 })).toString('base64url')}.test-signature`;
  const response = (value, status = 200) => new Response(value === undefined ? null : JSON.stringify(value), { status, headers: { 'Content-Type': 'application/json', 'Mcp-Session-Id': 'contract-session' } });
  const fetchImpl = async (input, options) => {
    const url = new URL(input), headers = new Headers(options.headers); calls.push({ url: url.href, method: options.method });
    if (url.hostname === 'objects.invalid') {
      assert.equal(headers.has('Authorization'), false); const key = url.pathname.slice(1);
      if (options.method === 'PUT') { objects.set(key, Buffer.from(options.body)); return new Response(null, { status: 200 }); }
      return new Response(objects.get(key), { status: 200 });
    }
    assert.equal(url.hostname, 'cloud.invalid');
    const body = options.body === undefined ? undefined : JSON.parse(options.body);
    if (url.pathname === '/user' || url.pathname === '/community') {
      if (body.method === 'notifications/initialized') return new Response(null, { status: 202 });
      let result;
      if (body.method === 'initialize') result = { protocolVersion: '2025-11-25' };
      else {
        const args = body.params.arguments;
        switch (body.params.name) {
          case 'account.register': result = { user_id: userId }; break;
          case 'account.login': assert.equal(args.password, password); result = { user_id: userId, token }; break;
          case 'account.get_profile': assert.equal(args.token, token); result = { user_id: userId, name }; break;
          case 'work.list': result = { items: [...publications.values()].slice(args.offset, args.offset + args.limit)
            .map(({ artifacts, ...item }) => ({ ...item, thumbnail: artifacts.find(artifact => artifact.kind === 'thumbnail') })) }; break;
          case 'work.artifact_download': {
            assert.equal(headers.has('Authorization'), false);
            const publication = [...publications.values()].find(p => p.work_id === args.work_id);
            const match = publication?.artifacts.find(artifact => artifact.kind === args.artifact_kind && artifact.sha256 === args.artifact_sha256);
            assert.ok(match);
            const { url, ...artifact } = match;
            result = { work_id: args.work_id, artifact, download: { method: 'GET', url: `https://objects.invalid/${url.slice('cavo-object:'.length)}?signed=fixed`, expires_at: new Date(Date.now() + 300000).toISOString() } };
            break;
          }
          case 'work.get': result = [...publications.values()].find(p => p.work_id === args.work_id); break;
          case 'work.publish': {
            assert.equal(args.token, token); assert.equal(args.artifacts.length, 2);
            if (!publications.has(args.client_publish_id)) publications.set(args.client_publish_id, { ...args, token: undefined, work_id: `work-${publications.size + 1}` });
            result = { work_id: publications.get(args.client_publish_id).work_id }; break;
          }
          default: throw new Error('Unexpected test MCP tool');
        }
        result = { structuredContent: result };
      }
      return response({ jsonrpc: '2.0', id: body.id, result });
    }
    if (url.pathname === '/v1/device-list') { assert.equal(body.token, token); return response({ devices: [{ device_id: 'simulated-1', device_name: 'Fixed contract device', lifecycle: 'active', claim_state: 'ready', provisioning_state: 'ready', presence: 'online' }] }); }
    if (url.pathname === '/v1/device-app-enrollments' || url.pathname === '/v1/device-claims') {
      assert.equal(body.token, token); assert.match(body.app_id, /^electron-/); assert.equal(body.app_secret.length, 43);
      return response({ device_id: body.device_id, claim_state: 'ready', broker: { endpoint: 'mqtts://broker.invalid', username: `app:${body.app_id}`, publish_topic: `app/${body.app_id}/send`, subscribe_topic: `app/${body.app_id}/recv` } });
    }
    assert.equal(headers.get('Authorization'), `Bearer ${token}`);
    if (url.pathname === '/v1/devices/simulated-1/cameras') { assert.equal(options.method, 'GET'); return response({ cameras }); }
    if (url.pathname === '/v1/photos/complete') {
      const bytes = objects.get(body.image_id); assert.ok(bytes);
      assert.equal(bytes.length, body.size_bytes); assert.equal(createHash('sha256').update(bytes).digest('hex'), body.sha256);
      return response({ ...body, status: 'ready' });
    }
    if (url.pathname === '/v1/files/uploads') {
      const key = `owners/${createHash('sha256').update(userId).digest('hex')}/${(++objectId).toString(16).padStart(32, '0')}`;
      return response({ method: 'PUT', object_key: key, url: `https://objects.invalid/${key}?signed=fixed`, headers: { 'Content-Type': body.content_type }, expires_at: new Date(Date.now() + 300000).toISOString() });
    }
    if (url.pathname === '/v1/files/downloads') return response({ method: 'GET', url: `https://objects.invalid/${body.object_key}?signed=fixed` });
    throw new Error('Unexpected test HTTP path');
  };
  const saved = new Map(), secureStore = async (operation, key, value) => {
    if (operation === 'write') saved.set(key, structuredClone(value)); if (operation === 'remove') saved.delete(key); return saved.get(key) || null;
  };
  return { fetchImpl, secureStore, objects, publications, calls, cameras, credentials: { name, password }, token };
}

export class FixedDeviceTransport {
  constructor() { this.sent = []; this.sequence = 0; this.runtime = 'runtime-test-1'; this.deviceSeq = 0; this.simulated = true; this.phase = 'empty'; this.jobId = ''; }
  connect(access) { this.access = access; this.closed = false; }
  close() { this.closed = true; }
  send(method, params) {
    const id = ++this.sequence; this.sent.push({ id, method, params });
    if (method === 'device.device.get_status') queueMicrotask(() => { this.ack(id, { accepted: 'get_status' }); this.job(this.phase, this.jobId); this.position('unhomed'); });
    return id;
  }
  ack(id, value) { this.session.receive({ type: 'response', request_id: id, response: { ok: value } }); }
  ackLast(value) { this.ack(this.sent.at(-1).id, value); }
  job(phase, jobId = this.jobId, extra = {}) {
    this.phase = phase; this.jobId = jobId;
    this.session.receive({ type: 'event', method: 'device.job.state', params: { runtime_id: this.runtime, device_seq: ++this.deviceSeq, simulated: this.simulated, phase, job_id: jobId, ...extra } });
  }
  position(homing) { this.session.receive({ type: 'event', method: 'device.jog.position', params: { runtime_id: this.runtime, device_seq: ++this.deviceSeq, homing } }); }
}
