'use strict';

// Injected into the existing hidden real-Core/SDK flow while its candidate is ready.
module.exports = async function recentNavigation() {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const check = (value, message) => { if (!value) throw new Error('navigation: ' + message); return value; };
  const wait = async (fn, message) => {
    const until = Date.now() + 10000;
    while (Date.now() < until) { const result = await fn(); if (result) return result; await new Promise(r => setTimeout(r, 20)); }
    throw new Error('navigation: ' + message + ' · ' + document.querySelector('#notifications').textContent);
  };
  const aria = label => check(document.querySelector(`[aria-label="${label}"]`), 'missing ' + label);
  const click = text => check([...document.querySelectorAll('button')].find(n => n.textContent.trim() === text), 'missing ' + text).click();
  const boot = () => call('app.bootstrap');
  const initial = (await boot()).workspace, chat = document.querySelector('.chat-container'), draft = aria('AI 对话输入');
  check(initial.proposalId && initial.readOnly, 'requires actual readonly candidate');
  const messages = chat.querySelectorAll('.chat-message').length, originalDraft = draft.value;
  draft.value = '浏览页面保留的工程草稿\n第二行'; draft.dispatchEvent(new Event('input', { bubbles: true }));
  for (let index = 0; (await boot()).recent.length < 6 && index < 6; index++) {
    const id = (await boot()).workspace.id;
    aria('新建作品').click(); await wait(async () => (await boot()).workspace.id !== id, 'new real project did not open');
  }
  const tab = check([...document.querySelectorAll('.project-tab')].find(n => n.dataset.projectId === initial.id), 'source tab gone'); tab.querySelector('button').click();
  await wait(async () => (await boot()).workspace.id === initial.id && document.querySelector('.preview-banner:not([hidden])'), 'candidate tab not restored');
  const assertSource = async () => {
    const current = (await boot()).workspace;
    for (const key of ['id', 'epoch', 'revision', 'headToken', 'proposalId', 'readOnly']) check(current[key] === initial[key], 'source changed ' + key);
    check(JSON.stringify(current.scene) === JSON.stringify(initial.scene), 'candidate scene mutated');
  };
  aria('首页').click(); await wait(() => document.querySelector('.home-prompt'), 'home absent');
  const count = (await boot()).recent.length; check(count > 4, 'needs more than four actual recents');
  check(document.querySelectorAll('.home .recent-card').length === 4, 'home did not retain only four recents');
  check(document.querySelectorAll('.template-card').length === Math.min(5, (await boot()).examples.length), 'examples and recents mixed');
  check([...document.querySelectorAll('.template-card')].every(n => n.dataset.source === 'local-example' && !n.textContent.includes('本地范例')), 'example cards retained the source label or lost their source identity');
  const currentNav = name => {
    const rail = document.querySelector('.rail'), selected = rail.querySelectorAll('[aria-current="page"]');
    check(selected.length === 1 && selected[0].getAttribute('aria-label') === name && selected[0].classList.contains('active'), 'incorrect current page ' + name);
    check(getComputedStyle(selected[0]).backgroundColor !== getComputedStyle(rail).backgroundColor, 'no theme selection background');
    check(!rail.querySelector('[aria-label="账户与设备"]').hasAttribute('aria-current'), 'device dialog became current page');
  };
  const checkHome = () => {
    const home = document.querySelector('.home');
    const layout = (recent, templates) => {
      for (const [selector, limit] of [['.recent-card', recent], ['.template-card', templates]]) {
        const cards = [...home.querySelectorAll(selector)].filter(card => card.getClientRects().length);
        check(cards.length > 0 && cards.length <= limit, 'preview card count ' + selector);
        check(new Set(cards.map(card => card.offsetTop)).size === 1, 'preview wrapped ' + selector);
      }
      check(home.scrollWidth <= home.clientWidth + 1, 'home horizontal overflow');
    };
    layout(4, 5);
    check(home.scrollHeight <= home.clientHeight + 1, 'regular home requires scrolling');
    const previous = home.style.cssText;
    const width = selector => home.querySelector(selector).getBoundingClientRect().width;
    const regular = ['.home-content', '.home-prompt', '.template-art', '.recent-thumb'].map(width);
    try {
      home.style.cssText += '; flex:none;width:2496px';
      layout(4, 5);
      check(['.home-content', '.home-prompt', '.template-art', '.recent-thumb']
        .every((selector, i) => width(selector) > regular[i] * 1.2), 'wide home stayed at regular size');
      const cover = home.querySelector('.template-art').getBoundingClientRect();
      check(Math.abs(cover.width / cover.height - 25 / 16) < .02, 'wide cover changed aspect ratio');
      home.style.cssText = previous;
      home.style.cssText += '; flex:none;width:480px;height:330px;align-self:flex-start';
      layout(2, 3);
      check(getComputedStyle(home).scrollbarWidth === 'none', 'home scrollbar visible');
      home.focus(); home.scrollTop = home.scrollHeight;
      check(document.activeElement === home && home.scrollTop > 0, 'short home is not focusable and scrollable');
      const last = [...home.querySelectorAll('.template-card')].filter(card => card.getClientRects().length).at(-1);
      check(last.getBoundingClientRect().bottom <= home.getBoundingClientRect().bottom + 1, 'last card inaccessible at bottom');
    } finally { home.style.cssText = previous; }
  };
  const checkListScroll = view => {
    const previous = view.style.maxHeight;
    view.style.maxHeight = '160px';
    try {
      view.scrollTop = 100;
      check(getComputedStyle(view).scrollbarWidth !== 'none' && view.scrollTop > 0, 'full list cannot scroll normally');
    } finally { view.style.maxHeight = previous; view.scrollTop = 0; }
  };
  for (const dark of [false, true]) {
    aria('设置').click(); [...document.querySelectorAll('.settings-mode button')].find(n => n.textContent === (dark ? 'Dark' : 'Light')).click();
    await wait(() => document.documentElement.dataset.mode === (dark ? 'dark' : 'light'), 'theme update not applied'); aria('关闭设置').click();
    currentNav('首页'); checkHome(); click('最近的工程');
    await wait(() => document.querySelector('#recent-projects'), 'dedicated recent page absent');
    check(!document.querySelector('.home-prompt') && !document.querySelector('.templates'), 'recent page still embedded in home');
    check(document.querySelectorAll('#recent-projects .recent-card').length === count, 'full recent list missing');
    const view = document.querySelector('.recent-view'); check(view.scrollWidth <= view.clientWidth + 1, 'recent page horizontal overflow'); checkListScroll(view);
    currentNav('首页'); await assertSource();
    aria('账户与设备').click(); await wait(() => document.querySelector('dialog.account-dialog'), 'device dialog absent'); currentNav('首页'); aria('关闭').click();
    if (dark) {
      aria('社区').focus(); aria('社区').click();
    } else {
      aria('返回首页').click();
      await wait(() => document.querySelector('.home-prompt'), 'home not restored before opening community');
      click('社区灵感');
    }
    await wait(() => document.querySelector('.community-view'), 'community absent'); currentNav('社区');
    await wait(() => document.querySelector('.community-card .community-cover img')?.naturalWidth > 0, 'community cover did not decode');
    checkListScroll(document.querySelector('.community-view'));
    aria('账户与设备').click(); currentNav('社区'); aria('关闭').click();
    aria('首页').focus(); aria('首页').click(); await wait(() => document.querySelector('.home-prompt'), 'home return absent'); currentNav('首页');
    click('最近的工程'); await wait(() => document.querySelector('#recent-projects'), 'recent return absent');
    aria('返回首页').click(); await wait(() => document.querySelector('.home-prompt'), 'explicit back absent');
    check(document.querySelectorAll('.home .recent-card').length === 4, 'back expanded home list');
  }
  aria('设置').click(); [...document.querySelectorAll('.settings-mode button')].find(n => n.textContent === 'Light').click();
  await wait(() => document.documentElement.dataset.mode === 'light', 'theme restore'); aria('关闭设置').click();
  click('最近的工程'); await wait(() => document.querySelector('#recent-projects'), 'recent final missing');
  const item = check([...document.querySelectorAll('.recent-card')].find(n => n.dataset.projectRoot === initial.root), 'source absent from full list'); item.querySelector('.work-card').click();
  await wait(() => document.querySelector('.preview-banner:not([hidden])') && document.querySelector('.chat-container') === chat, 'recent recreated visible Chat');
  await assertSource();
  check(draft === aria('AI 对话输入') && draft.value === '浏览页面保留的工程草稿\n第二行', 'navigation lost same draft element');
  check(chat.querySelectorAll('.chat-message').length === messages, 'navigation reset or resent messages');
  check(!document.querySelector('.preview-banner button.primary').disabled, 'candidate Apply no longer available');
  draft.value = originalDraft; draft.dispatchEvent(new Event('input', { bubbles: true }));
  return { dedicatedRecentPage: true, trueRecentsOverFour: count, homeLimitedToFour: true, homeCompactThemeLayouts: true, shortHomeAndFullListsScrollable: true, exampleSourceSeparate: true,
    communityCoverDecoded: true, themeNavigationLightDark: true, dialogsPreserveCurrentPage: true, returnPreservesSameChatDraft: true, returnPreservesReadonlyCandidate: true };
};
