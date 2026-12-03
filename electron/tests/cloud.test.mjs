import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { cloudConfig, cloudFixture, FixedDeviceTransport } from './helpers/cloud.mjs';

test('account, separate identity, real SDK archive publish/download and integrity', async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-cloud-')), fixed = cloudFixture(), transport = new FixedDeviceTransport();
  const events = [], app = new Application({ native: new NativeRuntime(), storageRoot, secureStore: fixed.secureStore, fetchImpl: fixed.fetchImpl, deviceTransport: transport, emit: e => events.push(e) });
  const call = (method, args = {}) => { const s = app.workspace.snapshot(); return app.request(method, { ...(s && { workspaceId: s.id, epoch: s.epoch, expectedRevision: s.revision }), ...args }); };
  try {
    await app.initialize(); transport.session = app.connections.device;
    await call('account.configure', { ...cloudConfig, sessionOnly: false });
    await call('account.login', fixed.credentials); await call('account.devices'); await call('device.connect', { deviceId: 'simulated-1' });
    await new Promise(resolve => setTimeout(resolve, 0)); assert.equal(app.connections.device.connection, 'connected');
    const originalId = app.connections.account.identity.app_id;
    await call('account.restore'); assert.equal(app.connections.account.identity.app_id, originalId);
    await call('studio.openExample', { id: 'lidded-storage-box' }); await call('studio.save');
    await call('studio.cover', { hostPath: fileURLToPath(new URL('../../example/proj/open-tray/thumbnails/cover.png', import.meta.url)) });
    const scene = structuredClone(app.workspace.current().raw.scene), revision = app.workspace.current().raw.revision;
    const result = await call('community.publish', { title: 'Native contract archive', description: 'Fixed data only' });
    assert.equal(result.published, true); assert.equal(app.workspace.current().raw.revision, revision);
    const repeated = await call('community.publish', { title: 'Native contract archive', description: 'Fixed data only' });
    assert.deepEqual(repeated, result); assert.equal(fixed.publications.size, 1);
    assert.equal((await call('community.list')).items.length, 1);
    await call('account.logout');
    const restored = await call('community.open', { id: result.workId }); assert.deepEqual(restored.scene, scene);
    const artifact = [...fixed.publications.values()][0].artifacts.find(a => a.kind === 'project');
    fixed.objects.set(artifact.url.replace('cavo-object:', ''), Buffer.from('corrupt'));
    await assert.rejects(call('community.open', { id: result.workId }), /完整性/);
    const source = await readFile(join(storageRoot, 'settings.json'), 'utf8');
    assert.equal(source.includes(fixed.token), false); assert.equal(source.includes(fixed.credentials.password), false);
    assert.equal(JSON.stringify(events).includes(fixed.token), false); assert.equal(JSON.stringify(events).includes('app_secret'), false);
  } finally { await app.shutdown(); await rm(storageRoot, { recursive: true, force: true }); }
});
test('object tickets accept plaintext only for loopback or this machine\'s own interface address', async () => {
  const { networkInterfaces } = await import('node:os');
  const { ownInterfaceHost } = await import('../services/cloud/http.mjs');
  const own = Object.values(networkInterfaces()).flat().find(i => i && !i.internal && i.family === 'IPv4')?.address;
  assert.equal(ownInterfaceHost('127.0.0.1'), true);
  if (own) assert.equal(ownInterfaceHost(own), true);
  assert.equal(ownInterfaceHost('203.0.113.9'), false);
  assert.equal(ownInterfaceHost('storage.example.com'), false);
});
