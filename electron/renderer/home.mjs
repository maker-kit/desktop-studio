import { el, button, icon, notice } from './dom.mjs';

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
  const root = el('section', { className: 'home' }, el('div', { className: 'home-content' },
    el('div', { className: 'greeting', 'aria-label': 'hi cavor' }, el('span', {}, 'hi'), el('span', {}, 'ca', el('b', {}, 'v'), 'or')),
    el('h1', {}, '今天想做点儿什么？'),
    el('div', { className: 'home-prompt' }, input, el('div', { className: 'row' }, notice('描述创意，从画布开始。'), button(icon('send'), send, 'primary', { 'aria-label': '开始创作' }))),
    el('div', { className: 'row spread' }, el('h2', {}, '继续创作'), el('div', { className: 'row' },
      button([icon('add'), '新建作品'], () => open('studio.new')), button([icon('open'), '打开工程'], () => open('studio.open')))),
    el('div', { className: 'cards' }, recent.slice(0, 4).map(item => button([icon('open'), el('strong', {}, item.title)], () => open('studio.openRecent', { root: item.root }), 'work-card'))),
    el('h2', {}, '从一个作品开始'),
    el('div', { className: 'cards' }, examples.map(item => button([icon(item.mediaKind === 'project-3d' ? 'model' : 'shape'),
      el('strong', {}, item.title), el('p', {}, item.description)], () => open('studio.openExample', { id: item.id }), 'work-card')))));
  return root;
}
