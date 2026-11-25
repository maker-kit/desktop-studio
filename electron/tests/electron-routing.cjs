'use strict';
const assert = require('node:assert/strict');

module.exports = async function routingUI(window, restartHost) {
  const gateway = await (await import('./helpers/routing.mjs')).routingFixture();
  try {
    await window.webContents.executeJavaScript(`(${optionalAccount})()`);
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
    const settingsFailure = await window.webContents.executeJavaScript(`(${failedSettings})()`);
    gateway.catalogMode = 'ok';
    gateway.catalog.find(c => c.id === 'route-primary').type = 'image_generation';
    gateway.catalog.find(c => c.id === 'route-backup').capabilities = { chat: false };
    gateway.catalog.find(c => c.id === 'unknown-tools').context_window = 65536;
    await window.webContents.executeJavaScript(`(${refreshExclusions})('draft')`);
    const from = gateway.requests.length;
    await window.webContents.executeJavaScript(`(${sendBoundary})('unknown-tools','manual-unknown-profile')`);
    delete gateway.catalog.find(c => c.id === 'route-primary').type;
    gateway.catalog.find(c => c.id === 'route-backup').capabilities = ['chat', 'tools'];
    await window.webContents.executeJavaScript(`(${refreshExclusions})('restore')`);
    gateway.catalog.find(c => c.id === 'route-primary').capabilities = { chat: false };
    gateway.catalog.find(c => c.id === 'route-backup').type = 'image_generation';
    await window.webContents.executeJavaScript(`(${refreshExclusions})('live')`);
    await window.webContents.executeJavaScript(`(${sendBoundary})('auto','auto-after-exclusion')`);
    assert.deepEqual(gateway.requests.slice(from).map(r => r.model), ['unknown-tools', 'route-manual']);
    gateway.catalogMode = 'failed';
    const firstRestart = await restartHost();
    await window.webContents.executeJavaScript(`(${restoredConnection})('auto')`);
    await window.webContents.executeJavaScript(`(${sendBoundary})('auto','restored-auto-first')`);
    await window.webContents.executeJavaScript(`(${sendBoundary})('auto','restored-auto-continued')`);
    await window.webContents.executeJavaScript(`(${selectManual})()`);
    const secondRestart = await restartHost();
    await window.webContents.executeJavaScript(`(${restoredConnection})('route-manual')`);
    await window.webContents.executeJavaScript(`(${sendBoundary})('route-manual','restored-manual-first')`);
    assert.notEqual(firstRestart.pid, firstRestart.previousPid);
    assert.notEqual(secondRestart.pid, secondRestart.previousPid);
    return { optionalAccount: true, settingsFailure, explicitExclusions: true, unknownManual: true,
      secureStorage: { realSafeStorage: true, hostReplacements: 2, autoOfflineFirstAndContinued: true, manualPreference: true },
      routing: { ...flow, emptyRefresh: empty, failedRefresh: failed, models: gateway.requests.map(r => r.model) } };
  } finally { await gateway.close(); }
};

async function refreshExclusions(mode) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const wait = async fn => { const end = Date.now() + 12000; while (Date.now() < end) { if (await fn()) return; await new Promise(r => setTimeout(r, 20)); } throw new Error('catalog exclusion UI did not settle'); };
  const aria = label => { const n = document.querySelector(`[aria-label="${label}"]`); if (!n) throw new Error('missing ' + label); return n; };
  if (mode === 'draft') {
    aria('设置').click(); aria('AI 模型设置').click();
    await wait(() => document.querySelector('dialog [role="status"]').textContent.includes('已获取 3 个模型'));
    const values = [...aria('模型选择').options].map(o => o.value);
    if (values.includes('route-primary') || values.includes('route-backup')) throw new Error('draft resurrected explicitly excluded model');
    const before = (await call('app.bootstrap')).settings.agent;
    if (!before.candidates.some(c => c.model === 'route-primary')) throw new Error('draft applied before Save');
    [...document.querySelectorAll('dialog button')].find(n => n.textContent.trim() === '保存').click();
    await wait(() => !document.querySelector('dialog'));
  } else {
    const refresh = aria('刷新模型列表'); if (refresh.disabled) throw new Error('refresh disabled'); refresh.click();
    await wait(() => !refresh.disabled);
  }
  const agent = (await call('app.bootstrap')).settings.agent;
  if (mode === 'restore') {
    if (!agent.candidates.some(c => c.model === 'route-primary' && c.capabilities.includes('chat'))) throw new Error('positive catalog did not restore model');
  } else if (agent.candidates.some(c => ['route-primary', 'route-backup'].includes(c.model))) throw new Error('host retained excluded gateway candidate');
}

