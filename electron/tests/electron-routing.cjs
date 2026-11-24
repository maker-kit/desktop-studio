'use strict';
const assert = require('node:assert/strict');

module.exports = async function routingUI(window) {
  const gateway = await (await import('./helpers/routing.mjs')).routingFixture();
  try {
    await window.webContents.executeJavaScript(`(${prepareAuto})(${JSON.stringify(gateway.baseUrl)})`);
    await gateway.started;
    assert.equal(gateway.requests.some(r => r.model === 'route-manual'), false);
    assert.equal(gateway.requests.some(r => ['auto', 'vision-only', 'unknown-tools', 'image-generator'].includes(r.model)), false);
    gateway.release();
    const flow = await window.webContents.executeJavaScript(`(${finishAuto})()`);
    assert.deepEqual(gateway.requests.map(r => r.model), ['route-primary', 'route-backup', 'route-backup', 'route-manual']);
    gateway.catalogMode = 'empty';
    const empty = await window.webContents.executeJavaScript(`(${refreshRetains})('empty')`);
    gateway.catalogMode = 'failed';
    const failed = await window.webContents.executeJavaScript(`(${refreshRetains})('failed')`);
    return { routing: { ...flow, emptyRefresh: empty, failedRefresh: failed, models: gateway.requests.map(r => r.model) } };
  } finally { await gateway.close(); }
};

async function prepareAuto(baseUrl) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const check = (value, message) => { if (!value) throw new Error(message + ' · ' + document.querySelector('#notifications').textContent); return value; };
  const wait = async (predicate, message) => {
    const until = Date.now() + 15000;
    while (Date.now() < until) { if (await predicate()) return; await new Promise(r => setTimeout(r, 20)); }
    throw new Error(message + ' · ' + document.body.textContent.slice(-1800));
  };
  const aria = label => check(document.querySelector(`[aria-label="${label}"]`), `missing ${label}`);
  const field = label => check([...document.querySelectorAll('label.field')].find(n => n.firstChild.textContent === label)?.querySelector('input,select'), `missing field ${label}`);
  const input = (n, value) => { n.value = value; n.dispatchEvent(new Event('input', { bubbles: true })); };
  const click = label => { const n = check([...document.querySelectorAll('button')].find(n => n.textContent.trim() === label), `missing ${label}`); check(!n.disabled, `disabled ${label}`); n.click(); };
  aria('设置').click(); aria('AI 模型设置').click();
  check(aria('模型选择').value === 'auto' && aria('模型选择').options[0].value === 'auto', 'Auto was not first/default');
  input(field('Base URL'), baseUrl); input(field('API Key'), 'routing-ui-fixture-only'); click('连接模型');
  await wait(() => document.querySelector('dialog').textContent.includes('连接配置已保存'), 'save failed'); aria('关闭').click();
  if (!document.querySelector('[aria-label="本轮模型"]') || document.querySelector('.chat-host').hidden) aria('AI 助手').click();
  const select = aria('本轮模型');
  check(select.value === 'auto', 'Chat default not Auto'); aria('刷新模型列表').click();
  await wait(() => !aria('刷新模型列表').disabled && select.options.length === 6, 'discovery missing/unsupported catalog');
  check(select.value === 'auto' && ![...select.options].some(o => o.value === 'image-generator'), 'refresh replaced Auto or exposed image generator');
  input(aria('今天想做点儿什么？'), 'route-auto'); aria('开始创作').click();
  await wait(() => document.querySelector('.message-model[data-actual-model="route-backup"]'), 'real Core backup model not shown');
  const model = aria('本轮模型'); check(!model.disabled, 'running selection was locked');
  const draft = aria('AI 对话输入'); input(draft, 'preserved draft\n第二行');
  model.value = 'route-manual'; model.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(async () => !model.disabled && (await call('app.bootstrap')).settings.agent.model === 'route-manual', 'manual preference not saved during run');
  check(draft.value === 'preserved draft\n第二行', 'switch lost draft');
  aria('刷新模型列表').click(); await wait(() => !aria('刷新模型列表').disabled, 'refresh did not settle');
  check(model.value === 'route-manual' && draft.value === 'preserved draft\n第二行', 'refresh overwrote running choice/draft');
  check(document.querySelectorAll('.chat-message.user').length === 1 && aria('停止'), 'running Chat was recreated');
}

