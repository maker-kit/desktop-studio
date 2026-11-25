import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { AgentService } from '../services/agent/service.mjs';
import { runOptions } from '../services/agent/configuration.mjs';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';
import { routingFixture } from './helpers/routing.mjs';
import { encryptedCredentialFixture } from './helpers/credentials.mjs';

test('successful explicit exclusions retire old Auto candidates in live and draft discovery', async () => {
  for (const denial of [{ capabilities: { chat: false } }, { type: 'image_generation' }]) {
    for (const draft of [false, true]) {
      let data = [{ id: 'was-chat', priority: 100, capabilities: ['chat', 'tools'], context_window: 65536 }], status = 200;
      const service = new AgentService({ fetchImpl: async () => new Response(JSON.stringify({ data }), { status }) });
      const connection = { baseUrl: 'http://127.0.0.1:9977/v1', apiKey: 'boundary-fixture' };
      await service.models(undefined, connection); service.configure({ ...connection, automatic: true });
      const previous = service.publicConfiguration();
      data = [{ id: 'was-chat', ...denial }, { id: 'new-chat', capabilities: ['chat', 'tools'] }];
      if (draft) {
        const result = await service.models(undefined, connection);
        assert.deepEqual(service.publicConfiguration(), previous, 'draft applied itself');
        service.configure({ ...connection, automatic: true, candidates: [...result.candidates, ...previous.candidates] });
      } else await service.models();
      assert.deepEqual(runOptions(service.config).routing.candidates.map(c => c.model), ['new-chat']);
      const valid = service.publicConfiguration();
      data = []; if (draft) await assert.rejects(service.models(undefined, connection)); else await service.models();
      assert.deepEqual(service.publicConfiguration(), valid);
      status = 503; await assert.rejects(service.models(undefined, draft ? connection : undefined));
      assert.deepEqual(service.publicConfiguration(), valid);
      status = 200; data = [{ id: 'new-chat', ...denial }];
      if (draft) { await service.models(undefined, connection); service.configure({ ...connection, automatic: true, candidates: valid.candidates }); }
      else await service.models();
      assert.throws(() => runOptions(service.config), { code: 'unavailable' }, 'all-denied directory retained Auto authority');
    }
  }
});

test('fixed unknown-capability models retain known profiles in real Core first and continued runs', { timeout: 25000 }, async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-profile-boundary-')), gateway = await routingFixture();
  const credentials = encryptedCredentialFixture(storageRoot);
  const native = new NativeRuntime(), calls = [], invoke = native.invoke.bind(native);
  native.invoke = (...args) => {
    if (args[0] === 'core' && ['create', 'load', 'submit', 'continue'].includes(args[1])) calls.push({ method: args[1], config: structuredClone(args[3]) });
    return invoke(...args);
  };
  const app = new Application({ native, storageRoot, secureStore: credentials.open() });
  const profileEntry = gateway.catalog.find(c => c.id === 'route-manual'); delete profileEntry.capabilities;
  const profile = async () => {
    const context = [...app.agent.contexts.values()][0];
    const journal = (await readFile(join(context.directory, 'taskline.jsonl'), 'utf8')).trim().split('\n').map(JSON.parse);
    return journal.filter(e => e.event.type === 'run_started').at(-1).event.run_options;
  };
  try {
    await app.initialize();
    const connection = { baseUrl: gateway.baseUrl, apiKey: 'profile-boundary-fixture' };
    await app.request('agent.models', connection);
    await app.request('agent.configure', { ...connection, model: 'route-manual', automatic: false });
    assert.deepEqual(app.agent.config.candidates.find(c => c.model === 'route-manual').capabilities, []);
    await app.request('studio.new');
    assert.equal((await app.request('agent.send', { text: 'profile-first' })).state, 'done');
    assert.equal((await profile()).context_profile.effective_context_tokens, 65536);
    const engine = [...app.agent.contexts.values()][0].engine;
    await app.request('agent.send', { text: 'profile-continued' });
    assert.equal((await profile()).context_profile.effective_context_tokens, 65536);
    assert.ok(JSON.stringify(gateway.requests.at(-1).messages).includes('profile-first'));
    assert.equal([...app.agent.contexts.values()][0].engine, engine);
    profileEntry.context_profile = { effective_context_tokens: 8192, reserved_output_tokens: 1024, safety_margin_tokens: 256 };
    await app.request('agent.models');
    await app.request('agent.send', { text: 'profile-after-refresh' });
    const resolved = await profile();
    assert.equal(resolved.context_profile.effective_context_tokens, 8192);
    assert.equal(resolved.context_profile.reserved_output_tokens, 1024);
    assert.equal(resolved.context_profile.safety_margin_tokens, 256);
    assert.deepEqual(app.agent.config.candidates.find(c => c.model === 'route-manual').capabilities, []);
    const context = [...app.agent.contexts.values()][0];
    assert.ok(JSON.stringify(native.invoke('core', 'export', context.engine).value).includes('profile-first'), 'metadata reload lost history');
    assert.deepEqual(calls.filter(c => ['submit', 'continue'].includes(c.method)).map(c => c.method), ['submit', 'continue', 'continue']);
    assert.equal(calls.filter(c => c.method === 'load').length, 1);
  } finally { await app.shutdown(); await gateway.close(); await rm(storageRoot, { recursive: true, force: true }); }
});

