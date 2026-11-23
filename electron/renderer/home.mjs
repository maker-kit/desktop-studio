import { el, button, icon, notice, showDialog } from './dom.mjs';
import { homeSuggestionsFor } from './home-suggestions.mjs';

export function homeView({ examples, recent, onPrompt, request, onError, onWorkspace, onCommunity }) {
  const input = el('textarea', { rows: 2, maxlength: 2000, 'aria-label': '今天想做点儿什么？' });
  const suggestion = homeSuggestionsFor(input);
  let sending = false, disposed = false;
  const send = async () => {
    if (sending || disposed || suggestion.composing) return;
    const text = input.value.trim();
    if (!text) { suggestion.fill(); return; }
    sending = true;
    try { await onPrompt(text); } catch (error) { onError(error); } finally { sending = false; }
  };
  input.addEventListener('keydown', event => { if (event.key === 'Enter' && !event.shiftKey && !event.isComposing && !suggestion.composing && event.keyCode !== 229) { event.preventDefault(); send(); } });
  const open = (method, args) => request(method, args).then(onWorkspace).catch(onError);
  const recentCards = el('div', { className: 'cards recents' }); let allRecent = false;
  const cover = (item, className) => el('span', { className }, item.coverData
    ? el('img', { src: item.coverData, alt: '', draggable: 'false' })
    : [icon(item.mediaKind === 'project-3d' ? 'model' : 'open'), el('small', {}, '暂无封面')]);
  const renderRecent = () => recentCards.replaceChildren(...(allRecent ? recent : recent.slice(0, 4)).map(item =>
    el('article', { className: 'recent-card' }, button([cover(item, 'recent-thumb'),
      el('span', { className: 'card-label' }, el('strong', {}, item.title), el('small', {}, item.missing ? '目录已失联 · 重新定位' : '本地工程'))],
      () => open(item.missing ? 'studio.relocate' : 'studio.openRecent', { root: item.root }), 'work-card'),
    button('移除记录', () => showDialog('移除最近工程记录', notice(`移除“${item.title}”的列表记录，磁盘工程文件会保留。`), [
      { label: '取消', cancel: true, run: close => close() }, { label: '移除', run: async close => {
        try { recent = await request('studio.removeRecent', { root: item.root, confirmed: true }); renderRecent(); close(); } catch (error) { onError(error); }
      } }
    ]), 'text-button recent-remove'))));
  renderRecent();
  const greeting = el('h1', { className: 'greeting', 'aria-label': 'hi cavor' },
    ['hi ', 'c', 'a', 'v', 'o', 'r'].map((letter, i) => el('span', { className: `greeting-${i}`, 'aria-hidden': 'true' }, letter)));
  const view = el('section', { className: 'home', 'aria-label': 'Cavo 首页' }, el('div', { className: 'home-content' },
    el('div', { className: 'home-top-actions' }, button([icon('add'), '新建作品'], () => open('studio.new')), button([icon('open'), '打开工程'], () => open('studio.open'))),
    el('div', { className: 'home-hero' }, greeting, el('p', { className: 'home-question' }, '今天想做点儿什么？')),
    el('div', { className: 'home-prompt' }, input, el('div', { className: 'home-prompt-footer' }, button(['开始创作', icon('send')], send, 'primary', { 'aria-label': '开始创作' }))),
    el('section', { className: 'home-section' }, el('div', { className: 'row spread' }, el('h2', {}, '继续创作'),
      button('最近的工程 →', () => { allRecent = !allRecent; renderRecent(); }, 'text-button')), recentCards,
      ...(!recent.length ? [notice('打开或创建作品后，可从这里继续。')] : [])),
    el('section', { className: 'home-section' }, el('div', { className: 'row spread' }, el('h2', {}, '作品灵感'), button('社区灵感 →', onCommunity, 'text-button')),
      el('div', { className: 'cards templates' }, examples.map(item => button([cover(item, 'template-art'),
        el('span', { className: 'template-caption' }, el('strong', {}, item.title), el('small', {}, item.description))],
      () => open('studio.openExample', { id: item.id }), 'work-card template-card'))))));
  view.dispose = () => { disposed = true; suggestion.dispose(); };
  return view;
}
