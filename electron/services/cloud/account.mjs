import { createHash, randomBytes } from 'node:crypto';
import { HttpClient, McpClient, endpoint, localHost } from './http.mjs';
import { failure } from '../workspace/tasks.mjs';

const validId = value => typeof value === 'string' && /^[A-Za-z0-9._:-]{1,128}$/.test(value);
const validIdentity = identity => validId(identity?.app_id)
  && /^[A-Za-z0-9_-]{43}$/.test(identity.app_secret || '');
function claims(token, id) {
  try {
    const parts = token.split('.'), header = JSON.parse(Buffer.from(parts[0], 'base64url')), data = JSON.parse(Buffer.from(parts[1], 'base64url'));
    if (parts.length === 3 && validId(id) && header.alg === 'EdDSA' && data.sub === id && Number.isSafeInteger(data.exp) && data.exp > Date.now() / 1000) return data;
  } catch { /* Decode only for binding/expiry; authentication belongs to service. */ }
  throw failure('permission_denied', '登录状态无效或已过期，请重新登录');
}
export class AccountService {
  constructor({ config = {}, secureStore, changed = () => {}, fetchImpl }) {
    this.http = new HttpClient(fetchImpl); this.store = secureStore; this.changed = changed; this.configure(config); this.devices = []; this.busy = false;
  }
  configure(config) {
    const next = {};
    for (const key of ['userMcp', 'communityMcp', 'iotOrigin', 'assetOrigin']) if (config[key]) next[key] = endpoint(config[key], { origin: key.endsWith('Origin') }).href;
    this.config = next; this.sessionOnly = config.sessionOnly === true; this.session = null; this.identity = null; this.devices = [];
    this.user = next.userMcp ? new McpClient(next.userMcp, this.http) : null;
    this.community = next.communityMcp ? new McpClient(next.communityMcp, this.http) : null;
    this.changed(); return this.public();
  }
  public() {
    const authenticated = Boolean(this.session && this.session.exp > Date.now() / 1000);
    return { config: { ...this.config, sessionOnly: this.sessionOnly }, authenticated, userId: authenticated ? this.session.userId : '',
      name: authenticated ? this.session.name : '', devices: this.devices || [], busy: Boolean(this.busy), identityReady: Boolean(this.identity), sessionOnly: this.sessionOnly };
  }
  key() { return createHash('sha256').update(`cavo-electron-v1\n${JSON.stringify(this.config)}`).digest('hex'); }
  token() { if (!this.session) throw failure('permission_denied', '请先登录账户'); claims(this.session.token, this.session.userId); return this.session.token; }
  async save() {
    if (this.sessionOnly) return;
    if (!this.store) throw failure('unavailable', '安全凭据存储不可用；可明确选择仅本次会话');
    await this.store('write', this.key(), { version: 1, session: this.session, identity: this.identity });
  }
  async run(action) {
    if (this.busy) throw failure('conflict', '账户操作尚未结束'); this.busy = true; this.changed();
    try { return await action(); } finally { this.busy = false; this.changed(); }
  }
  async login({ name, password, register = false }, signal) {
    return this.run(async () => {
      if (!this.user || !name?.trim() || !password) throw failure('invalid_arguments', '请配置账户服务并填写账号密码');
      const previous = this.session && { session: this.session, identity: this.identity };
      this.session = null; this.identity = null; this.devices = [];
      if (register) { const result = await this.user.call('account.register', { name: name.trim(), password }, signal); if (!validId(result.user_id)) throw failure('failed', '账户注册结果无效'); }
      const result = await this.user.call('account.login', { name: name.trim(), password }, signal), data = claims(result.token, result.user_id);
      // A fresh service login can bind the saved App identity even when the previous JWT has expired.
      const saved = !this.sessionOnly && this.store ? await this.store('read', this.key()) : null;
      const sameUser = entry => entry?.session?.userId === result.user_id && validIdentity(entry.identity);
      const identity = saved?.version === 1 && sameUser(saved) ? saved.identity
        : sameUser(previous) ? previous.identity : null;
      this.session = { token: result.token, userId: result.user_id, name: name.trim(), exp: data.exp };
      this.identity = identity;
      try { await this.save(); } catch (error) { this.session = null; this.identity = null; throw error; }
      return this.public();
    });
  }
  async restore(signal) {
    return this.run(async () => {
      if (!this.user || this.sessionOnly || !this.store) throw failure('unavailable', '当前未启用持久安全凭据');
      const saved = await this.store('read', this.key());
      if (!saved?.session || saved.version !== 1) throw failure('unavailable', '没有已保存的 Electron 登录');
      const data = claims(saved.session.token, saved.session.userId), profile = await this.user.call('account.get_profile', { token: saved.session.token }, signal);
      if (profile.user_id !== saved.session.userId || typeof profile.name !== 'string') throw failure('permission_denied', '已保存登录与服务账户不一致');
      this.session = { ...saved.session, name: profile.name, exp: data.exp };
      if (saved.identity) {
        if (!validIdentity(saved.identity)) throw failure('failed', '已保存 Electron 设备身份无效');
        this.identity = saved.identity;
      }
      return this.public();
    });
  }
  async logout() { if (!this.sessionOnly && this.store) await this.store('remove', this.key()); this.session = null; this.identity = null; this.devices = []; this.changed(); return this.public(); }
  async ensureIdentity() {
    if (!this.identity) {
      this.identity = { app_id: `electron-${randomBytes(16).toString('hex')}`, app_secret: randomBytes(32).toString('base64url') };
      try { await this.save(); } catch (error) { this.identity = null; throw error; }
    }
    return this.identity;
  }
  async iot(path, body, signal) {
    if (!this.config.iotOrigin) throw failure('unavailable', '尚未配置 IoT 账户服务');
    return (await this.http.request(new URL(path, this.config.iotOrigin), { body: { ...body, token: this.token() }, signal })).value;
  }
  async refresh(signal) {
    return this.run(async () => {
      const result = await this.iot('/v1/device-list', {}, signal);
      if (!Array.isArray(result.devices) || result.devices.some(d => !validId(d.device_id) || ['device_name', 'lifecycle', 'claim_state', 'provisioning_state', 'presence'].some(k => typeof d[k] !== 'string')))
        throw failure('failed', '账户设备列表无效');
      this.devices = result.devices.map(d => Object.fromEntries(['device_id', 'device_name', 'lifecycle', 'claim_state', 'provisioning_state', 'presence', 'last_seen'].map(k => [k, d[k]])));
      return this.public();
    });
  }
  async access(deviceId, { pin, claimToken, claim = false } = {}, signal) {
    return this.run(async () => {
      if (!validId(deviceId)) throw failure('invalid_arguments', '设备 ID 无效');
      if (!claim && !this.devices.some(d => d.device_id === deviceId && d.lifecycle === 'active' && d.claim_state === 'ready' && d.provisioning_state === 'ready')) throw failure('permission_denied', '请选择账户中已就绪的设备');
      if (claim && !(typeof pin === 'string' && /^\d{8}$/.test(pin)) && !(typeof claimToken === 'string' && /^[A-Za-z0-9_-]{22}$/.test(claimToken))) throw failure('invalid_arguments', '认领需要八位 PIN 或有效认领令牌');
      const identity = await this.ensureIdentity();
      const result = await this.iot(claim ? '/v1/device-claims' : '/v1/device-app-enrollments', { device_id: deviceId, ...identity, ...(claim && (claimToken ? { claim_token: claimToken } : { pin })) }, signal);
      let url; try { url = new URL(result.broker?.endpoint); } catch { throw failure('failed', '设备授权地址无效'); }
      if (result.device_id !== deviceId || result.claim_state !== 'ready' || url.username || url.password || url.search || url.hash || !['', '/'].includes(url.pathname)
        || (url.protocol !== 'mqtts:' && !(url.protocol === 'mqtt:' && new URL(this.config.iotOrigin).protocol === 'http:' && localHost(url.hostname)))
        || result.broker.username !== `app:${identity.app_id}` || result.broker.publish_topic !== `app/${identity.app_id}/send` || result.broker.subscribe_topic !== `app/${identity.app_id}/recv`)
        throw failure('failed', '设备授权与独立 Electron 身份不一致');
      return { deviceId, deviceName: this.devices.find(d => d.device_id === deviceId)?.device_name, principal: { appId: identity.app_id, userId: this.session.userId, accountKey: this.key() }, config: { app_id: identity.app_id, broker: { host: url.hostname.replace(/^\[|\]$/g, ''), port: Number(url.port || (url.protocol === 'mqtts:' ? 8883 : 1883)),
        tls: url.protocol === 'mqtts:', password: identity.app_secret, connect_timeout_ms: 5000 } } };
    });
  }
}