test('model credentials survive Application replacement and storage failures preserve the last saved connection', { timeout: 25000 }, async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-model-storage-')), gateway = await routingFixture();
  const credentials = encryptedCredentialFixture(storageRoot);
  const create = async () => { const app = new Application({ native: new NativeRuntime(), storageRoot, secureStore: credentials.open() }); await app.initialize(); return app; };
  let app = await create();
  try {
    const connection = { baseUrl: gateway.baseUrl, apiKey: 'isolated-encrypted-fixture' };
    await app.request('agent.models', connection);
    await app.request('agent.configure', { ...connection, automatic: true });
    const before = app.publicSettings().agent, disk = await readFile(join(storageRoot, 'settings.json'), 'utf8');
    assert.equal(disk.includes(connection.apiKey), false);
    assert.equal((await readFile(join(storageRoot, 'credentials.enc'))).includes(Buffer.from(connection.apiKey)), false);
    credentials.failWrites = true;
    await assert.rejects(app.request('agent.configure', { ...before, apiKey: 'failed-replacement-fixture' }), /原配置仍保留/);
    assert.deepEqual(app.publicSettings().agent, before);
    assert.equal(await readFile(join(storageRoot, 'settings.json'), 'utf8'), disk);
    credentials.failWrites = false;
    const save = app.saveSettings; app.saveSettings = async () => { throw new Error('fixture metadata write failure'); };
    await assert.rejects(app.request('agent.configure', { ...before, apiKey: 'uncommitted-key-fixture' }), /metadata write failure/);
    assert.deepEqual(app.publicSettings().agent, before); app.saveSettings = save;
    await app.shutdown(); gateway.catalogMode = 'failed'; app = await create();
    assert.equal(app.publicSettings().agent.configured, true);
    assert.equal(app.publicSettings().agent.automatic, true);
    assert.deepEqual(app.publicSettings().agent.candidates, before.candidates);
    await assert.rejects(app.request('agent.models'));
    await app.request('studio.new');
    const pending = app.request('agent.send', { text: 'restored-auto-first' }); await gateway.started; gateway.release(); await pending;
    await app.request('agent.send', { text: 'restored-auto-continued' });
    assert.ok(JSON.stringify(gateway.requests.at(-1).messages).includes('restored-auto-first'));
    await app.request('agent.select', { model: 'route-manual' });
    await app.shutdown(); app = await create();
    assert.equal(app.publicSettings().agent.model, 'route-manual');
    assert.equal(app.publicSettings().agent.automatic, false);
    assert.equal(app.publicSettings().agent.configured, true);
    await app.shutdown(); credentials.failReads = true; app = await create();
    assert.equal(app.publicSettings().agent.configured, false);
    assert.match(app.publicSettings().agent.connectionError, /原配置仍保留/);
    assert.equal(app.publicSettings().agent.model, 'route-manual');
    credentials.failReads = false; await app.shutdown(); app = await create();
    assert.equal(app.publicSettings().agent.configured, true);
    assert.equal(app.publicSettings().agent.model, 'route-manual');
  } finally { await app.shutdown(); await gateway.close(); await rm(storageRoot, { recursive: true, force: true }); }
});
