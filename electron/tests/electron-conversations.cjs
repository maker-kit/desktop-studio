'use strict';
const assert = require('node:assert/strict');
const { createServer } = require('node:http');
const { readFile } = require('node:fs/promises');
const { resolve } = require('node:path');

module.exports = async function conversationUI(window) {
  const fixture = JSON.parse(await readFile(resolve(__dirname, '../../../maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json')));
  const requests = [], stages = new Map();
  const server = createServer(async (request, response) => {
    try {
      if (request.method === 'GET' && request.url === '/v1/models') {
        response.writeHead(200, { 'Content-Type': 'application/json' });
        response.end(JSON.stringify({ data: [{ id: 'local-lifecycle', capabilities: ['chat', 'tools'], context_window: 65536 }] })); return;
      }
      const chunks = []; for await (const c of request) chunks.push(c);
      const payload = JSON.parse(Buffer.concat(chunks).toString());
      const latest = [...payload.messages].reverse().find(m => m.role === 'user');
      const content = typeof latest?.content === 'string' ? latest.content : JSON.stringify(latest?.content);
      const scope = JSON.parse(/<maker_context>(.*?)<\/maker_context>/.exec(content)[1]);
      const goal = content.split('\n')[0], stage = stages.get(goal) || 0; stages.set(goal, stage + 1);
      requests.push({ goal, payload });
      response.writeHead(200, { 'Content-Type': 'text/event-stream' });
      if (goal === 'life-drain') { response.write('data: {"choices":[{"delta":{"content":"等待真实停止"}}]}\n\n'); return; }
      let delta = { content: '本轮已结束，修改以执行记录为准。' }, finish_reason = 'stop';
      if ((['life-A', 'life-C'].includes(goal) && stage < 2) || (['life-D', 'life-board'].includes(goal) && stage === 0)) {
        const text = goal === 'life-board';
        delta = { tool_calls: [{ index: 0, id: `${goal}-${stage}`, type: 'function', function: {
          name: text ? 'mako__project__apply' : 'mako__furniture__generate',
          arguments: JSON.stringify(text ? { expected_revision: scope.project_revision, text: 'MAKE ROOM', text_style: { sizeMm: 8 } }
            : { expected_revision: scope.project_revision, scope: 'whole_project', design: { ...fixture.design, widthMm: 300 + stage * 10 } }) } }] };
        finish_reason = 'tool_calls';
      }
      response.end(`data: ${JSON.stringify({ choices: [{ index: 0, delta, finish_reason }] })}\n\ndata: [DONE]\n\n`);
    } catch (error) { response.end(`data: ${JSON.stringify({ error: error.message })}\n\n`); }
  });
  await new Promise((yes, no) => { server.once('error', no); server.listen(0, '127.0.0.1', yes); });
  try {
    const result = await window.webContents.executeJavaScript(`(${productionConversationUI})(${JSON.stringify(`http://127.0.0.1:${server.address().port}/v1`)})`);
    const first = goal => { const entry = requests.find(r => r.goal === goal); assert.ok(entry, `model request missing ${goal}`); return entry.payload.messages; };
    assert.ok(first('life-tab').some(m => JSON.stringify(m).includes('life-C')), 'tab/Apply lost Core history');
    for (const goal of ['life-C', 'life-applied-reset', 'life-reopen', 'life-after-reset']) {
      const messages = first(goal);
      assert.equal(messages.filter(m => m.role === 'user').length, 1, `${goal} inherited hidden history`);
      assert.equal(messages.some(m => m.role === 'tool' || JSON.stringify(m).includes('life-A')), false);
    }
    assert.equal(first('life-reopen').some(m => JSON.stringify(m).includes('life-board')), false);
    assert.equal(first('life-after-reset').some(m => JSON.stringify(m).includes('life-drain')), false);
    return result;
  } finally { server.closeAllConnections(); await new Promise(resolveClosed => server.close(resolveClosed)); }
};

async function productionConversationUI(baseUrl) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const check = (value, message) => { if (!value) throw new Error(message + ' · ' + document.querySelector('#notifications').textContent); return value; };
  const wait = async (predicate, message) => {
    const until = Date.now() + 15000;
    while (Date.now() < until) { const result = await predicate(); if (result) return result; await new Promise(r => setTimeout(r, 20)); }
    throw new Error(message + ' · ' + document.body.textContent.slice(-2500));
  };
  const aria = label => check(document.querySelector(`[aria-label="${label}"]`), `missing ${label}`);
  const click = (label, root = document) => { const b = check([...root.querySelectorAll('button')].find(n => n.textContent.trim() === label), `missing button ${label}`); check(!b.disabled, `disabled ${label}`); b.click(); };
  const field = label => check([...document.querySelectorAll('label.field')].find(n => n.firstChild.textContent === label)?.querySelector('input,textarea,select'), `missing field ${label}`);
  const input = (n, value) => { n.value = value; n.dispatchEvent(new Event('input', { bubbles: true })); };
  const state = async () => (await call('app.bootstrap')).workspace;
  const settled = async () => wait(async () => { const s = await state(); return !s.busy && !s.readOnly && document.querySelector('[aria-label="发送"]') && s; }, 'turn did not settle');
  const send = text => { input(aria('AI 对话输入'), text); const b = aria('发送'); check(!b.disabled, 'send disabled'); b.click(); };
  const expiredIds = new Map();
  const unsubscribe = window.cavo.onEvent(({ type, payload }) => {
    if (type === 'agent' && payload.proposal?.state === 'expired') expiredIds.set(payload.projectId, payload.proposal.id);
  });
  const cards = () => [...document.querySelectorAll('.chat-host .proposal-card')];
  const card = id => cards().find(n => n.dataset.proposalId === id);
  const readyCard = id => {
    const n = card(id);
    return n?.dataset.proposalState === 'ready' && n.querySelector('.primary:not(:disabled)')
      && [...n.querySelectorAll('button')].some(b => b.textContent === '拒绝' && !b.disabled) && n;
  };
  const appliedCard = id => {
    const n = card(id);
    return ['opened', 'applied'].includes(n?.dataset.proposalState) && n.querySelector('.notice')?.textContent === '已应用'
      && !n.querySelector('button') && n;
  };
  aria('首页').click(); await wait(() => document.querySelector('.home-prompt'), 'home missing');
  aria('设置').click(); aria('AI 模型设置').click();
  input(field('Base URL'), baseUrl); input(field('API Key'), 'local-lifecycle-only');
  await wait(() => [...aria('模型选择').options].some(o => o.value === 'local-lifecycle'), 'model discovery missing');
  const model = aria('模型选择'); model.value = 'local-lifecycle'; model.dispatchEvent(new Event('change', { bubbles: true }));
  click('保存'); await wait(() => !document.querySelector('dialog'), 'model configuration failed');
  input(aria('今天想做点儿什么？'), 'life-A'); aria('开始创作').click();
  const preview = await wait(async () => { const s = await state(); return s.proposalId && !s.busy && document.querySelector('[aria-label="发送"]') && s; }, 'two candidates not ready');
  const newest = preview.proposalId, sourceId = preview.id;
  const oldId = check(expiredIds.get(sourceId), 'host did not expire older same-run candidate');
  check(oldId !== newest && cards().length === 1 && !card(oldId) && readyCard(newest), 'should show only the latest ready card with its actions');
  check([...document.querySelectorAll('.canvas-tools button')].every(b => b.getAttribute('aria-label') === '适合画布 · F'), 'candidate exposed formal view/edit controls');
  aria('适合画布 · F').click();
  for (const mode of ['layout', 'explode', 'assembly', 'surface'])
    await call('studio.view', { mode }).then(() => { throw new Error(`candidate wrote source view ${mode}`); }, e => check(e.code === 'conflict', 'view boundary wrong error'));
  await call('proposal.apply', { id: oldId }).then(() => { throw new Error('older candidate Apply accepted'); }, e => check(e.code === 'conflict', 'older candidate wrong error'));
  aria('开启新对话').click();
  await wait(async () => { const s = await state(); return !s.proposalId && !s.readOnly && document.querySelectorAll('.chat-message').length === 0 && s; }, 'UI reset left preview/old Chat');
  const reset = await state();
  check(reset.id === sourceId && reset.revision === preview.revision && !(reset.scene.space3d?.nodes?.length) && reset.view.mode === 'whole', 'reset changed source data/view');
  await call('proposal.apply', { id: newest }).then(() => { throw new Error('reset candidate Apply accepted'); }, e => check(e.code === 'conflict', 'reset candidate wrong error'));
  send('life-C');
  const next = await wait(async () => { const s = await state(); return s.proposalId && !s.busy && document.querySelector('[aria-label="发送"]') && s; }, 'new reset conversation blocked');
  const replaced = check(expiredIds.get(sourceId), 'second turn did not expire its older same-run candidate');
  check(replaced !== oldId && replaced !== next.proposalId && !card(replaced), 'second turn showed the expired card');
  unsubscribe();
  click('应用到画布', check(readyCard(next.proposalId), 'ready actions missing'));
  let applied = await wait(async () => { const s = await state(); return s.id !== sourceId && !s.readOnly && appliedCard(next.proposalId) && s; }, 'Apply or non-interactive applied card missing');
  check(cards().length === 1 && !card(replaced), 'conversation adoption replay showed the expired card');
  check(document.querySelectorAll('.chat-message.user').length === 1 && document.querySelector('.chat-message.user').textContent.includes('life-C'), 'Apply lost same Chat');
  document.querySelector(`[data-project-id="${sourceId}"]>button`).click(); await wait(async () => (await state()).id === sourceId, 'source tab missing');
  await call('proposal.apply', { id: next.proposalId }).then(() => { throw new Error('Apply accepted on old source tab'); }, e => check(e.code === 'conflict', 'opened candidate error'));
  document.querySelector(`[data-project-id="${applied.id}"]>button`).click(); await wait(async () => (await state()).id === applied.id, 'return tab missing');
  check(document.querySelector('.chat-message.user').textContent.includes('life-C') && appliedCard(next.proposalId) && !card(replaced), 'tab return changed Chat or candidate history');
  send('life-tab'); await settled();
  send('life-D');
  const sameTitle = await wait(async () => {
    const s = await state(); return !s.busy && readyCard(s.proposalId) && s;
  }, 'new same-title ready card did not appear');
  check(sameTitle.proposalId !== next.proposalId && appliedCard(next.proposalId)
    && card(next.proposalId).querySelector('strong').textContent === readyCard(sameTitle.proposalId).querySelector('strong').textContent,
  'separate same-title proposals should both appear');
  const firstAppliedId = applied.id;
  click('应用到画布', readyCard(sameTitle.proposalId));
  applied = await wait(async () => {
    const s = await state(); return s.id !== firstAppliedId && !s.readOnly && appliedCard(sameTitle.proposalId) && s;
  }, 'second same-title Apply missing');
  check(cards().length === 2 && appliedCard(next.proposalId) && !card(replaced), 'restored Chat should keep both successful IDs and no expired card');
  aria('开启新对话').click(); await wait(() => !document.querySelectorAll('.chat-message').length && !document.querySelectorAll('.proposal-card').length && !aria('开启新对话').disabled, 'adopted proposal survived new Chat');
  send('life-applied-reset'); await settled();
  check(!document.querySelectorAll('.proposal-card').length, 'opened proposal reappeared in new Chat');
  const front = applied.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  aria('选中板件').value = front.id; aria('选中板件').dispatchEvent(new Event('change', { bubbles: true }));
  await wait(() => [...document.querySelectorAll('button')].some(n => n.textContent === '编辑板面'), 'front selection missing'); click('编辑板面');
  await wait(async () => (await state()).view.mode === 'surface', 'surface missing');
  send('life-board'); await settled();
  check((await state()).scene.objects.some(o => o.content === 'MAKE ROOM'), 'saved board text missing');
  const title = `生命周期盒-${Date.now()}`;
  aria('工程菜单').click(); input(field('作品名称'), title); click('重命名'); await wait(() => !document.querySelector('dialog'), 'rename missing');
  aria('工程菜单').click(); click('保存工程'); await wait(async () => !(await state()).dirty, 'save missing'); aria('关闭').click();
  const saved = await state();
  document.querySelector('.project-tab.active .tab-close').click(); await wait(() => document.querySelector('dialog h2')?.textContent === '关闭工程', 'close missing');
  click('关闭', document.querySelector('dialog footer')); await wait(async () => (await state()).id !== saved.id, 'close not settled');
  aria('首页').click();
  const recent = await wait(() => [...document.querySelectorAll('.work-card')].find(n => n.textContent.includes(title)), 'saved recent missing'); recent.click();
  const reopened = await wait(async () => { const s = await state(); return s.root === saved.root && s.id !== saved.id && s; }, 'same root not reopened');
  if (document.querySelector('.chat-host').hidden) aria('AI 助手').click();
  check(document.querySelectorAll('.chat-message').length === 0 && reopened.headToken === saved.headToken
    && JSON.stringify(reopened.scene) === JSON.stringify(saved.scene), 'reopen history/content/HEAD mismatch');
  send('life-reopen'); await settled();
  send('life-drain'); await wait(() => document.querySelector('.chat-message.assistant:last-child')?.textContent.includes('等待真实停止'), 'stream not reached');
  aria('开启新对话').click(); await wait(() => !document.querySelectorAll('.chat-message').length && document.querySelector('[aria-label="发送"]') && !aria('发送').disabled, 'new conversation did not cancel/drain');
  check(!(await state()).readOnly, 'reset left project locked');
  send('life-after-reset'); await settled();
  return { uiNewConversationExpiresCandidate: true, uiSameRunReplacementHidesOldCard: true, hostRejectsOldCandidate: true,
    uiAppliedCardHasNoActions: true, uiChatRestoreKeepsSameTitleSuccesses: true,
    candidateViewingPreservesSource: true, uiTabAndApplyPreserveChat: true, uiSameRootReopenFreshCore: true,
    uiNewConversationCancelDrained: true, savedBindingsHeadPreserved: true,
    chatComputedLineHeight: getComputedStyle(document.querySelector('.message-content')).lineHeight, qtChatLeadingMeasured: false };
}
