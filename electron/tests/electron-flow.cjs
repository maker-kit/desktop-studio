'use strict';
const { createServer } = require('node:http');
const { readFile } = require('node:fs/promises');
const { resolve } = require('node:path');

// Real production renderer + Core + SDK; the only model endpoint is this local fixture.
module.exports = async function productionFlow(window) {
  const fixture = JSON.parse(await readFile(resolve(__dirname, '../../../maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json')));
  const requests = [];
  let turn = 0;
  const server = createServer(async (request, response) => {
    try {
      const chunks = []; for await (const chunk of request) chunks.push(chunk);
      const payload = JSON.parse(Buffer.concat(chunks).toString()); requests.push(payload);
      const user = [...payload.messages].reverse().find(m => m.role === 'user')?.content;
      const match = /<maker_context>(.*?)<\/maker_context>/.exec(typeof user === 'string' ? user : JSON.stringify(user));
      const scope = match ? JSON.parse(match[1]) : {};
      let delta, finish_reason;
      if (turn >= 6) {
        response.writeHead(200, { 'Content-Type': 'text/event-stream' });
        response.write('data: {"choices":[{"delta":{"content":"正在处理"}}]}\n\n'); return;
      }
      if (turn % 2 === 0) {
        const generate = turn < 4;
        delta = { tool_calls: [{ index: 0, id: `ui-local-${turn}`, type: 'function', function: {
          name: generate ? 'mako__furniture__generate' : 'mako__project__apply',
          arguments: JSON.stringify(generate ? { expected_revision: scope.project_revision, scope: 'whole_project', design: fixture.design }
            : { expected_revision: scope.project_revision, text: 'HELLO 世界', text_style: { sizeMm: 8 } }) } }] };
        finish_reason = 'tool_calls';
      } else { delta = { content: turn < 4 ? '方案已生成，请在画布应用。' : '文字已经写入当前板面。' }; finish_reason = 'stop'; }
      turn++;
      response.writeHead(200, { 'Content-Type': 'text/event-stream' });
      response.end(`data: ${JSON.stringify({ choices: [{ index: 0, delta, finish_reason }] })}\n\ndata: [DONE]\n\n`);
    } catch (error) { response.writeHead(500); response.end(error.message); }
  });
  await new Promise((yes, no) => { server.once('error', no); server.listen(0, '127.0.0.1', yes); });
  try {
    const result = await window.webContents.executeJavaScript(`(${rendererFlow})(${JSON.stringify(`http://127.0.0.1:${server.address().port}/v1`)})`);
    if (turn !== 6 || !JSON.stringify(requests[4].messages).includes('再生成一次规则盒')) throw new Error('Core conversation did not survive Apply');
    return { ...result, localModelRequests: requests.length };
  } finally { server.closeAllConnections(); await new Promise(resolveClosed => server.close(resolveClosed)); }
};

async function rendererFlow(baseUrl) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const sleep = () => new Promise(resolve => setTimeout(resolve, 20));
  const check = (value, message) => { if (!value) throw new Error(message + ' · ' + document.querySelector('#notifications').textContent); return value; };
  const wait = async (predicate, message, timeout = 15000) => {
    const until = Date.now() + timeout;
    while (Date.now() < until) { const value = await predicate(); if (value) return value; await sleep(); }
    throw new Error(message + ' · ' + document.body.textContent.slice(-5000));
  };
  const click = (text, root = document) => check([...root.querySelectorAll('button')].find(b => b.textContent.trim() === text), `missing button ${text}`).click();
  const aria = label => check(document.querySelector(`[aria-label="${label}"]`), `missing control ${label}`);
  const field = (label, root = document) => check([...root.querySelectorAll('label.field')].find(n => n.firstChild.textContent === label)?.querySelector('input,textarea,select'), `missing field ${label}`);
  const input = (element, value) => { element.value = value; element.dispatchEvent(new Event('input', { bubbles: true })); };
  const state = async () => (await call('app.bootstrap')).workspace;
  const changed = async revision => wait(async () => { const s = await state(); return !s.readOnly && s.revision > revision && s; }, 'SDK edit did not finish');
  const send = text => { input(aria('AI 对话输入'), text); aria('发送').click(); };
  await wait(() => document.querySelector('h1'), 'home did not mount');
  aria('设置').click(); aria('AI 模型设置').click();
  input(field('Base URL'), baseUrl); input(field('模型'), 'local-ui-contract'); input(field('API Key'), 'local-ui-test-only');
  click('连接模型');
  await wait(() => document.querySelector('dialog').textContent.includes('连接配置已保存'), 'model configuration failed');
  document.querySelector('dialog button[aria-label="关闭"]').click();
  input(aria('今天想做点儿什么？'), '生成一个规则盒'); aria('开始创作').click();
  const candidate = await wait(async () => { const s = await state(); return s?.proposal?.state === 'ready' && document.querySelector('[aria-label="发送"]') && !s.busy && s; }, 'home submit did not produce candidate');
  check(candidate.readOnly && candidate.proposalId && candidate.scene.space3d.nodes.length, 'candidate not readonly in canvas');
  const candidateBanner=document.querySelector('.preview-banner').getBoundingClientRect(), candidateCanvas=document.querySelector('.viewport-wrap').getBoundingClientRect();
  check(document.querySelector('.inspector').hidden && candidateBanner.left>=candidateCanvas.left && candidateBanner.right<=candidateCanvas.right && candidateBanner.bottom<=candidateCanvas.bottom,'candidate layout not central/readonly');
  check(document.querySelectorAll('.chat-host .chat-message.user').length === 1, 'home prompt duplicated or Chat missing');
  const sourceId = candidate.id, sourceRevision = candidate.revision;
  click('拒绝', document.querySelector('.preview-banner'));
  await wait(async () => { const s = await state(); return !s.proposalId && !s.readOnly; }, 'reject did not settle');
  const source = await state(); check(source.id === sourceId && source.revision === sourceRevision && !source.scene.objects.length && !source.scene.space3d?.nodes.length, 'candidate changed source');
  send('再生成一次规则盒');
  await wait(() => !document.querySelector('.preview-banner').hidden && ![...document.querySelector('.preview-banner').querySelectorAll('button')].find(b => b.textContent === '应用到画布')?.disabled, 'second candidate did not settle');
  click('应用到画布', document.querySelector('.preview-banner'));
  const applied = await wait(async () => { const s = await state(); return s.id !== sourceId && !s.readOnly && s; }, 'Apply did not open independent project');
  check(document.querySelectorAll('.chat-host .chat-message.user').length === 2, 'same Chat lost during Apply');
  await call('proposal.apply', { id: applied.proposal.id }).then(() => { throw new Error('duplicate Apply accepted'); }, error => check(error.code === 'conflict', 'duplicate Apply wrong error'));
  const userMessage=document.querySelector('.chat-message.user'), assistantMessage=document.querySelector('.chat-message.assistant');
  const bubble=getComputedStyle(userMessage.querySelector('.message-content'));
  check(bubble.fontSize==='12px' && bubble.lineHeight==='17.4px' && bubble.padding==='6px 8px','Chat bubble density');
  check(getComputedStyle(userMessage).alignSelf==='flex-end' && getComputedStyle(assistantMessage).alignSelf==='flex-start','Chat roles alignment');
  const copy=Object.getOwnPropertyDescriptor(navigator,'clipboard'); let copied='';
  Object.defineProperty(navigator,'clipboard',{configurable:true,value:{writeText:async text=>{copied=text;}}});
  userMessage.querySelector('[aria-label="复制消息"]').click(); await sleep(); check(copied==='生成一个规则盒','copy message');
  if(copy)Object.defineProperty(navigator,'clipboard',copy);else delete navigator.clipboard;
  userMessage.querySelector('[aria-label="引用消息"]').click(); check(!document.querySelector('.quote-preview').hidden,'quote preview');
  aria('收起 AI 助手').click(); aria('AI 助手').click(); check(document.querySelector('.quote-preview').textContent.includes('生成一个规则盒'),'quote lost on collapse'); aria('取消引用').click();
  let current = applied;
  const width = field('宽 · mm'); input(width, Number(width.value) + 10); click('更新作品'); current = await changed(current.revision);
  click('添加孔阵列'); click('更新作品'); current = await changed(current.revision);
  check(current.scene.space3d.definitions.some(d => d.extensions?.generator?.params?.holeArrays?.length), 'hole array edit not in SDK scene');
  const front = current.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  const parts = aria('选中板件'); parts.value = front.id; parts.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(() => [...document.querySelectorAll('button')].find(b => b.textContent === '编辑板面'), 'part selection failed');
  click('编辑板面'); await wait(async () => (await state()).view.mode === 'surface', 'surface did not open');
  send('在这块板面添加 HELLO 世界');
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.scene.objects.some(o => o.content === 'HELLO 世界') && s; }, 'continued Chat did not edit board');
  check(current.scene.space3d.surfaceBindings.some(b => b.nodeId === front.id && b.objectIds.some(id => current.scene.objects.find(o => o.id === id)?.content === 'HELLO 世界')), 'surface text binding missing');
  const text = current.scene.objects.find(o => o.content === 'HELLO 世界');
  await call('studio.select', { objectId: text.id });
  await wait(() => [...document.querySelectorAll('button')].find(b => b.textContent === '更新文字'), 'text inspector missing');
  input(field('文字'), 'UI 已更新'); click('更新文字'); current = await changed(current.revision);
  aria('撤销').click(); current = await changed(current.revision); check(current.scene.objects.some(o => o.content === 'HELLO 世界'), 'UI undo failed');
  aria('重做').click(); current = await changed(current.revision); check(current.scene.objects.some(o => o.content === 'UI 已更新'), 'UI redo failed');
  click('整体'); await wait(() => !aria('三维画布').hidden, '3D not displayed');
  click('爆炸'); await wait(() => document.querySelector('[aria-label="爆炸程度"]'), 'explode not displayed');
  click('装配'); await wait(() => document.querySelector('[aria-label="装配步骤"]'), 'assembly not displayed');
  click('排版'); await wait(() => !aria('二维画布').hidden, 'layout not displayed');
  aria('工程菜单').click(); input(field('作品名称'), '本机规则盒验收'); click('重命名'); current = await changed(current.revision);
  await wait(() => !document.querySelector('dialog'), 'rename dialog did not close');
  aria('工程菜单').click(); click('签出当前工作区');
  await wait(() => document.querySelector('dialog').textContent.includes('工作区已签出'), 'checkout did not complete');
  click('检查工作区'); await wait(() => document.querySelector('dialog').textContent.includes('工作区没有变化'), 'workspace check failed');
  click('从工作区刷新'); await wait(() => document.querySelector('dialog').textContent.includes('工作区内容没有变化'), 'token-bound refresh failed');
  document.querySelector('dialog button[aria-label="关闭"]').click();
  aria('工程菜单').click(); click('保存工程'); await wait(async () => !(await state()).dirty, 'save did not finish');
  click('导出工程归档');
  await wait(() => document.querySelector('dialog').textContent.includes('SDK 工程归档已导出'), 'archive export failed');
  const exportedRoot = (await state()).root;
  click('导入工程归档');
  await wait(async () => { const s = await state(); return s.root !== exportedRoot && !s.readOnly; }, 'archive did not import as independent project');
  await wait(() => !document.querySelector('dialog'), 'import dialog did not close');
  current = await state(); const savedRoot = current.root, savedTitle = current.title;
  const activeTab = document.querySelector('.project-tab.active'); check(activeTab, 'active tab missing'); activeTab.querySelector('.tab-close').click();
  await wait(() => document.querySelector('dialog h2')?.textContent === '关闭工程', 'close dialog missing'); click('关闭', document.querySelector('dialog footer'));
  await wait(async () => (await state())?.id !== current.id, 'project did not close');
  aria('首页').click();
  await wait(() => [...document.querySelectorAll('.work-card')].some(c => c.textContent.includes(savedTitle)), 'saved project absent from home recents');
  [...document.querySelectorAll('.work-card')].find(c => c.textContent.includes(savedTitle)).click();
  current = await wait(async () => { const s = await state(); return s?.root === savedRoot && s.id !== applied.id && s; }, 'recent project did not reopen');
  check(current.scene.objects.some(o => o.content === 'UI 已更新') && !current.dirty, 'reopen lost saved edit');
  click('加工');
  click('生成加工预览');
  current = await wait(async () => { const s = await state(); return s.cam?.target === 'layout' && !s.readOnly && s; }, 'layout CAM failed');
  check(current.cam?.plan?.operations?.length > 0, 'SDK plan missing operations');
  document.querySelector('[data-cam-view]').click();
  await wait(() => aria('二维画布').dataset.camPreview === current.cam.id, 'CAM did not display');
  click('编辑');
  if(document.querySelector('.chat-host').hidden) aria('AI 助手').click();
  send('开始后停止'); await wait(() => document.querySelector('.chat-message.assistant:last-child')?.textContent.includes('正在处理'), 'stop test stream missing');
  const pending=document.querySelector('.chat-message.assistant:last-child .chat-pending');
  check(pending && !pending.hidden && pending.querySelectorAll('.thinking-dots>span').length===3,'real pending dots missing');
  check(getComputedStyle(pending.querySelector('.thinking-dots>span:nth-child(2)')).animationDelay==='0.225s','pending animation cadence');
  aria('停止').click(); await wait(() => document.querySelector('[aria-label="发送"]') && !document.querySelector('.agent-status').textContent.includes('正在停止'), 'Core cancel did not drain');
  check(!(await state()).readOnly && pending.hidden, 'Stop left project locked or pending visible');
  aria('首页').click(); await wait(() => document.querySelector('h1'), 'home return failed');
  click('最近的工程 →'); const recentCount = (await call('app.bootstrap')).recent.length;
  check(document.querySelectorAll('.recent-card').length === recentCount, 'full recent list missing');
  click('移除记录', document.querySelector('.recent-card')); await wait(() => document.querySelector('dialog'), 'recent remove confirmation missing');
  click('移除', document.querySelector('dialog footer')); await wait(async () => (await call('app.bootstrap')).recent.length === recentCount - 1, 'recent removal failed');
  return { productionHomeSubmit: true, candidateRejectApply: true, sameChatContinued: true, parameterHoleSurfaceEdit: true,
    viewModes: true, undoRedo: true, projectMenuCheckoutRefresh: true, productionArchiveRoundtrip: true, productionRecentManagement: true, savedCloseReopen: true, productionCam: true, coreStopDrained: true };
}