async function sendBoundary(model, text) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const wait = async fn => { const end = Date.now() + 15000; while (Date.now() < end) { if (await fn()) return; await new Promise(r => setTimeout(r, 20)); } throw new Error('restored production Chat did not settle: ' + document.querySelector('#notifications').textContent); };
  const input = (n, value) => { if (!n) throw new Error('missing prompt input'); n.value = value; n.dispatchEvent(new Event('input', { bubbles: true })); };
  const select = document.querySelector('[aria-label="本轮模型"]');
  if (!select) throw new Error('restored model selector missing');
  select.value = model; select.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(async () => { const a = (await call('app.bootstrap')).settings.agent; return !select.disabled && (model === 'auto' ? a.automatic : a.model === model && !a.automatic); });
  const home = document.querySelector('[aria-label="今天想做点儿什么？"]');
  const previous = document.querySelectorAll('.chat-message.user').length;
  if (home) { input(home, text); document.querySelector('[aria-label="开始创作"]').click(); }
  else { input(document.querySelector('[aria-label="AI 对话输入"]'), text); document.querySelector('[aria-label="发送"]').click(); }
  await wait(() => document.querySelectorAll('.chat-message.user').length === previous + 1 && document.querySelector('[aria-label="发送"]'));
  const status = [...document.querySelectorAll('.message-model')].at(-1);
  if (!status?.dataset.actualModel || status.dataset.actualModel !== (model === 'auto' ? 'route-manual' : model)) throw new Error('restored model did not execute');
}

async function restoredConnection(model) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const end = Date.now() + 12000;
  while (Date.now() < end && !document.querySelector('[aria-label="今天想做点儿什么？"]')) await new Promise(r => setTimeout(r, 20));
  const a = (await call('app.bootstrap')).settings.agent;
  if (!a.configured || !a.hasApiKey || (model === 'auto' ? !a.automatic : a.automatic || a.model !== model) || a.candidates.some(c => ['route-primary', 'route-backup'].includes(c.model))) throw new Error('replaced host lost encrypted connection or cached catalog');
  if (!document.querySelector('[aria-label="本轮模型"]')) document.querySelector('[aria-label="AI 助手"]').click();
  if (document.querySelector('[aria-label="本轮模型"]').value !== model) throw new Error('renderer lost restored selection');
}

