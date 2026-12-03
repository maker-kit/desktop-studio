import { el, button, icon, notice, showDialog } from './dom.mjs';
import { homeSuggestionsFor } from './home-suggestions.mjs';

export function homeView({ examples, recent, onPrompt, onPrintSample, request, onError, onWorkspace, onCommunity, onRecents, onRecentChanged }) {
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
  const sample = onPrintSample && button([icon('model'), '双色打印样件'], async () => {
    sample.disabled = true;
    try { await onPrintSample(); } catch (error) { onError(error); } finally { sample.disabled = false; }
  }, '', { 'data-fdm-open-sample': 'true' });
  const recentCards = recentList({ recent, limit: 4, request, onError, onWorkspace, onRecentChanged });
  const greeting = el('h1', { className: 'greeting', 'aria-label': 'hi cavor' },
    ['hi ', 'c', 'a', 'v', 'o', 'r'].map((letter, i) => el('span', { className: `greeting-${i}`, 'aria-hidden': 'true' }, letter)));
  const view = el('section', { className: 'home', 'aria-label': 'Cavo 首页' }, el('div', { className: 'home-content' },
    el('div', { className: 'home-top-actions' }, button([icon('add'), '新建作品'], () => open('studio.new')), button([icon('open'), '打开工程'], () => open('studio.open')), ...(sample ? [sample] : [])),
    el('div', { className: 'home-hero' }, greeting, el('p', { className: 'home-question' }, '今天想做点儿什么？')),
    el('div', { className: 'home-prompt' }, input, el('div', { className: 'home-prompt-footer' }, button(['开始创作', icon('promptSend')], send, 'primary', { 'aria-label': '开始创作' }))),
    el('section', { className: 'home-section' }, el('div', { className: 'row spread' }, el('h2', {}, '继续创作'),
      button(['最近的工程', icon('next')], onRecents, 'text-button', { 'aria-controls': 'recent-projects' })), recentCards),
    el('section', { className: 'home-section' }, el('div', { className: 'row spread' }, el('h2', {}, '作品灵感'), button(['社区灵感', icon('next')], onCommunity, 'text-button')),
      el('div', { className: 'cards templates' }, examples.map(item => button([projectCover(item, 'template-art'),
        el('span', { className: 'template-caption' }, el('small', { className: 'example-source' }, '本地范例'), el('strong', {}, item.title), el('small', {}, item.description))],
      () => open('studio.openExample', { id: item.id }), 'work-card template-card', { 'data-source': 'local-example' }))))));
  view.dispose = () => { disposed = true; suggestion.dispose(); };
  return view;
}


function projectCover(item, className) {
  return el('span', { className }, item.coverData
    ? el('img', { src: item.coverData, alt: '', draggable: 'false' })
    : [icon(item.mediaKind === 'project-3d' ? 'model' : 'open'), el('small', {}, '暂无封面')]);
}

function recentList({ recent, limit, request, onError, onWorkspace, onRecentChanged = () => {} }) {
  const cards = el('div', { className: 'cards recents' });
  const render = () => {
    cards.replaceChildren(...recent.slice(0, limit ?? recent.length).map(item =>
      el('article', { className: 'recent-card', 'data-project-root': item.root }, button([projectCover(item, 'recent-thumb'),
        el('span', { className: 'card-label' }, el('strong', {}, item.title), el('small', {}, item.missing ? '目录已失联 · 重新定位' : '本地工程'))],
        () => request(item.missing ? 'studio.relocate' : 'studio.openRecent', { root: item.root }).then(onWorkspace).catch(onError), 'work-card'),
      button('移除记录', () => showDialog('移除最近工程记录', notice(`移除“${item.title}”的列表记录，磁盘工程文件会保留。`), [
        { label: '取消', cancel: true, run: close => close() }, { label: '移除', run: async close => {
          try { recent = await request('studio.removeRecent', { root: item.root, confirmed: true }); onRecentChanged(recent); render(); close(); } catch (error) { onError(error); }
        } }
      ]), 'text-button recent-remove'))));
    if (!recent.length) cards.append(notice('打开或创建作品后，可从这里继续。'));
  };
  render(); return cards;
}

export function recentView({ recent, request, onError, onWorkspace, onRecentChanged, onBack }) {
  return el('section', { id: 'recent-projects', className: 'recent-view', 'aria-label': '最近的工程' },
    el('main', { className: 'recent-content' }, button([icon('back'), '返回首页'], onBack, 'text-button', { 'aria-label': '返回首页' }),
      el('header', {}, el('h1', {}, '最近的工程'), notice('接着上次的想法，继续创作。')),
      recentList({ recent, request, onError, onWorkspace, onRecentChanged })));
}
