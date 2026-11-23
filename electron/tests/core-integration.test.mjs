import test from 'node:test';
import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';

test('real Core host tools generate candidate, adopt conversation and continue edits', { timeout: 25000 }, async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-core-'));
  const fixture = JSON.parse(await readFile(new URL('../../../maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json', import.meta.url)));
  const requests = [], events = [];
  let turn = 0;
  let waiting;
  const held = new Promise(resolve => { waiting = resolve; });
  const server = createServer(async (request, response) => {
    const chunks = []; for await (const chunk of request) chunks.push(chunk);
    const payload = JSON.parse(Buffer.concat(chunks).toString()); requests.push(payload);
    if (turn >= 4) { response.writeHead(200, { 'Content-Type': 'text/event-stream' }); response.write('data: {"choices":[{"delta":{"content":"partial"}}]}\n\n'); waiting(); return; }
    const scopeText = [...payload.messages].reverse().find(m => m.role === 'user')?.content;
    const text = typeof scopeText === 'string' ? scopeText : JSON.stringify(scopeText);
    const match = /<maker_context>(.*?)<\/maker_context>/.exec(text);
    const scope = match ? JSON.parse(match[1]) : {};
    let delta, finish_reason;
    if (turn === 0 || turn === 2) {
      const first = turn === 0;
      const args = first ? { expected_revision: scope.project_revision, scope: 'whole_project', design: fixture.design }
        : { expected_revision: scope.project_revision, text: 'HELLO 世界', text_style: { sizeMm: 8 } };
      delta = { tool_calls: [{ index: 0, id: `local-${turn}`, type: 'function', function: {
        name: first ? 'mako__furniture__generate' : 'mako__project__apply', arguments: JSON.stringify(args) } }] };
      finish_reason = 'tool_calls';
    } else { delta = { content: turn === 1 ? '方案已生成，请在画布应用。' : '文字已经写入当前工程。' }; finish_reason = 'stop'; }
    turn++;
    response.writeHead(200, { 'Content-Type': 'text/event-stream' });
    response.end(`data: ${JSON.stringify({ choices: [{ index: 0, delta, finish_reason }] })}\n\ndata: [DONE]\n\n`);
  });
  await new Promise((resolve, reject) => { server.once('error', reject); server.listen(0, '127.0.0.1', resolve); });
  const application = new Application({ native: new NativeRuntime(), storageRoot, emit: event => events.push(event) });
  try {
    await application.initialize(); await application.request('studio.new');
    const source = application.workspace.current(), original = structuredClone(source.raw.scene);
    application.agent.configure({ baseUrl: `http://127.0.0.1:${server.address().port}/v1`, apiKey: 'local-contract-only', model: 'local-contract', automatic: false,
      candidates: [{ model: 'local-contract', priority: 100, capabilities: ['chat', 'tools'], context: 262144 }], runTimeoutMs: 5000 });
    const generated = await application.agent.send({ text: 'Create a box' });
    assert.equal(generated.state, 'done');
    assert.deepEqual(source.raw.scene, original);
    assert.equal(source.proposal?.state, 'ready');
    const applied = await application.workspace.proposals.apply(source.proposal.id);
    assert.notEqual(applied.id, source.id);
    const front = application.workspace.current().raw.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
    await application.request('studio.view', { mode: 'surface', nodeId: front.id });
    const edited = await application.agent.send({ text: 'Add HELLO 世界' });
    assert.equal(edited.state, 'done');
    assert.ok(application.workspace.current().raw.scene.objects.some(o => o.kind === 'text' && o.content === 'HELLO 世界'));
    assert.ok(JSON.stringify(requests[2].messages).includes('Create a box'));
    assert.ok(events.some(e => e.type === 'conversation_adopted'));
    assert.equal(JSON.stringify(events).includes('local-contract-only'), false);
    assert.equal(requests.length, 4);
    const pending = application.agent.send({ text: 'Start then stop' });
    await held; const stopped = application.agent.stop(); assert.equal(stopped.stopping, true);
    const final = await pending; assert.equal(final.state, 'stopped');
    assert.equal(application.agent.active, null);
  } finally {
    await application.shutdown(); server.closeAllConnections(); await new Promise(resolve => server.close(resolve));
    await rm(storageRoot, { recursive: true, force: true });
  }
});
