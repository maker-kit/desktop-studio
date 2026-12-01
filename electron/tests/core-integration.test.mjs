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
    if (turn >= 8) { response.writeHead(200, { 'Content-Type': 'text/event-stream' }); response.write('data: {"choices":[{"delta":{"content":"partial"}}]}\n\n'); waiting(); return; }
    const scopeText = [...payload.messages].reverse().find(m => m.role === 'user')?.content;
    const text = typeof scopeText === 'string' ? scopeText : JSON.stringify(scopeText);
    const match = /<maker_context>(.*?)<\/maker_context>/.exec(text);
    const scope = match ? JSON.parse(match[1]) : {};
    let delta, finish_reason;
    if (turn % 2 === 0) {
      const revision = { expected_revision: scope.project_revision, scope: 'whole_project' };
      const args = [
        { ...revision, design: fixture.design },
        { expected_revision: scope.project_revision, text: 'HELLO 世界', text_style: { sizeMm: 8 } },
        { ...revision, params: { tableLengthMm: 1100, tableWidthMm: 660 } },
        { ...revision, action: 'edit', params: { tableLengthMm: 1250 } }
      ][turn / 2];
      delta = { tool_calls: [{ index: 0, id: `local-${turn}`, type: 'function', function: {
        name: turn === 2 ? 'mako__project__apply' : 'mako__furniture__generate', arguments: JSON.stringify(args) } }] };
      finish_reason = 'tool_calls';
    } else { delta = { content: '操作完成。' }; finish_reason = 'stop'; }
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
    assert.equal(source.proposal?.title, '规则盒方案');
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
    await application.request('studio.new');
    const workspace = application.workspace, tableSource = workspace.current(), empty = structuredClone(tableSource.raw.scene);
    const tableResult = await application.agent.send({ text: '生成 1100 × 660 毫米的单板榫卯桌' });
    assert.equal(tableResult.state, 'done');
    const sdkSchema = workspace.capabilities.scene3d.parametricFurniture.requestSchema;
    const advertised = requests[4].tools.find(t => t.function?.name === 'mako__furniture__generate').function.parameters;
    assert.deepEqual(advertised.properties.params, sdkSchema.properties.params);
    assert.deepEqual(advertised.properties.design, sdkSchema.properties.design);
    assert.deepEqual(advertised.oneOf, sdkSchema.oneOf);
    assert.deepEqual(tableSource.raw.scene, empty);
    assert.equal(tableSource.proposal?.state, 'ready');
    assert.equal(tableSource.proposal?.title, '单板桌方案');
    const generator = scene => scene.space3d.definitions.find(d => d.extensions?.generator).extensions.generator;
    const preview = workspace.snapshot();
    assert.equal(preview.readOnly, true);
    assert.equal(generator(preview.scene).id, 'single-sheet-table');
    assert.equal(generator(preview.scene).params.tableLengthMm, 1100);
    await workspace.proposals.apply(tableSource.proposal.id);
    const table = workspace.current(), beforeEdit = structuredClone(table.raw);
    assert.notEqual(table.id, tableSource.id);
    const editResult = await application.agent.send({ text: '把这张桌子改长到 1250 毫米，其他不变' });
    assert.equal(editResult.state, 'done');
    assert.equal(workspace.current(), table);
    assert.ok(table.raw.revision > beforeEdit.revision);
    assert.deepEqual(generator(table.raw.scene).params, { ...generator(beforeEdit.scene).params, tableLengthMm: 1250 });
    assert.deepEqual(table.raw.scene.space3d.nodes.map(n => n.id), beforeEdit.scene.space3d.nodes.map(n => n.id));
    const frozen = workspace.snapshot(), signal = new AbortController().signal;
    const edit = { expected_revision: frozen.revision, scope: 'whole_project', action: 'edit' };
    const execute = args => workspace.executeTool('mako__furniture__generate', { ...edit, ...args }, frozen, signal);
    await assert.rejects(execute({}), { code: 'invalid_arguments' });
    await assert.rejects(execute({ params: { tableLenghtMm: 1300 } }), { code: 'invalid_arguments' });
    await assert.rejects(execute({ design: { kind: 'table' } }), { code: 'invalid_arguments' });
    await assert.rejects(execute({ design: fixture.design }), { code: 'permission_denied' });
    await assert.rejects(execute({ expected_revision: frozen.revision - 1, params: { tableLengthMm: 1300 } }), { code: 'conflict' });
    await assert.rejects(workspace.executeTool('mako__cam__generate', { expected_revision: frozen.revision, kind: 'box_virtual' },
      frozen, signal), { code: 'invalid_arguments' });
    assert.equal(table.raw.revision, frozen.revision);
    const pending = application.agent.send({ text: 'Start then stop' });
    await held; const stopped = application.agent.stop(); assert.equal(stopped.stopping, true);
    const final = await pending; assert.equal(final.state, 'stopped');
    assert.equal(application.agent.active, null);
  } finally {
    await application.shutdown(); server.closeAllConnections(); await new Promise(resolve => server.close(resolve));
    await rm(storageRoot, { recursive: true, force: true });
  }
});
