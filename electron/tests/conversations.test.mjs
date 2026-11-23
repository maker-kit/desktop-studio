import test from 'node:test';
import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { mkdtemp, readFile, rm, stat } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';

// Regressions from xt-review lifecycle-probe.mjs, now using the formal Core /
// Maker dynamic libraries. Only the model response is a localhost fixture.
test('opened tabs/Apply inherit Chat; close, reset and restart create fresh Core taskdirs and operation maps', { timeout: 25000 }, async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-conversations-'));
  const fixture = JSON.parse(await readFile(new URL('../../../maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json', import.meta.url)));
  const requests = [], events = [], calls = [];
  let held;
  const arrived = new Promise(resolve => { held = resolve; });
  const server = createServer(async (request, response) => {
    const chunks = []; for await (const c of request) chunks.push(c);
    const payload = JSON.parse(Buffer.concat(chunks).toString()); requests.push(payload);
    const latest = [...payload.messages].reverse().find(m => m.role === 'user');
    if (String(latest.content).startsWith('drain-before-reset')) {
      response.writeHead(200, { 'Content-Type': 'text/event-stream' });
      response.write('data: {"choices":[{"delta":{"content":"partial"}}]}\n\n'); held(); return;
    }
    response.writeHead(200, { 'Content-Type': 'text/event-stream' });
    response.end('data: {"choices":[{"delta":{"content":"ack"},"finish_reason":"stop"}]}\n\ndata: [DONE]\n\n');
  });
  await new Promise((yes, no) => { server.once('error', no); server.listen(0, '127.0.0.1', yes); });
  const native = new NativeRuntime(), invoke = native.invoke.bind(native);
  native.invoke = (domain, method, ...args) => { calls.push({ domain, method }); return invoke(domain, method, ...args); };
  const config = { baseUrl: `http://127.0.0.1:${server.address().port}/v1`, apiKey: 'local-conversation-only', model: 'local-conversation', automatic: false,
    candidates: [{ model: 'local-conversation', capabilities: ['chat', 'tools'], context: 131072 }] };
  const make = async () => { const a = new Application({ native, storageRoot, emit: e => events.push(e) }); await a.initialize(); a.agent.configure(config); return a; };
  let app;
  const signal = new AbortController().signal;
  try {
    app = await make(); await app.request('studio.new');
    const source = app.workspace.current();
    assert.equal((await app.agent.send({ text: 'old-visible-conversation' })).state, 'done');
    const original = await app.agent.context(source, app.agent.config, signal);
    original.operations.set('old-operation', { cached: true });
    const generated = await app.workspace.proposals.generate(fixture, app.workspace.snapshot(), signal);
    const candidateScene = structuredClone(app.workspace.snapshot().scene);
    await app.agent.newConversation();
    assert.equal(app.workspace.snapshot().proposalId, undefined);
    assert.equal(app.workspace.proposals.get(generated.proposal_id).state, 'expired');
    assert.equal(app.workspace.proposals.get(generated.proposal_id).context, null);
    await assert.rejects(app.workspace.proposals.apply(generated.proposal_id), { code: 'conflict' });
    assert.notDeepEqual(source.raw.scene, candidateScene);
    assert.equal((await app.agent.send({ text: 'fresh-after-reset' })).state, 'done');
    assert.equal(requests.at(-1).messages.some(m => JSON.stringify(m).includes('old-visible-conversation')), false);
    const reset = await app.agent.context(source, app.agent.config, signal);
    assert.notEqual(reset.directory, original.directory); assert.equal(reset.operations.size, 0);
    const next = await app.workspace.proposals.generate(fixture, app.workspace.snapshot(), signal);
    const applied = await app.workspace.proposals.apply(next.proposal_id);
    const target = app.workspace.current();
    const adopted = await app.agent.context(target, app.agent.config, signal);
    app.workspace.switch(source.id); app.workspace.switch(target.id);
    assert.equal(await app.agent.context(target, app.agent.config, signal), adopted);
    assert.equal((await app.agent.send({ text: 'continued-after-Apply' })).state, 'done');
    assert.ok(requests.at(-1).messages.some(m => JSON.stringify(m).includes('fresh-after-reset')), JSON.stringify(requests.map(r => r.messages)));
    const front = target.raw.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
    app.workspace.view({ mode: 'surface', nodeId: front.id });
    await app.workspace.mutate({}, c => app.workspace.artwork.text(c, { text: 'MAKE ROOM' }, { signal }));
    target.request('save'); const saved = structuredClone(target.raw);
    await app.agent.newConversation(); assert.equal(app.workspace.snapshot().proposal, undefined);
    await app.agent.send({ text: 'applied-new-chat' });
    assert.equal(requests.at(-1).messages.filter(m => m.role === 'user').length, 1);
    const beforeClose = await app.agent.context(target, app.agent.config, signal);
    beforeClose.operations.set('must-not-replay', { cached: true });
    await app.close({ confirmed: true });
    const reopened = await app.workspace.open(target.root);
    assert.notEqual(reopened.id, applied.id); assert.notEqual(reopened.epoch, applied.epoch);
    assert.deepEqual(reopened.scene, saved.scene); assert.equal(reopened.headToken, saved.headToken);
    await app.agent.send({ text: 'reopen-first-only' });
    const fresh = await app.agent.context(reopened, app.agent.config, signal);
    assert.notEqual(fresh.directory, beforeClose.directory); assert.equal(fresh.operations.size, 0);
    assert.ok((await stat(adopted.directory)).isDirectory());
    assert.equal(requests.at(-1).messages.filter(m => m.role === 'user').length, 1);
    assert.equal(requests.at(-1).messages.some(m => m.role === 'tool' || JSON.stringify(m).includes('continued-after-Apply')), false);
    const pending = app.agent.send({ text: 'drain-before-reset' });
    await arrived; const resetting = app.agent.newConversation();
    await assert.rejects(app.agent.send({ text: 'blocked-during-reset' }), { code: 'conflict' });
    await resetting; assert.equal((await pending).state, 'stopped');
    assert.equal(app.agent.active, null); assert.equal(app.agent.contexts.size, 1); // The still-open source tab only.
    await app.agent.send({ text: 'after-drained-reset' });
    assert.equal(requests.at(-1).messages.filter(m => m.role === 'user').length, 1);
    const beforeRestart = await app.agent.context(reopened, app.agent.config, signal);
    await app.shutdown(); app = null;
    app = await make(); await app.workspace.open(target.root);
    await app.agent.send({ text: 'restart-first-only' });
    const restarted = await app.agent.context(app.workspace.snapshot(), app.agent.config, signal);
    assert.notEqual(restarted.directory, beforeRestart.directory);
    assert.ok((await stat(beforeRestart.directory)).isDirectory());
    assert.equal(requests.at(-1).messages.filter(m => m.role === 'user').length, 1);
    assert.equal(requests.at(-1).messages.some(m => JSON.stringify(m).includes('after-drained-reset')), false);
    assert.ok(events.some(e => e.payload?.proposal?.state === 'expired'));
    assert.ok(calls.filter(c => c.domain === 'core' && c.method === 'releaseEngine').length >= 4);
  } finally {
    if (app) await app.shutdown();
    server.closeAllConnections(); await new Promise(resolve => server.close(resolve));
    await rm(storageRoot, { recursive: true, force: true });
  }
});
