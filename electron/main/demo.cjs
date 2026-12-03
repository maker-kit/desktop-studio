'use strict';
// Demo provisioning through the production Application requests only: a random
// demo account (register/login), the standard claim/enroll path, device connect.
// Account name/password live only in this profile's safeStorage credential file.
const { createHash, randomBytes } = require('node:crypto');
const accountKey = createHash('sha256').update('cavo-electron-demo-account-v1').digest('hex');
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
async function call(request, method, params = {}) {
  const response = await request(method, params);
  if (!response.ok) throw Object.assign(new Error(`${method}: ${response.error?.message}`), { code: response.error?.code });
  return response.value;
}
async function until(read, message, timeout = 30000) {
  const end = Date.now() + timeout;
  while (Date.now() < end) { const value = await read(); if (value) return value; await sleep(250); }
  throw new Error(message);
}
const deviceState = async url => (await fetch(new URL('/api/state', url), { signal: AbortSignal.timeout(5000) })).json();
async function registerDevice(url) {
  const response = await fetch(new URL('/api/register', url), { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: '{}', signal: AbortSignal.timeout(20000) });
  if (!response.ok) throw new Error(`模拟设备注册失败 HTTP ${response.status}`);
}
async function ensureAccount({ request, credentials, log, relogin }) {
  const status = () => call(request, 'connections.status');
  if (!relogin && (await status()).account.authenticated) return;
  if (!relogin) { try { await call(request, 'account.restore'); log('account restored'); return; } catch (error) { log(`restore unavailable: ${error.code || 'failed'}`); } }
  let saved = await credentials('read', accountKey), register = false;
  if (!saved) { saved = { name: `electron-demo-${randomBytes(6).toString('hex')}`, password: randomBytes(24).toString('base64url') }; register = true; }
  await call(request, 'account.login', { name: saved.name, password: saved.password, register });
  await credentials('write', accountKey, saved);
  log(register ? 'account registered and logged in' : 'account logged in');
}
async function prepare({ request, credentials, log = () => {}, relogin = false }) {
  const url = process.env.CAVO_DEMO_DEVICE_URL || 'http://127.0.0.1:8793';
  let state = await deviceState(url).catch(() => { throw new Error('独立模拟设备未运行，请先执行 npm run demo:runtime'); });
  if (state.registration_state !== 'ready') { await registerDevice(url); state = await until(async () => { const s = await deviceState(url); return s.registration_state === 'ready' && s; }, '模拟设备注册未就绪'); }
  const deviceId = state.device_id;
  const held = (await call(request, 'connections.status')).device.preparation;
  if (held && held.locked) throw new Error(`演示 profile 留有未结束的设备作业 ${held.jobId || held.id}（${held.stage}）。保留的作业保护不会被绕过；这是自建模拟设备，可执行 npm run demo:reset 重建模拟设备与作业记录`);
  await ensureAccount({ request, credentials, log, relogin });
  let listed = (await call(request, 'account.devices')).devices.find(d => d.device_id === deviceId);
  if (!listed || listed.claim_state !== 'ready') {
    if (state.claim_state !== 'unclaimed') throw new Error('模拟设备已被其他账户认领，本演示账户无权接管');
    const expired = !state.claim?.expires_at || Date.parse(state.claim.expires_at) < Date.now() + 60000;
    if (expired) { await registerDevice(url); state = await deviceState(url); }
    await call(request, 'account.claim', { deviceId, pin: state.claim.pin });
    log('device claimed');
    listed = (await call(request, 'account.devices')).devices.find(d => d.device_id === deviceId);
    if (listed?.claim_state !== 'ready') throw new Error('设备认领后账户设备仍未就绪');
  }
  await call(request, 'device.connect', { deviceId });
  const device = await until(async () => {
    const d = (await call(request, 'connections.status')).device;
    if (d.deviceId !== deviceId) throw new Error('当前设备与演示模拟设备不一致');
    if (d.connection === 'disconnected' && d.syncError) throw new Error(`设备未完成双快照同步（${d.syncError}）`);
    return d.connection === 'connected' && d.runtimeId && d.job?.runtime_id === d.runtimeId
      && d.position?.runtime_id === d.runtimeId && d;
  }, '设备未完成双快照同步');
  log('device connected');
  return { deviceId, runtimeId: device.runtimeId, deviceName: state.device_name };
}
module.exports = { prepare };
