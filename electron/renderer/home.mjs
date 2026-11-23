import { el, button, icon, notice, showDialog } from './dom.mjs';

export function homeView({ examples, recent, onPrompt, request, onError, onWorkspace }) {
  const input = el('textarea', { rows: 3, placeholder: '为工作室设计一块铭牌…', 'aria-label': '今天想做点儿什么？' });
  let sending = false;
  const send = async () => {
    if (sending) return;
    const text = input.value.trim();
    if (!text) { input.value = input.placeholder; input.focus(); return; }
    sending = true;
    try { await onPrompt(text); } catch (error) { onError(error); } finally { sending = false; }
  };
  input.addEventListener('keydown', event => { if (event.key === 'Enter' && !event.shiftKey && !event.isComposing) { event.preventDefault(); send(); } });
  const open = (method, args) => request(method, args).then(onWorkspace).catch(onError);
  const recentCards = el('div', { className: 'cards' }); let allRecent = false;
  const renderRecent = () => recentCards.replaceChildren(...(allRecent ? recent : recent.slice(0, 4)).map(item =>
    el('article', { className: 'recent-card' }, button([icon('open'), el('strong', {}, item.title), ...(item.missing ? [notice('目录已失联 · 重新定位')] : [])],
      () => open(item.missing ? 'studio.relocate' : 'studio.openRecent', { root: item.root }), 'work-card'),
    el('div', { className: 'row' }, button('移除记录', () => showDialog('移除最近工程记录', notice(`移除“${item.title}”的列表记录，磁盘工程文件会保留。`), [
      { label: '取消', cancel: true, run: close => close() }, { label: '移除', run: async close => {
        try { recent = await request('studio.removeRecent', { root: item.root, confirmed: true }); renderRecent(); close(); } catch (error) { onError(error); }
      } }
    ]), 'text-button')))));
  renderRecent();
  const root = el('section', { className: 'home' }, el('div', { className: 'home-content' },
    el('div', { className: 'greeting', 'aria-label': 'hi cavor' }, el('span', {}, 'hi'), el('span', {}, 'ca', el('b', {}, 'v'), 'or')),
    el('h1', {}, '今天想做点儿什么？'),
    el('div', { className: 'home-prompt' }, input, el('div', { className: 'row' }, notice('描述创意，从画布开始。'), button(icon('send'), send, 'primary', { 'aria-label': '开始创作' }))),
    el('div', { className: 'row spread' }, el('h2', {}, '继续创作'), el('div', { className: 'row' },
      button('全部最近工程', () => { allRecent = !allRecent; renderRecent(); }),
      button([icon('add'), '新建作品'], () => open('studio.new')), button([icon('open'), '打开工程'], () => open('studio.open')))), recentCards,
    el('h2', {}, '从一个作品开始'),
    el('div', { className: 'cards' }, examples.map(item => button([icon(item.mediaKind === 'project-3d' ? 'model' : 'shape'),
      el('strong', {}, item.title), el('p', {}, item.description)], () => open('studio.openExample', { id: item.id }), 'work-card')))));
  return root;
}
