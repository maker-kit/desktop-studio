export function el(tag, attributes = {}, ...children) {
  const value = document.createElement(tag);
  for (const [name, attribute] of Object.entries(attributes)) {
    if (attribute === undefined || attribute === null || attribute === false) continue;
    if (name.startsWith('on') && typeof attribute === 'function') value.addEventListener(name.slice(2).toLowerCase(), attribute);
    else if (name === 'className') value.className = attribute;
    else if (name === 'text') value.textContent = attribute;
    else if (name === 'value') value.value = attribute;
    else if (name === 'checked' || name === 'disabled' || name === 'hidden') value[name] = Boolean(attribute);
    else value.setAttribute(name, attribute === true ? '' : attribute);
  }
  for (const child of children.flat(Infinity)) if (child !== undefined && child !== null && child !== false)
    value.append(child instanceof Node ? child : document.createTextNode(String(child)));
  return value;
}

export function button(label, action, className = '', attributes = {}) {
  return el('button', { type: 'button', className, onclick: action, ...attributes }, label);
}
export function field(label, input) { return el('label', { className: 'field' }, el('span', {}, label), input); }
export function notice(message, kind = 'muted') { return el('p', { className: `notice ${kind}` }, message); }
export function emptyState(title, message) { return el('div', { className: 'empty-state' }, el('strong', {}, title), el('p', {}, message)); }
export function icon(name) {
  const symbols = { home: '⌂', community: '☁', device: '▱', settings: '⚙', image: '▧', text: 'T', shape: '◇', ink: '✎', model: '⬡', chat: '◌', add: '+', open: '↗', select: '↖', pan: '✥', fit: '⊡', undo: '↶', redo: '↷', close: '×', stop: '■', send: '↑', save: '↓', back: '←' };
  return el('span', { className: `icon icon-${name}`, 'aria-hidden': 'true' }, symbols[name] || name);
}

export function showDialog(title, content, actions = []) {
  const dialog = el('dialog', { className: 'dialog' });
  const close = value => { dialog.returnValue = value || ''; dialog.close(); dialog.remove(); };
  const body = typeof content === 'function' ? content(close) : content;
  dialog.append(el('header', {}, el('h2', {}, title), button(icon('close'), () => close(), 'icon-button', { 'aria-label': '关闭' })),
    el('section', { className: 'dialog-content' }, body));
  if (actions.length) dialog.append(el('footer', {}, actions.map(action => button(action.label, () => action.run(close), action.primary ? 'primary' : '', { autofocus: action.cancel || undefined }))));
  dialog.addEventListener('cancel', () => dialog.remove());
  document.body.append(dialog); dialog.showModal();
  return { dialog, close };
}

export function markdown(text) {
  const fragment = document.createDocumentFragment();
  const blocks = String(text || '').split(/(```[^\n]*\n[\s\S]*?```)/g);
  for (const block of blocks) {
    if (block.startsWith('```')) { const source = block.replace(/^```[^\n]*\n/, '').replace(/```$/, ''); fragment.append(el('pre', {}, el('code', {}, source))); continue; }
    for (const line of block.split('\n')) {
      if (!line.trim()) continue;
      const paragraph = el('p', { className: /^\s*[-*]\s/.test(line) ? 'markdown-bullet' : '' });
      const source = line.replace(/^\s*[-*]\s/, '• ');
      for (const token of source.split(/(`[^`]+`|\*\*[^*]+\*\*)/g)) {
        if (token.startsWith('`') && token.endsWith('`')) paragraph.append(el('code', {}, token.slice(1, -1)));
        else if (token.startsWith('**') && token.endsWith('**')) paragraph.append(el('strong', {}, token.slice(2, -2)));
        else paragraph.append(document.createTextNode(token));
      }
      fragment.append(paragraph);
    }
  }
  return fragment;
}