async function finishAuto() {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const check = (value, message) => { if (!value) throw new Error(message); return value; };
  const wait = async (predicate, message) => {
    const until = Date.now() + 15000;
    while (Date.now() < until) { const value = await predicate(); if (value) return value; await new Promise(r => setTimeout(r, 20)); }
    throw new Error(message + ' · ' + document.body.textContent.slice(-1800));
  };
  const aria = label => check(document.querySelector(`[aria-label="${label}"]`), `missing ${label}`);
  const input = (n, value) => { n.value = value; n.dispatchEvent(new Event('input', { bubbles: true })); };
  const state = async () => (await call('app.bootstrap')).workspace;
  const settled = () => wait(async () => { const s = await state(); return document.querySelector('[aria-label="发送"]') && !s.readOnly && s; }, 'run did not end');
  const s = await settled();
  check(s.scene.objects.filter(o => o.content === 'ROUTED ONCE').length === 1, 'real SDK successful write not exactly once');
  const route = check(document.querySelector('.chat-message.assistant .message-model[data-actual-model]'), 'actual route status missing');
  check(route.dataset.actualModel === 'route-backup' && route.textContent.includes('已切换至 route-backup'), `Core switch/usage not shown: ${[...document.querySelectorAll('.message-model')].map(n => n.textContent).join(' | ')}`);
  check(aria('本轮模型').value === 'route-manual', 'actual route overwrote next-run choice');
  check(aria('AI 对话输入').value === 'preserved draft\n第二行', 'completion lost edited draft');
  input(aria('AI 对话输入'), 'manual-next'); aria('发送').click(); await settled();
  check(document.querySelectorAll('.chat-message.user').length === 2, 'model switch recreated Chat');
  check([...document.querySelectorAll('.message-model')].at(-1).dataset.actualModel === 'route-manual', 'manual next run not displayed');
  const model = aria('本轮模型'); model.value = 'auto'; model.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(async () => !model.disabled && (await call('app.bootstrap')).settings.agent.automatic, 'Auto choice did not persist');
  aria('设置').click(); aria('AI 模型设置').click();
  check(aria('模型选择').value === 'auto', 'settings lost Auto preference');
  const selection = aria('模型选择'); selection.value = 'route-manual'; selection.dispatchEvent(new Event('change', { bubbles: true }));
  const context = check(document.querySelector('dialog input[type="number"]'), 'manual context missing'); input(context, '65536');
  const save = [...document.querySelectorAll('button')].find(n => n.textContent.trim() === '连接模型'); save.click();
  await wait(async () => {
    const agent = (await call('app.bootstrap')).settings.agent;
    return !save.disabled && !agent.automatic && agent.model === 'route-manual' && agent.candidates.find(c => c.model === 'route-manual')?.context_profile?.effective_context_tokens === 65536;
  }, 'manual model/context settings not persisted');
  check(model.value === 'route-manual', 'manual settings did not update same Chat');
  selection.value = 'auto'; selection.dispatchEvent(new Event('change', { bubbles: true }));
  for (const box of document.querySelectorAll('.model-candidate input')) if (box.checked !== (box.getAttribute('aria-label') === 'Auto 候选 route-backup')) box.click();
  save.click();
  await wait(() => !save.disabled && document.querySelector('dialog').textContent.includes('连接配置已保存'), 'candidate selection save failed'); aria('关闭').click();
  check(model.value === 'auto' && model.options.length === 2, 'saved candidate subset not reflected in same Chat');
  input(aria('AI 对话输入'), 'refresh draft\n完整保留');
  return { productionHome: true, actualCoreModels: true, frozenRun: true, successfulWrites: 1, manualNextRun: true, savedManualContext: true, savedAutoCandidates: true };
}

async function refreshRetains(mode) {
  const button = document.querySelector('[aria-label="刷新模型列表"]'), model = document.querySelector('[aria-label="本轮模型"]');
  const before = [...model.options].map(o => o.value).join(',');
  if (!button || button.disabled) throw new Error('refresh not ready'); button.click();
  const until = Date.now() + 15000;
  while (button.disabled && Date.now() < until) await new Promise(r => setTimeout(r, 20));
  if (button.disabled || model.value !== 'auto' || [...model.options].map(o => o.value).join(',') !== before || document.querySelector('[aria-label="AI 对话输入"]').value !== 'refresh draft\n完整保留') throw new Error(`${mode} refresh lost selection/catalog/draft`);
  if (mode === 'failed' && !document.querySelector('#notifications').textContent.includes('模型列表读取失败')) throw new Error('failed refresh not visible');
  return true;
}