async function selectManual() {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const model = document.querySelector('[aria-label="本轮模型"]'); model.value = 'route-manual'; model.dispatchEvent(new Event('change', { bubbles: true }));
  const end = Date.now() + 10000;
  while (Date.now() < end) {
    const agent = (await call('app.bootstrap')).settings.agent;
    if (!model.disabled && !agent.automatic && agent.model === 'route-manual') return;
    await new Promise(r => setTimeout(r, 20));
  }
  throw new Error('manual selection was not saved before host replacement');
}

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
  check(!document.querySelector('dialog input[type="number"],dialog input[type="checkbox"]'), 'internal context/candidate forms exposed');
  input(field('Base URL'), baseUrl); input(field('API Key'), 'routing-ui-fixture-only');
  await wait(() => document.querySelector('dialog').textContent.includes('已获取 5 个模型'), 'automatic draft discovery failed');
  check(!(await call('app.bootstrap')).settings.agent.configured, 'draft discovery mutated saved connection');
  const selection = aria('模型选择'); selection.value = 'route-manual'; selection.dispatchEvent(new Event('change', { bubbles: true }));
  click('获取模型列表'); await wait(() => !aria('获取模型列表').disabled, 'explicit draft refresh failed');
  check(selection.value === 'route-manual', 'draft refresh replaced selection: ' + JSON.stringify({ value: selection.value, options: [...selection.options].map(o => o.value) }));
  selection.value = 'auto'; selection.dispatchEvent(new Event('change', { bubbles: true })); click('保存');
  await wait(() => !document.querySelector('dialog'), 'save failed');
  const configured = (await call('app.bootstrap')).settings.agent;
  check(configured.automatic && configured.candidates.find(c => c.model === 'route-manual')?.context_profile?.effective_context_tokens === 65536, 'discovered context did not survive save');
  check(!configured.candidates.find(c => c.model === 'unknown-tools').context_profile, 'unknown context fabricated');
  check(!(await call('connections.status')).account.authenticated, 'test accidentally required account login');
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
  check(!document.querySelector('dialog input[type="number"],dialog .model-candidate'), 'technical context controls exposed');
  const save = [...document.querySelectorAll('button')].find(n => n.textContent.trim() === '保存'); save.click();
  await wait(async () => {
    const agent = (await call('app.bootstrap')).settings.agent;
    return !document.querySelector('dialog') && !agent.automatic && agent.model === 'route-manual' && agent.candidates.find(c => c.model === 'route-manual')?.context_profile?.effective_context_tokens === 65536;
  }, 'manual model/catalog context settings not persisted');
  check(model.value === 'route-manual', 'manual settings did not update same Chat');
  aria('设置').click(); aria('AI 模型设置').click();
  const again = aria('模型选择'); again.value = 'auto'; again.dispatchEvent(new Event('change', { bubbles: true }));
  [...document.querySelectorAll('dialog button')].find(n => n.textContent.trim() === '保存').click();
  await wait(() => !document.querySelector('dialog'), 'Auto settings save failed');
  check(model.value === 'auto' && model.options.length === 6, 'Auto/catalog not reflected in same Chat');
  input(aria('AI 对话输入'), 'refresh draft\n完整保留');
  return { productionHome: true, actualCoreModels: true, frozenRun: true, successfulWrites: 1, manualNextRun: true, savedManualContext: true, catalogContextPreserved: true, noContextForm: true, unauthenticatedAI: true };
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

