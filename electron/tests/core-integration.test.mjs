import test from 'node:test';
import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Application } from '../services/application.mjs';
import { NativeRuntime } from '../services/native-runtime.mjs';

test('default-budget Core discovers furniture fields, generates candidates and continues edits', { timeout: 25000 }, async () => {
  const storageRoot = await mkdtemp(join(tmpdir(), 'cavo-core-'));
  const fixture = JSON.parse(await readFile(new URL('../../../maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json', import.meta.url)));
  const requests = [], events = [];
  let turn = 0;
  let waiting;
  const held = new Promise(resolve => { waiting = resolve; });
  const reply = (response, delta, finish_reason) => {
    response.writeHead(200, { 'Content-Type': 'text/event-stream' });
    response.end(`data: ${JSON.stringify({ choices: [{ index: 0, delta, finish_reason }] })}\n\ndata: [DONE]\n\n`);
  };
  const server = createServer(async (request, response) => {
    const chunks = []; for await (const chunk of request) chunks.push(chunk);
    const payload = JSON.parse(Buffer.concat(chunks).toString());
    if (!payload.tools?.length) return reply(response, { content: 'Preserve current project and tool results.' }, 'stop');
    requests.push(payload);
    if (turn >= 14) { response.writeHead(200, { 'Content-Type': 'text/event-stream' }); response.write('data: {"choices":[{"delta":{"content":"partial"}}]}\n\n'); waiting(); return; }
    const context = payload.messages.filter(message => message.role === 'user' && typeof message.content === 'string')
      .map(message => /<maker_context>({"[^\n]*})<\/maker_context>/.exec(message.content)).filter(Boolean).at(-1);
    const scope = context ? JSON.parse(context[1]) : {};
    const revision = { expected_revision: scope.project_revision, scope: 'whole_project' };
    const calls = {
      0: ['project__scene', { furniture_schema: fixture.design.kind, schema_property: 'lid' }],
      1: ['furniture__generate', { ...revision, design: fixture.design }],
      3: ['project__apply', { expected_revision: scope.project_revision, text: 'HELLO 世界', text_style: { sizeMm: 8 } }],
      5: ['project__scene', { furniture_schema: 'box_virtual' }],
      6: ['project__scene', {}],
      7: ['project__scene', { furniture_schema: 'fingerJointBox' }],
      8: ['project__scene', { furniture_schema: 'panelComposition' }],
      9: ['project__scene', { furniture_schema: 'params' }],
      10: ['furniture__generate', { ...revision, params: {
        tableLengthMm: 1200, tableWidthMm: 700, tableHeightMm: 740, materialThicknessMm: 18
      } }],
      12: ['furniture__generate', { ...revision, action: 'edit', params: { tableLengthMm: 1250 } }]
    };
    let delta, finish_reason;
    if (calls[turn]) {
      const [name, args] = calls[turn];
      delta = { tool_calls: [{ index: 0, id: `local-${turn}`, type: 'function', function: {
        name: `mako__${name}`, arguments: JSON.stringify(args) } }] };
      finish_reason = 'tool_calls';
    } else { delta = { content: '操作完成。' }; finish_reason = 'stop'; }
    turn++;
    reply(response, delta, finish_reason);
  });
  await new Promise((resolve, reject) => { server.once('error', reject); server.listen(0, '127.0.0.1', resolve); });
  const application = new Application({ native: new NativeRuntime(), storageRoot, emit: event => events.push(event) });
  try {
    await application.initialize(); await application.request('studio.new');
    const source = application.workspace.current(), original = structuredClone(source.raw.scene);
    application.agent.configure({ baseUrl: `http://127.0.0.1:${server.address().port}/v1`, apiKey: 'local-contract-only', model: 'local-contract', automatic: false,
      candidates: [{ model: 'local-contract', priority: 100, capabilities: ['chat', 'tools'] }], runTimeoutMs: 5000 });
    const generated = await application.agent.send({ text: 'Create a box' });
    assert.equal(generated.state, 'done', JSON.stringify({generated, turn, errors: events.filter(e => e.payload?.type === 'error')}));
    assert.deepEqual(source.raw.scene, original);
    assert.equal(source.proposal?.state, 'ready');
    assert.equal(source.proposal?.title, '规则盒方案');
    const applied = await application.workspace.proposals.apply(source.proposal.id);
    assert.notEqual(applied.id, source.id);
    const front = application.workspace.current().raw.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
    await application.request('studio.view', { mode: 'surface', nodeId: front.id });
    const edited = await application.agent.send({ text: 'Add HELLO 世界' });
    assert.equal(edited.state, 'done', JSON.stringify({ edited, turn }));
    assert.ok(application.workspace.current().raw.scene.objects.some(o => o.kind === 'text' && o.content === 'HELLO 世界'));
    assert.ok(JSON.stringify(requests[3].messages).includes('Create a box'));
    assert.ok(events.some(e => e.type === 'conversation_adopted'));
    assert.equal(JSON.stringify(events).includes('local-contract-only'), false);
    assert.equal(requests.length, 5);
    await application.request('studio.new');
    const workspace = application.workspace, tableSource = workspace.current(), empty = structuredClone(tableSource.raw.scene);
    const tableResult = await application.agent.send({ text: '做一张长 1200、宽 700、高 740 毫米的单板榫卯桌，用 18 毫米板材。其余沿用默认参数，先生成方案让我预览。' });
    assert.equal(tableResult.state, 'done');
    const furniture = workspace.capabilities.scene3d.parametricFurniture;
    const sdkSchema = furniture.requestSchema;
    const advertised = requests[5].tools.find(t => t.function?.name === 'mako__furniture__generate').function.parameters;
    assert.deepEqual(advertised.properties.params, { type: 'object' });
    assert.deepEqual(advertised.properties.design, { type: 'object', properties: {
      kind: { type: 'string', enum: furniture.requestSelectors.filter(selector => selector.kind).map(selector => selector.kind) }
    }, required: ['kind'] });
    assert.deepEqual(advertised.oneOf, sdkSchema.oneOf);
    if (furniture.requestDiscoverySchema) {
      const { expected_revision, scope, node_id, action, ...payload } = advertised.properties;
      assert.deepEqual(payload, furniture.requestDiscoverySchema.properties);
    }
    const schemaResults = events.filter(e => e.payload?.type === 'tool_result' && e.payload.tool === 'mako__project__scene');
    const boxSchema = sdkSchema.properties.design.oneOf.find(schema => schema.properties.kind.const === fixture.design.kind);
    assert.deepEqual(schemaResults[0]?.payload.result.content, boxSchema.properties.lid);
    const catalog = schemaResults[2].payload.result.content.furniture_generators;
    assert.deepEqual(catalog.map(({ query }) => query.furniture_schema),
      furniture.requestSelectors.map(({ field, kind }) => kind || field));
    assert.deepEqual(catalog.find(({ label }) => label === 'single sheet table'), {
      label: 'single sheet table', query: { furniture_schema: 'params' }, input: { params: {} }
    });
    assert.deepEqual(schemaResults[1].payload.result.error.details.furniture_generators, catalog);
    assert.deepEqual(schemaResults[3].payload.result.content, boxSchema);
    assert.deepEqual(schemaResults[4].payload.result.content,
      sdkSchema.properties.design.oneOf.find(schema => schema.properties.kind.const === 'panelComposition'));
    assert.deepEqual(schemaResults[5].payload.result.content, sdkSchema.properties.params);
    assert.match(requests[5].tools.find(t => t.function?.name === 'mako__furniture__generate').function.description,
      /single sheet table=params/);
    assert.deepEqual(tableSource.raw.scene, empty);
    assert.equal(tableSource.proposal?.state, 'ready');
    assert.equal(tableSource.proposal?.title, '单板桌方案');
    const generator = scene => scene.space3d.definitions.find(d => d.extensions?.generator).extensions.generator;
    const preview = workspace.snapshot();
    assert.equal(preview.readOnly, true);
    assert.equal(generator(preview.scene).id, 'single-sheet-table');
    const params = generator(preview.scene).params;
    assert.deepEqual([params.tableLengthMm, params.tableWidthMm, params.tableHeightMm, params.materialThicknessMm],
      [1200, 700, 740, 18]);
    await workspace.proposals.apply(tableSource.proposal.id);
    const table = workspace.current(), beforeEdit = structuredClone(table.raw);
    assert.notEqual(table.id, tableSource.id);
    const editResult = await application.agent.send({ text: '把这张桌子改长到 1250 毫米，其他不变' });
    assert.equal(editResult.state, 'done', JSON.stringify({ editResult, turn }));
    assert.equal(workspace.current(), table);
    assert.ok(table.raw.revision > beforeEdit.revision);
    assert.deepEqual(generator(table.raw.scene).params, { ...generator(beforeEdit.scene).params, tableLengthMm: 1250 });
    assert.deepEqual(table.raw.scene.space3d.nodes.map(n => n.id), beforeEdit.scene.space3d.nodes.map(n => n.id));
    const frozen = workspace.snapshot(), signal = new AbortController().signal;
    const read = (args, scope = frozen) => workspace.executeTool('mako__project__scene', args, scope, signal);
    assert.deepEqual(await read({ furniture_schema: 'params' }), sdkSchema.properties.params);
    assert.deepEqual(await read({ furniture_schema: fixture.design.kind }), boxSchema);
    await assert.rejects(read({ furniture_schema: 'unknown' }), { code: 'invalid_arguments' });
    await assert.rejects(read({ furniture_schema: 'params', schema_property: '__proto__' }), { code: 'invalid_arguments' });
    await assert.rejects(read({ furniture_schema: 'params', expected_revision: frozen.revision - 1 }), { code: 'conflict' });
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
