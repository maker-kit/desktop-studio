import { createServer } from 'node:http';

// Local gateway only: the production Core owns routing, retries and host tools.
export async function routingFixture() {
  const requests = [], catalog = [
    { id: 'route-primary', priority: 100, capabilities: ['chat', 'tools'], context_profile: { effective_context_tokens: 262144 } },
    { id: 'route-backup', priority: 90, capabilities: ['chat', 'tools'], context_profile: { effective_context_tokens: 131072 } },
    { id: 'route-manual', priority: 0, capabilities: ['chat', 'tools'], context_profile: { effective_context_tokens: 131072 } },
    { id: 'vision-only', priority: 200, capabilities: ['chat', 'image'] },
    { id: 'unknown-tools', priority: 200 },
    { id: 'image-generator', type: 'image', capabilities: ['image'] }
  ];
  let held, ready, firstBackup = true;
  const started = new Promise(resolve => { ready = resolve; });
  const fixture = { requests, catalog, started, catalogMode: 'ok', catalogRequests: 0,
    release() { if (!held) throw new Error('backup request not held'); const reply = held; held = null; reply(); } };
  const server = createServer(async (request, response) => {
    try {
      if (request.url === '/v1/models') {
        fixture.catalogRequests++;
        response.writeHead(fixture.catalogMode === 'failed' ? 503 : 200, { 'Content-Type': 'application/json' });
        response.end(JSON.stringify({ data: fixture.catalogMode === 'empty' ? [] : catalog })); return;
      }
      const chunks = []; for await (const c of request) chunks.push(c);
      const payload = JSON.parse(Buffer.concat(chunks).toString()); requests.push(payload);
      if (payload.model === 'route-primary') { response.writeHead(503, { 'Content-Type': 'application/json' }); response.end('{"error":{"message":"fixture primary unavailable"}}'); return; }
      if (!['route-backup', 'route-manual'].includes(payload.model)) throw new Error(`unexpected ineligible model ${payload.model}`);
      const send = (write = false) => {
        const content = [...payload.messages].reverse().find(m => m.role === 'user')?.content;
        const scope = JSON.parse(/<maker_context>(.*?)<\/maker_context>/.exec(typeof content === 'string' ? content : JSON.stringify(content))[1]);
        const delta = write ? { tool_calls: [{ index: 0, id: 'routing-write-once', type: 'function', function: { name: 'mako__project__apply',
          arguments: JSON.stringify({ expected_revision: scope.project_revision, text: 'ROUTED ONCE', text_style: { sizeMm: 8 } }) } }] } : { content: '由真实 Core 完成本轮路由。' };
        response.writeHead(200, { 'Content-Type': 'text/event-stream' });
        response.end(`data: ${JSON.stringify({ choices: [{ index: 0, delta, finish_reason: write ? 'tool_calls' : 'stop' }], usage: { prompt_tokens: 120, completion_tokens: 20, total_tokens: 140 } })}\n\ndata: [DONE]\n\n`);
      };
      if (payload.model === 'route-backup' && firstBackup) { firstBackup = false; held = () => send(true); ready(); }
      else send();
    } catch (error) { response.writeHead(500); response.end(JSON.stringify({ error: { message: error.message } })); }
  });
  await new Promise((resolve, reject) => { server.once('error', reject); server.listen(0, '127.0.0.1', resolve); });
  fixture.baseUrl = `http://127.0.0.1:${server.address().port}/v1`;
  fixture.close = async () => { server.closeAllConnections(); await new Promise(resolve => server.close(resolve)); };
  return fixture;
}
