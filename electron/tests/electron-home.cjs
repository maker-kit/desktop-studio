'use strict';
const assert = require('node:assert/strict');

// Main-process-only fault/gate injection. Nothing is exposed to the renderer;
// normal starts never import this module or intercept native requests.
module.exports = async function homeEvents(window, probe) {
  const run = (fn, ...args) => window.webContents.executeJavaScript(`(${fn})(...${JSON.stringify(args)})`);
  const before = { ...probe.counts };
  const events = await run(async () => {
    const { homeSuggestions } = await import('cavo://desktop/home-suggestions.mjs');
    const wait = async (predicate, message) => {
      const until = Date.now() + 12000;
      while (Date.now() < until) { if (predicate()) return; await new Promise(resolve => setTimeout(resolve, 20)); }
      throw new Error(message);
    };
    const check = (value, message) => { if (!value) throw new Error(message); };
    await wait(() => document.querySelector('.home-prompt textarea'), 'home missing');
    const input = document.querySelector('.home-prompt textarea');
    const set = value => { input.value = value; input.dispatchEvent(new Event('input', { bubbles: true })); };
    const key = options => input.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true, cancelable: true, ...options }));
    input.focus(); set('');
    check(input.placeholder.length > 0 && input.placeholder.length < homeSuggestions[0].length, 'typing not partial');
    key({}); check(input.value === homeSuggestions[0], 'empty Enter filled truncated prefix');
    check(document.activeElement === input && input.selectionStart === input.value.length, 'fill caret/focus');
    set('手动修改需求'); input.setSelectionRange(2, 4);
    const placeholder = input.placeholder;
    await new Promise(resolve => setTimeout(resolve, 180));
    check(input.value === '手动修改需求' && input.placeholder === placeholder && input.selectionStart === 2 && input.selectionEnd === 4, 'timer overwrote input/caret');
    input.dispatchEvent(new CompositionEvent('compositionstart'));
    key({}); document.querySelector('[aria-label="开始创作"]').click();
    check(document.querySelector('.home-prompt textarea') === input, 'IME submitted');
    input.dispatchEvent(new CompositionEvent('compositionend'));
    check(key({ keyCode: 229 }) && key({ isComposing: true }) && key({ shiftKey: true }), 'IME/ShiftEnter consumed');
    check(document.querySelector('.home-prompt textarea') === input, '229/composing/ShiftEnter submitted');
    set('');
    await wait(() => input.placeholder === homeSuggestions[0], 'first suggestion never completed');
    await wait(() => input.placeholder === homeSuggestions[1], 'suggestions did not rotate');
    document.querySelector('[aria-label="开始创作"]').click();
    check(input.value === homeSuggestions[1], 'empty click did not fill full second suggestion');
    document.querySelector('[aria-label="社区"]').click();
    const detached = input.placeholder;
    document.querySelector('[aria-label="首页"]').click();
    await wait(() => document.querySelector('.home-prompt textarea'), 'home return missing');
    check(document.querySelector('.home-prompt textarea') !== input, 'home not remounted');
    await new Promise(resolve => setTimeout(resolve, 180));
    check(input.placeholder === detached, 'leaving home left a timer running');
    document.querySelector('[aria-label="AI 助手"]').click();
    document.querySelector('[aria-label="AI 对话输入"]').value = '保留独立全局草稿';
    document.querySelector('[aria-label="收起 AI 助手"]').click();
    return { rotatingSuggestions: true, completeEmptySubmit: true, inputCaretPreserved: true, imeAndShiftEnter: true, homeTimerDisposed: true };
  });
  assert.equal(probe.counts.starts, before.starts, 'empty/IME submit created project');
  assert.equal(probe.counts.sends, before.sends, 'empty/IME submit sent model');
  const gate = probe.hold();
  await run(() => {
    const input = document.querySelector('.home-prompt textarea'), button = document.querySelector('[aria-label="开始创作"]');
    input.value = '创建失败后可恢复的收纳盒需求'; input.dispatchEvent(new Event('input'));
    input.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true, cancelable: true }));
    button.click(); button.click();
    if (document.querySelector('.home-prompt') || !document.querySelector('.workspace') || document.querySelector('.chat-host').hidden
      || document.querySelectorAll('.chat-message.user').length !== 1 || !document.querySelector('.chat-message.user').textContent.includes(input.value))
      throw new Error('workspace/one same Chat did not appear synchronously before native response');
  });
  await gate.entered;
  assert.equal(probe.counts.starts, before.starts + 1, 'Enter/click created duplicates');
  assert.equal(probe.counts.sends, before.sends, 'model sent before project initialization');
  gate.reject(Object.assign(new Error('controlled native initialization failure'), { code: 'unavailable' }));
  await run(async () => {
    const until = Date.now() + 6000;
    while (!document.querySelector('.agent-status')?.textContent.includes('未能创建') && Date.now() < until) await new Promise(r => setTimeout(r, 20));
    const draft = document.querySelector('[aria-label="AI 对话输入"]');
    if (draft?.value !== '创建失败后可恢复的收纳盒需求' || !document.querySelector('.execution-fact')?.textContent.includes('controlled native initialization failure'))
      throw new Error('native initialization failure lost prompt/error/draft');
  });
  // Retry from the visible production composer, with a successful real SDK
  // project creation but deliberately missing model configuration.
  const retry = probe.hold();
  await run(() => document.querySelector('[aria-label="发送"]').click());
  await retry.entered; retry.resolve();
  await run(async () => {
    const until = Date.now() + 8000;
    while (!document.querySelector('.agent-status')?.textContent.includes('未能发送') && Date.now() < until) await new Promise(r => setTimeout(r, 20));
    const { nativeRequest } = await import('cavo://desktop/bridge.mjs'), state = await nativeRequest('app.bootstrap');
    if (!state.workspace?.id || document.querySelectorAll('.chat-message.user').length !== 1
      || document.querySelector('[aria-label="AI 对话输入"]')?.value !== '创建失败后可恢复的收纳盒需求'
      || !document.querySelector('.chat-host').textContent.includes('请先配置 AI 模型') || document.querySelector('.home-prompt'))
      throw new Error('missing config did not preserve recoverable request in workspace');
    document.querySelector('[aria-label="首页"]').click();
    while (!document.querySelector('.home-prompt') && Date.now() < until) await new Promise(r => setTimeout(r, 20));
    if (!document.querySelector('.home-prompt')) throw new Error('home not restored');
    document.querySelector('[aria-label="AI 助手"]').click();
    if (document.querySelector('[aria-label="AI 对话输入"]')?.value !== '保留独立全局草稿') throw new Error('retry deleted unrelated global Chat draft');
    document.querySelector('[aria-label="收起 AI 助手"]').click();
  });
  assert.equal(probe.counts.starts, before.starts + 2);
  assert.equal(probe.counts.sends, before.sends + 1);
  return { ...events, synchronousWorkspaceEntry: true, duplicateSubmitGuard: true, nativeFailureRetry: true, missingConfigDraft: true };
};

module.exports.createRequestProbe = () => {
  let next;
  const counts = { starts: 0, sends: 0 };
  return { counts,
    hold() {
      assert.equal(next, undefined);
      let entered, resolve, reject;
      const gate = { entered: new Promise(r => { entered = r; }), wait: new Promise((yes, no) => { resolve = yes; reject = no; }), resolve: () => resolve(), reject: error => reject(error), enter: () => entered() };
      next = gate; return gate;
    },
    async beforeRequest(method) {
      if (method === 'agent.send') counts.sends++;
      if (method !== 'studio.startFromPrompt') return;
      counts.starts++;
      const gate = next; next = undefined;
      if (gate) { gate.enter(); await gate.wait; }
    }
  };
};
