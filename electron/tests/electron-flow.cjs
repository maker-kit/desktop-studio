'use strict';
const { createServer } = require('node:http');
const { readFile } = require('node:fs/promises');
const { resolve } = require('node:path');

// Real production renderer + Core + SDK; the only model endpoint is this local fixture.
module.exports = async function productionFlow(window) {
  const fixture = JSON.parse(await readFile(resolve(__dirname, '../../../maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json')));
  fixture.design = { ...fixture.design, heightMm: 120, lid: { kind: 'removable', clearanceMm: .2 } };
  const requests = [];
  let turn = 0, firstRequest, releaseFirst;
  const arrived = new Promise(resolve => { firstRequest = resolve; });
  const responseGate = new Promise(resolve => { releaseFirst = resolve; });
  const server = createServer(async (request, response) => {
    try {
      if (request.method === 'GET' && request.url === '/v1/models') {
        response.writeHead(200, { 'Content-Type': 'application/json' });
        response.end(JSON.stringify({ data: [{ id: 'local-ui-contract', capabilities: ['chat', 'tools'], context_window: 65536 }] })); return;
      }
      const chunks = []; for await (const chunk of request) chunks.push(chunk);
      const payload = JSON.parse(Buffer.concat(chunks).toString()); requests.push(payload);
      if (requests.length === 1) { firstRequest(); await responseGate; }
      const user = [...payload.messages].reverse().find(m => m.role === 'user')?.content;
      const match = /<maker_context>(.*?)<\/maker_context>/.exec(typeof user === 'string' ? user : JSON.stringify(user));
      const scope = match ? JSON.parse(match[1]) : {};
      let delta, finish_reason;
      if (turn >= 10) {
        response.writeHead(200, { 'Content-Type': 'text/event-stream' });
        response.write('data: {"choices":[{"delta":{"content":"正在处理"}}]}\n\n'); return;
      }
      if (turn % 2 === 0) {
        const generate = turn < 4, parameters = turn === 4, updateText = turn === 8;
        delta = { tool_calls: [{ index: 0, id: `ui-local-${turn}`, type: 'function', function: {
          name: generate || parameters ? 'mako__furniture__generate' : 'mako__project__apply',
          arguments: JSON.stringify(generate || parameters ? { expected_revision: scope.project_revision, scope: 'whole_project',
            ...(parameters ? { action: 'edit' } : {}), design: { ...fixture.design, ...(parameters ? { widthMm: 320 } : {}) } }
            : { expected_revision: scope.project_revision, ...(updateText ? { object_id: scope.selected_object_id } : {}),
              text: updateText ? 'MY MAKER BOX' : 'MAKE ROOM', text_style: { sizeMm: 8 } }) } }] };
        finish_reason = 'tool_calls';
      } else { delta = { content: turn < 4 ? '方案已生成，请在画布应用。' : turn === 5 ? '已修改盒宽。' : '文字已经写入当前板面。' }; finish_reason = 'stop'; }
      turn++;
      response.writeHead(200, { 'Content-Type': 'text/event-stream' });
      response.end(`data: ${JSON.stringify({ choices: [{ index: 0, delta, finish_reason }] })}\n\ndata: [DONE]\n\n`);
    } catch (error) { response.writeHead(500); response.end(error.message); }
  });
  await new Promise((yes, no) => { server.once('error', no); server.listen(0, '127.0.0.1', yes); });
  try {
    const flow = window.webContents.executeJavaScript(`(${rendererFlow})(${JSON.stringify(`http://127.0.0.1:${server.address().port}/v1`)}, ${require('./electron-navigation.cjs')})`);
    let timeout;
    try {
      await Promise.race([arrived, flow.then(() => { throw new Error('flow ended before model request'); }),
        new Promise((_, reject) => { timeout = setTimeout(() => reject(new Error('first model request missing')), 15000); })]);
      await window.webContents.executeJavaScript(`(() => {
        if (document.querySelector('.home-prompt') || !document.querySelector('.workspace') || document.querySelector('.chat-host').hidden
          || document.querySelectorAll('.chat-message.user').length !== 1 || document.querySelector('.preview-banner')?.hidden !== true
          || !document.querySelector('.chat-pending:not([hidden])')) throw new Error('canvas/same Chat not visible before model response');
      })()`);
    } finally { clearTimeout(timeout); releaseFirst(); }
    const result = await flow;
    if (turn !== 10 || !JSON.stringify(requests[4].messages).includes('再生成一次规则盒')) throw new Error('Core conversation did not survive Apply');
    return { ...result, localModelRequests: requests.length, workspaceBeforeModelResponse: true };
  } finally { releaseFirst(); server.closeAllConnections(); await new Promise(resolveClosed => server.close(resolveClosed)); }
};

async function rendererFlow(baseUrl, navigate) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  // Observe actual drawing calls without reading pixels or exposing production
  // test hooks. Restore the prototypes when this isolated flow finishes.
  let meshDraws = 0, artworkDraws = 0, planePaths = 0, textureUploads = 0, frameMeshes = [], frameArtworks = [];
  const THREE = await import('three/webgpu');
  const beforeScene = THREE.Scene.prototype.onBeforeRender, afterMesh = THREE.Mesh.prototype.onAfterRender;
  const textureIds = new Set();
  const fill = CanvasRenderingContext2D.prototype.fill, stroke = CanvasRenderingContext2D.prototype.stroke;
  THREE.Scene.prototype.onBeforeRender = function (...args) {
    beforeScene.apply(this, args);
    if (this.children.some(object => object.userData.nodeId || object.userData.surfaceBindingId)) { frameMeshes = []; frameArtworks = []; }
  };
  THREE.Mesh.prototype.onAfterRender = function (...args) {
    afterMesh.apply(this, args);
    if (this.userData.surfaceBindingId) {
      artworkDraws++; frameArtworks.push([...this.matrixWorld.elements]);
      if (this.material.map && !textureIds.has(this.material.map.uuid)) { textureIds.add(this.material.map.uuid); textureUploads++; }
    } else if (this.userData.nodeId) { meshDraws++; frameMeshes.push([...this.matrixWorld.elements]); }
  };
  const observePlane = context => { if (context.canvas === document.querySelector('canvas[aria-label="二维画布"]')) planePaths++; };
  CanvasRenderingContext2D.prototype.fill = function (...args) { fill.apply(this, args); if (args[0] instanceof Path2D) observePlane(this); };
  CanvasRenderingContext2D.prototype.stroke = function (...args) { stroke.apply(this, args); if (args[0] instanceof Path2D) observePlane(this); };
  try {
  const sleep = () => new Promise(resolve => setTimeout(resolve, 20));
  const check = (value, message) => { if (!value) throw new Error(message + ' · ' + document.querySelector('#notifications').textContent); return value; };
  const wait = async (predicate, message, timeout = 15000) => {
    const until = Date.now() + timeout;
    while (Date.now() < until) { const value = await predicate(); if (value) return value; await sleep(); }
    throw new Error(message + ' · ' + document.body.textContent.slice(-5000));
  };
  const click = (text, root = document) => { const b = check([...root.querySelectorAll('button')].find(b => b.textContent.trim() === text), `missing button ${text}`); check(!b.disabled, `disabled button ${text}`); b.click(); };
  const aria = label => check(document.querySelector(`[aria-label="${label}"]`), `missing control ${label}`);
  const field = (label, root = document) => check([...root.querySelectorAll('label.field')].find(n => n.firstChild.textContent === label)?.querySelector('input,textarea,select'), `missing field ${label}`);
  const input = (element, value) => { element.value = value; element.dispatchEvent(new Event('input', { bubbles: true })); };
  const state = async () => (await call('app.bootstrap')).workspace;
  const changed = async revision => wait(async () => { const s = await state(); return !s.readOnly && s.revision > revision && s; }, 'SDK edit did not finish');
  const send = text => { input(aria('AI 对话输入'), text); aria('发送').click(); };
  await wait(() => document.querySelector('h1'), 'home did not mount');
  aria('设置').click(); aria('AI 模型设置').click();
  input(field('Base URL'), baseUrl); input(field('API Key'), 'local-ui-test-only');
  await wait(() => [...aria('模型选择').options].some(o => o.value === 'local-ui-contract'), 'model discovery missing');
  const model = aria('模型选择'); model.value = 'local-ui-contract'; model.dispatchEvent(new Event('change', { bubbles: true }));
  click('保存'); await wait(() => !document.querySelector('dialog'), 'model configuration failed');
  const homeInput = aria('今天想做点儿什么？'), homeSend = aria('开始创作');
  input(homeInput, '生成一个规则盒');
  homeInput.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true, cancelable: true })); homeSend.click();
  check(!document.querySelector('.home-prompt') && document.querySelector('.workspace') && !document.querySelector('.chat-host').hidden, 'nonempty submit awaited native/model response');
  const candidate = await wait(async () => { const s = await state(); return s?.proposal?.state === 'ready' && document.querySelector('[aria-label="发送"]') && !s.busy && s; }, 'home submit did not produce candidate');
  check(candidate.readOnly && candidate.proposalId && candidate.scene.space3d.nodes.length, 'candidate not readonly in canvas');
  const navigation = await navigate();
  await wait(() => meshDraws > 0 && !aria('三维画布').hidden, 'candidate SDK meshes did not draw');
  const sharedCanvas = aria('三维画布');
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
  check(bubble.fontSize==='12px' && Number.parseFloat(bubble.lineHeight)>0 && bubble.padding==='6px 8px','Chat compact spacing');
  check(getComputedStyle(userMessage).alignSelf==='flex-end' && getComputedStyle(assistantMessage).alignSelf==='flex-start','Chat roles alignment');
  const copy=Object.getOwnPropertyDescriptor(navigator,'clipboard'); let copied='';
  Object.defineProperty(navigator,'clipboard',{configurable:true,value:{writeText:async text=>{copied=text;}}});
  userMessage.querySelector('[aria-label="复制消息"]').click(); await sleep(); check(copied==='生成一个规则盒','copy message');
  if(copy)Object.defineProperty(navigator,'clipboard',copy);else delete navigator.clipboard;
  userMessage.querySelector('[aria-label="引用消息"]').click(); check(!document.querySelector('.quote-preview').hidden,'quote preview');
  aria('收起 AI 助手').click(); aria('AI 助手').click(); check(document.querySelector('.quote-preview').textContent.includes('生成一个规则盒'),'quote lost on collapse'); aria('取消引用').click();
  let current = applied;
  check(current.scene.space3d.definitions.some(d => d.extensions?.generator?.params?.widthMm === 300), 'initial box is not 300mm');
  const nodeIds = current.scene.space3d.nodes.map(n => n.id).sort();
  send('把同一个盒子的宽从300改成320毫米');
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.revision > applied.revision && s; }, 'same Chat parameter edit did not finish');
  check(current.id === applied.id && JSON.stringify(current.scene.space3d.nodes.map(n => n.id).sort()) === JSON.stringify(nodeIds)
    && current.scene.space3d.definitions.some(d => d.extensions?.generator?.params?.widthMm === 320)
    && document.querySelector('.preview-banner').hidden, 'parameter edit replaced project/IDs or required another Apply');
  check(Number(field('宽 · mm').value) === 320, 'inspector width did not follow SDK edit');
  const front = current.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  const parts = aria('选中板件'); parts.value = front.id; parts.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(() => [...document.querySelectorAll('button')].find(b => b.textContent === '编辑板面'), 'part selection failed');
  click('编辑板面'); await wait(async () => (await state()).view.mode === 'surface', 'surface did not open');
  const pathsBefore = planePaths;
  send('在这块板面添加 MAKE ROOM');
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.scene.objects.some(o => o.content === 'MAKE ROOM') && s; }, 'continued Chat did not edit board');
  check(current.scene.space3d.surfaceBindings.some(b => b.nodeId === front.id && b.objectIds.some(id => current.scene.objects.find(o => o.id === id)?.content === 'MAKE ROOM')), 'surface text binding missing');
  const text = current.scene.objects.find(o => o.content === 'MAKE ROOM');
  check(text.outlineD?.length > 0 && planePaths > pathsBefore && !aria('二维画布').hidden, 'SDK text outline did not reach local 2D drawing');
  const { sceneNodes, multiply } = await import('cavo://desktop/geometry.mjs');
  const binding = current.scene.space3d.surfaceBindings.find(b => b.nodeId === front.id);
  const world = multiply(sceneNodes(current.scene.space3d).find(n => n.id === front.id).world, binding.planeToDefinition);
  check(JSON.stringify(world.slice(0, 3)) === '[1,0,0]' && JSON.stringify(world.slice(4, 7)) === '[0,0,-1]'
    && JSON.stringify(world.slice(8, 11)) === '[0,-1,0]', 'front world U/V/outward normal mismatch');
  check(current.selection.objectId === text.id, 'new surface text not selected for continued editing');
  await wait(() => [...document.querySelectorAll('button')].find(b => b.textContent === '更新文字'), 'text inspector missing');
  const beforeText = current;
  send('把选中的同一个文字改成 MY MAKER BOX，不新增文字');
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.scene.objects.find(o => o.id === text.id)?.content === 'MY MAKER BOX' && s; }, 'same object Chat text edit failed');
  check(current.id === beforeText.id && current.scene.objects.length === beforeText.scene.objects.length && document.querySelector('.preview-banner').hidden, 'same object text edit created a duplicate/proposal');
  input(field('字号 · mm'), 8.5); click('更新文字'); current = await changed(current.revision);
  aria('撤销').click(); current = await changed(current.revision); check(current.scene.objects.some(o => o.id === text.id && o.content === 'MY MAKER BOX' && o.sizeMm === 8), 'UI undo failed');
  aria('重做').click(); current = await changed(current.revision); check(current.scene.objects.some(o => o.id === text.id && o.content === 'MY MAKER BOX' && o.sizeMm === 8.5), 'UI redo failed');
  const manualWidth = Number(field('W · mm').value) * 1.1, manualHeight = Number(field('H · mm').value) * 1.1;
  input(field('X · mm'), 18); input(field('Y · mm'), 20); input(field('W · mm'), manualWidth); input(field('H · mm'), manualHeight);
  click('应用位置与尺寸'); current = await changed(current.revision);
  const placedText = current.scene.objects.find(o => o.id === text.id);
  check(placedText?.content === 'MY MAKER BOX' && Math.abs(placedText.transform[0] - 1.1) < .0001
    && Math.abs(placedText.transform[3] - 1.1) < .0001 && placedText.transform[4] === 18 && placedText.transform[5] === 20
    && current.scene.space3d.surfaceBindings.find(b => b.id === binding.id)?.objectIds.includes(text.id), 'manual layout changed object/binding or did not reach SDK');
  const texturesBefore = artworkDraws;
  click('整体'); await wait(() => !aria('三维画布').hidden && artworkDraws > texturesBefore, 'front artwork did not draw in 3D');
  check(['webgpu', 'webgl2'].includes(aria('三维画布').dataset.renderBackend) && aria('三维画布').dataset.renderState === 'ready', 'three backend not ready');
  click('爆炸'); await wait(() => document.querySelector('[aria-label="爆炸程度"]'), 'explode not displayed');
  const originalView = await state(), savedScene = JSON.stringify(originalView.scene), originalTextures = textureUploads;
  const authorMatrices = sceneNodes(originalView.scene.space3d).map(n => n.world);
  const sameMatrices = expected => frameMeshes.length === expected.length && expected.every(a => frameMeshes.some(b => a.every((v, i) => Math.abs(v - b[i]) < .0001)));
  let explosion = aria('爆炸程度'); input(explosion, '0');
  await wait(() => sameMatrices(authorMatrices), 'zero explosion preview did not draw SDK transforms');
  check(explosion.isConnected && (await state()).view.explosion === originalView.view.explosion, 'transient drag wrote host or replaced range');
  explosion.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(async () => (await state()).view.explosion === 0, 'zero explosion confirmed as nonzero');
  explosion = aria('爆炸程度'); input(explosion, '1');
  await wait(() => !sameMatrices(authorMatrices), 'positive explosion did not move meshes');
  explosion.dispatchEvent(new PointerEvent('pointercancel', { bubbles: true }));
  await wait(() => sameMatrices(authorMatrices), 'cancelled explosion preview did not restore');
  check((await state()).view.explosion === 0, 'cancelled explosion changed host');
  input(explosion, '1'); explosion.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(async () => (await state()).view.explosion === 1, 'full explosion not confirmed');
  click('整体'); await wait(async () => (await state()).view.mode === 'whole', 'whole view missing');
  click('爆炸'); await wait(() => document.querySelector('[aria-label="爆炸程度"]')?.value === '1', 'explosion setting lost across mode switch');
  click('装配'); await wait(() => document.querySelector('[aria-label="装配步骤"]'), 'assembly not displayed');
  const steps = (await state()).view.assemblySteps;
  check(steps.length === 4 && steps.at(-1).label === '装入盒盖', 'assembly count/labels not derived from actual lidded box');
  for (let step = 0; step < steps.length; step++) {
    if (step) aria('下一步装配').click();
    await wait(async () => (await state()).view.assemblyStep === step && frameMeshes.length === steps[step].nodeIds.length, `assembly ${step} did not draw expected SDK parts`);
    check(aria('装配步骤').textContent.includes(steps[step].label), 'assembly label mismatch');
    check((frameArtworks.length > 0) === (step >= 2), 'front artwork did not follow assembly visibility');
  }
  check(aria('下一步装配').disabled && !aria('上一步装配').disabled, 'assembly terminal controls wrong');
  aria('上一步装配').click(); await wait(async () => (await state()).view.assemblyStep === steps.length - 2, 'previous assembly missing');
  check(textureUploads === originalTextures, 'view-only changes reuploaded surface textures');
  const afterViews = await state();
  check(afterViews.revision === originalView.revision && afterViews.headToken === originalView.headToken && JSON.stringify(afterViews.scene) === savedScene, 'view playback changed SDK project');
  const controls = document.querySelector('.view-controls').getBoundingClientRect(), viewportBounds = document.querySelector('.viewport-wrap').getBoundingClientRect();
  check(controls.left >= viewportBounds.left && controls.right <= viewportBounds.right && controls.bottom <= viewportBounds.bottom, '3D controls overflowed central canvas');
  const layoutPathsBefore = planePaths;
  click('排版'); await wait(() => !aria('二维画布').hidden && planePaths > layoutPathsBefore, 'sheet layout paths did not draw');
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
  check(current.scene.objects.some(o => o.content === 'MY MAKER BOX' && o.transform[4] === 18 && o.transform[5] === 20) && !current.dirty, 'reopen lost saved manual layout');
  click('编辑');
  const savedFront = current.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  const reopenedParts = aria('选中板件'); reopenedParts.value = savedFront.id; reopenedParts.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(() => [...document.querySelectorAll('button')].find(b => b.textContent === '编辑板面'), 'reopened front selection failed');
  click('编辑板面'); await wait(async () => (await state()).view.mode === 'surface', 'reopened surface did not open');
  click('加工');
  click('生成加工预览');
  current = await wait(async () => { const s = await state(); return s.cam?.target === 'surface' && s.cam.state === 'ready' && !s.readOnly && s; }, 'surface CAM failed');
  const board = current.cam;
  check(board.plan.operations.length > 0 && board.plan.operations.every(op => board.plan.surfaceBinding.objectIds.includes(op.sourceObjectId)), 'SDK plan escaped selected board');
  check(board.jobAvailable && board.job.coordinateSpace === 'surface-local' && board.job.unit === 'mm' && board.job.sizeBytes > 0
    && board.job.surfaceBindingId === current.selection.surfaceBindingId && !board.plan.panelLayoutId, 'board JobArtifact missing or substituted with sheet cutting');
  document.querySelector('[data-cam-view]').click();
  await wait(() => document.querySelector('[aria-label="二维加工画布"]')?.dataset.camPreview === current.cam.id, 'CAM did not display');
  check(aria('二维加工画布') === sharedCanvas, 'CAM allocated a second GPU canvas');
  // Protected test OSS/device APIs use an isolated controlled account. All AI
  // and local production actions above ran without an application login.
  aria('我的').click();
  document.querySelector('.account-section:not([hidden]) details').open = true; click('服务配置');
  input(field('账户 MCP'), 'https://cloud.invalid/user'); input(field('社区 MCP'), 'https://cloud.invalid/community');
  input(field('IoT 服务'), 'https://cloud.invalid'); input(field('对象存储服务'), 'https://cloud.invalid');
  field('仅本次会话；关闭后丢弃登录和设备身份').checked = true;
  click('保存服务配置'); await wait(() => document.querySelector('dialog').textContent.includes('操作已确认'), 'test cloud configuration failed');
  click('我的账户', document.querySelector('.account-nav'));
  input(field('账号'), 'contract'); input(field('密码'), 'test-only-password'); click('登录');
  await wait(() => document.querySelector('dialog').textContent.includes('contract · 仅本次会话'), 'controlled account login failed');
  click('我的设备', document.querySelector('.account-nav'));
  await wait(() => document.querySelector('dialog .device-row button:enabled'), 'controlled device did not load on entry');
  click('连接', document.querySelector('dialog .device-row'));
  await wait(async () => (await call('connections.status')).device.connection === 'connected'
    && document.querySelector('dialog').textContent.includes('操作已确认'), 'controlled device did not connect');
  document.querySelector('dialog button[aria-label="关闭"]').click(); await wait(() => !document.querySelector('dialog'), 'device dialog did not close');
  click('准备加工'); click('确认准备'); await wait(() => document.querySelector('[data-device-start]'), 'board preparation did not reach start confirmation');
  const timeline = async (root = document) => {
    root.querySelector('button[aria-label="作业详情"]').click();
    const dialog = document.querySelector('dialog');
    const states = [...dialog.querySelectorAll('.job-timeline li')].map(item => item.dataset.state).join(',');
    dialog.querySelector('button[aria-label="关闭"]').click();
    await wait(() => !dialog.isConnected, 'job details did not close');
    return states;
  };
  check((await timeline()) === 'done,done,done,done,done,pending', 'preflight or confirmation timeline incorrect');
  const prepared = (await call('connections.status')).device.preparation;
  check(prepared.scope.target === 'surface' && prepared.scope.surfaceBindingId === board.job.surfaceBindingId
    && prepared.artifactHash === board.job.sha256 && prepared.sizeBytes === board.job.sizeBytes && !prepared.startSent, 'prepared board identity differs or started early');
  const preparedDevice = (await call('connections.status')).device;
  check(document.querySelector('[data-device-runtime]')?.dataset.deviceRuntime === preparedDevice.runtimeId
    && document.querySelector('[data-device-job]')?.dataset.deviceJob === prepared.jobId, 'device identity is absent from production panel');
  check(!document.querySelector('[aria-label="权威设备作业进度"]'), 'invented device progress before running');
  click('确认启动…'); await wait(() => document.querySelector('dialog h2')?.textContent === '启动加工', 'board start confirmation absent');
  check(document.querySelector('dialog').textContent.includes('板面雕刻') && !(await call('connections.status')).device.preparation.startSent, 'start confirmation lost board scope');
  click('确认启动', document.querySelector('dialog footer'));
  await wait(() => document.querySelector('[aria-label="权威设备作业进度"]')?.value === 23, 'authoritative board progress absent');
  check((await timeline()).endsWith(',active'), 'running stage is not active');
  click('请求停止'); await wait(async () => (await call('connections.status')).device.preparation.stage === 'cancelled', 'board stop did not reach authoritative terminal');
  check(!(await state()).readOnly, 'board terminal left project locked');
  click('准备加工'); click('确认准备'); await wait(() => document.querySelector('[data-device-start]'), 'second board preparation failed');
  const finishing = (await call('connections.status')).device;
  check(finishing.preparation.jobId !== prepared.jobId && finishing.runtimeId === preparedDevice.runtimeId && !finishing.preparation.startSent, 'next job reused old identity or started before confirmation');
  click('确认启动…'); await wait(() => document.querySelector('dialog h2')?.textContent === '启动加工', 'finish start confirmation absent');
  click('确认启动', document.querySelector('dialog footer'));
  await wait(() => document.querySelector('[aria-label="权威设备作业进度"]')?.value === 23, 'finish run progress absent');
  await wait(async () => (await call('connections.status')).device.preparation.stage === 'finished', 'authoritative finish did not reach production UI');
  await wait(() => document.querySelector('[aria-label="权威设备作业进度"]')?.value === 100
    && document.querySelector('[data-device-job]')?.dataset.deviceJob === finishing.preparation.jobId
    && document.querySelector('[data-device-runtime]')?.dataset.deviceRuntime === finishing.runtimeId
    && document.querySelector('.device-panel')?.textContent.includes('已完成'), 'finished UI lost authority identity or progress');
  check(!(await state()).readOnly, 'finished job left the project locked');
  check((await timeline()) === 'done,done,done,done,done,done', 'finished timeline incomplete');
  click('准备加工'); click('确认准备');
  await wait(() => document.querySelector('[data-device-stage="failed"]'), 'load failure not shown at the load step');
  check((await timeline()) === 'done,done,error,pending,pending,pending'
    && !document.querySelector('[data-device-start]'), 'load failure state or reason incorrect');
  const { devicePanel } = await import('cavo://desktop/connections.mjs');
  const localPanel = document.createElement('div');
  devicePanel(localPanel, { state: { preparation: { step: 2, stage: 'awaiting_loaded', uploaded: false } } });
  check((await timeline(localPanel)) === 'done,active,pending,pending,pending', 'local transfer incorrectly claimed OSS upload');

  click('编辑');
  if(document.querySelector('.chat-host').hidden) aria('AI 助手').click();
  send('开始后停止'); await wait(() => document.querySelector('.chat-message.assistant:last-child')?.textContent.includes('正在处理'), 'stop test stream missing');
  const pending=document.querySelector('.chat-message.assistant:last-child .chat-pending');
  check(pending && !pending.hidden && pending.querySelectorAll('.thinking-dots>span').length===3,'real pending dots missing');
  check(getComputedStyle(pending.querySelector('.thinking-dots>span:nth-child(2)')).animationDelay==='0.225s','pending animation cadence');
  aria('停止').click(); await wait(() => document.querySelector('[aria-label="发送"]') && !document.querySelector('.agent-status').textContent.includes('正在停止'), 'Core cancel did not drain');
  check(!(await state()).readOnly && pending.hidden, 'Stop left project locked or pending visible');
  aria('首页').click(); await wait(() => document.querySelector('h1'), 'home return failed');
  click('最近的工程'); await wait(() => document.querySelector('#recent-projects'), 'dedicated recent page missing'); const recentCount = (await call('app.bootstrap')).recent.length;
  check(document.querySelectorAll('.recent-card').length === recentCount, 'full recent list missing');
  click('移除记录', document.querySelector('.recent-card')); await wait(() => document.querySelector('dialog'), 'recent remove confirmation missing');
  click('移除', document.querySelector('dialog footer')); await wait(async () => (await call('app.bootstrap')).recent.length === recentCount - 1, 'recent removal failed');
  return { ...navigation, candidateMeshDrawn: true, frontArtworkDrawn3d: true, frontTextDrawn2d: true, sheetLayoutDrawn: true, frontYDownFrame: true,
    sameChatParameterEdit: true, sameProjectWidth300to320: true, sameObjectTextEdit: true, myMakerBoxManualLayout: true, makeRoomFrontSurface: true, productionHomeSubmit: true, candidateRejectApply: true, sameChatContinued: true,
    viewModes: true, explosionZeroConfirmed: true, explosionDragTransient: true, explosionCancelRestores: true, assemblyPartsDrawn: true,
    assemblyLabelsAndLimits: true, viewTexturesReused: true, viewPlaybackPreservesSdk: true,
    undoRedo: true, projectMenuCheckoutRefresh: true, productionArchiveRoundtrip: true, productionRecentManagement: true, savedCloseReopen: true,
    productionSurfaceCam: true, sharedGpuCanvasForCamAnd3d: true, boardArtifactIdentity: true, visibleRuntimeJobIdentity: true, controlledDevicePrepareStartProgressStop: true,
    controlledDevicePrepareStartProgressFinish: true, deviceTimelineLoadFailure: true, localTimelineOmitsOss: true, realCloudMqttVerified: false, physicalDeviceVerified: false, coreStopDrained: true };
  } finally {
    THREE.Scene.prototype.onBeforeRender = beforeScene; THREE.Mesh.prototype.onAfterRender = afterMesh;
    CanvasRenderingContext2D.prototype.fill = fill; CanvasRenderingContext2D.prototype.stroke = stroke;
  }
}