async function optionalAccount() {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const check = (v, m) => { if (!v) throw new Error(m); return v; };
  const wait = async (fn, label) => { const until = Date.now() + 8000; while (Date.now() < until) { if (await fn()) return; await new Promise(r => setTimeout(r, 20)); } throw new Error(label); };
  await wait(() => document.querySelector('[aria-label="我的"]'), 'production home not ready');
  document.querySelector('[aria-label="我的"]').click();
  const dialog = check(document.querySelector('dialog'), 'optional account missing');
  const field = label => check([...dialog.querySelectorAll('label.field')].find(n => n.firstChild.textContent === label)?.querySelector('input'), 'missing ' + label);
  const click = label => check([...dialog.querySelectorAll('button')].find(n => n.textContent.trim() === label), 'missing ' + label).click();
  const visible = n => n.checkVisibility();
  check([...dialog.querySelectorAll('.account-section:not([hidden]) button')].filter(visible).map(n => n.textContent.trim()).join(',') === '登录', 'account main is not minimal: ' + [...dialog.querySelectorAll('.account-section:not([hidden]) button')].filter(visible).map(n => n.textContent.trim()).join(','));
  field('账号').value = 'contract'; field('密码').value = 'wrong-fixture-password';
  dialog.querySelector('form').requestSubmit();
  check(dialog.textContent.includes('正在登录…'), 'login processing feedback missing');
  await wait(() => !dialog.querySelector('form button').disabled, 'login failure did not settle');
  check(field('密码').value === 'wrong-fixture-password' && !dialog.querySelector('form').hidden, 'failure cleared password or faked identity');
  check(dialog.querySelector('[role="status"]').textContent !== '正在登录…', 'login failure not visible');
  // No real service/account call: the hidden host maps development URLs to fixtures.
  dialog.querySelector('.account-section:not([hidden]) details').open = true; click('服务配置');
  field('仅本次会话；关闭后丢弃登录和设备身份').checked = true; field('IoT 服务').value = ''; click('保存服务配置');
  await wait(() => dialog.textContent.includes('操作已确认') && !dialog.querySelector('form button').disabled, 'optional config save failed');
  click('我的账户'); field('密码').value = 'test-only-password'; dialog.querySelector('form').requestSubmit();
  await wait(() => dialog.textContent.includes('contract · 仅本次会话') && dialog.querySelector('form').hidden, 'controlled login did not update identity');
  check(field('密码').value === '', 'successful login retained password');
  click('我的设备'); check([...dialog.querySelectorAll('button')].find(n => n.textContent === '刷新账户设备').disabled, 'unconfigured device operation enabled');
  check((await call('connections.status')).account.authenticated, 'missing IoT cleared account login');
  click('我的账户'); click('退出登录');
  await wait(() => !dialog.querySelector('form').hidden && !dialog.querySelector('form button').disabled, 'logout did not settle');
  dialog.querySelector('[aria-label="关闭"]').click();
}

async function failedSettings() {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const before = (await call('app.bootstrap')).settings.agent;
  document.querySelector('[aria-label="设置"]').click(); document.querySelector('[aria-label="AI 模型设置"]').click();
  const dialog = document.querySelector('dialog'), status = dialog.querySelector('[role="status"]');
  const key = [...dialog.querySelectorAll('label.field')].find(n => n.firstChild.textContent === 'API Key').querySelector('input');
  key.value = 'failed-draft-key'; key.dispatchEvent(new Event('input', { bubbles: true }));
  const until = Date.now() + 10000;
  while (!status.textContent.includes('模型列表读取失败') && Date.now() < until) await new Promise(r => setTimeout(r, 20));
  if (!status.textContent.includes('模型列表读取失败') || key.value !== 'failed-draft-key' || dialog.querySelector('details').hidden) throw new Error('failed discovery lost visible error/draft/fallback');
  const after = (await call('app.bootstrap')).settings.agent;
  if (JSON.stringify(before) !== JSON.stringify(after)) throw new Error('failed draft discovery changed saved configuration');
  if (document.querySelector('[aria-label="AI 对话输入"]').value !== 'refresh draft\n完整保留') throw new Error('settings lost Chat draft');
  const save = [...dialog.querySelectorAll('button')].find(n => n.textContent.trim() === '保存'); save.click();
  const settled = Date.now() + 10000;
  while (save.disabled && Date.now() < settled) await new Promise(r => setTimeout(r, 20));
  if (save.disabled || !dialog.isConnected || key.value !== 'failed-draft-key' || JSON.stringify((await call('app.bootstrap')).settings.agent) !== JSON.stringify(before)) throw new Error('failed Auto save changed config or lost draft');
  key.value = ''; key.dispatchEvent(new Event('input', { bubbles: true })); save.click();
  const saved = Date.now() + 10000;
  while (dialog.isConnected && Date.now() < saved) await new Promise(r => setTimeout(r, 20));
  if (dialog.isConnected) throw new Error('unavailable catalog blocked saving the unchanged valid connection');
  const retained = (await call('app.bootstrap')).settings.agent;
  if (!retained.automatic || JSON.stringify(retained.candidates) !== JSON.stringify(before.candidates)) throw new Error('unchanged connection lost saved directory');
  return true;
}
