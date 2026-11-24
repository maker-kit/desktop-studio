import test from 'node:test';
import assert from 'node:assert/strict';
import { configuration, runOptions, catalogEntry, redact } from '../services/agent/configuration.mjs';
import { NativeRun } from '../services/agent/run.mjs';

test('manual routing retains declared context and Auto excludes unsupported capabilities', () => {
  const config = configuration({ baseUrl: 'http://127.0.0.1:9999/v1', apiKey: 'secret-token', model: 'qwen', candidates: [
    { model: 'qwen', capabilities: ['chat', 'tools'], context: 128000 },
    { model: 'vision', capabilities: ['chat', 'image'], context: 1000000 }
  ] });
  const route = runOptions(config).routing;
  assert.equal(route.candidates.length, 1);
  assert.equal(route.candidates[0].context_profile.effective_context_tokens, 128000);
  assert.deepEqual(runOptions({ ...config, automatic: true }).routing.candidates.map(c => c.model), ['qwen']);
  assert.equal(catalogEntry({ id: 'image-model', type: 'image' }), null);
  assert.deepEqual(redact({ password: 'x', message: 'secret-token' }, ['secret-token']), { password: '[redacted]', message: '[redacted]' });
});

test('poll failure cancels but retains native run until authoritative terminal status', async () => {
  let status = 1;
  const calls = [];
  const native = { invoke(domain, method) {
    calls.push(method);
    if (method === 'pollHost') return { code: 2 };
    if (method === 'poll') throw Object.assign(new Error('broken stream'), { code: 'failed' });
    if (method === 'status') return { code: status };
    return {};
  } };
  const run = new NativeRun({ native, engine: 1, run: 2, workspace: {}, scope: {}, emit() {}, signal: new AbortController().signal, operations: new Map() });
  assert.equal(calls.includes('cancel'), true);
  assert.equal(calls.includes('releaseRun'), false);
  status = 3;
  const result = await run.promise;
  assert.equal(result.state, 'stopped');
  assert.equal(calls.filter(v => v === 'releaseRun').length, 1);
});

test('a committed tool revision survives Stop and is reported without replay', async () => {
  const signal = new AbortController();
  const events = [];
  let sent = false, terminal = false, commit;
  const scope = { id: 'p', epoch: 1, revision: 4 };
  const calls = [];
  const native = { invoke(domain, method, handle, request, bytes, extra) {
    calls.push({ method, request, extra });
    if (method === 'pollHost') {
      if (sent) return { code: 2 };
      sent = true;
      return { code: 1, value: { type: 'call', request_id: 'request-1', operation_id: 'op-1', tool: 'apply', arguments: {} } };
    }
    if (method === 'poll') return terminal ? { code: 1, value: { event: { type: 'done' } } } : { code: 2 };
    return {};
  } };
  const run = new NativeRun({ native, engine: 1, run: 2, workspace: { executeTool: () => new Promise(resolve => { commit = resolve; }) }, scope, emit: e => events.push(e), signal: signal.signal, operations: new Map() });
  signal.abort(Object.assign(new Error('stopped'), { code: 'cancelled' }));
  commit({ confirmedRevision: 5, applied: true });
  terminal = true;
  await run.promise;
  assert.equal(scope.revision, 5);
  assert.equal(events.find(e => e.type === 'tool_result').result.content.applied, true);
  assert.equal(calls.find(c => c.method === 'complete').extra, 'request-1');
  assert.equal(calls.filter(c => c.method === 'releaseRun').length, 1);
});

test('discovery uses explicit capabilities and discards an old connection response', async () => {
  const { AgentService } = await import('../services/agent/service.mjs');
  let release;
  const service = new AgentService({ fetchImpl: () => new Promise(resolve => { release = resolve; }) });
  service.configure({ baseUrl: 'http://127.0.0.1:9999/v1', apiKey: 'first-key', model: 'manual-saved' });
  const pending = service.models();
  service.configure({ baseUrl: 'http://127.0.0.1:9998/v1', apiKey: 'second-key', automatic: true,
    candidates: [{ model: 'old-catalog', source: 'gateway', capabilities: ['chat', 'tools'] }] });
  release(new Response(JSON.stringify({ data: [{ id: 'stale-model', capabilities: ['chat', 'tools'] }] })));
  await assert.rejects(pending, { code: 'cancelled' });
  assert.equal(service.publicConfiguration().baseUrl, 'http://127.0.0.1:9998/v1');
  assert.deepEqual(service.publicConfiguration().candidates, []);
  assert.deepEqual(catalogEntry({ id: 'sounds-like-tools' }).capabilities, []);
  assert.equal(catalogEntry({ id: 'big-context', context_profile: { effective_context_tokens: 1000000 } }).context_profile.effective_context_tokens, 131072);
  assert.equal(configuration({ baseUrl: 'http://localhost:9999/v1', apiKey: 'key' }).automatic, true);
});
