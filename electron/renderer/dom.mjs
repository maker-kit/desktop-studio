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
  const original = { community: 'M5 17 C0 17 0 10 5 10 C5 3 15 3 16 9 C23 7 25 17 19 17 Z',
    ink: 'M5 19 L7 13 L17 3 L21 7 L11 17 Z M7 13 L11 17 M4 20 L8 19',
    pan: 'M5 13 L5 8 Q7 6 8 8 L8 5 Q10 3 11 5 L11 8 L11 4 Q13 2 14 4 L14 8 L14 6 Q16 4 17 6 L17 13 L20 11 Q23 12 21 15 L16 21 L9 21 Z',
    stop: 'M5 5 H19 V19 H5 Z', save: 'M5 3 H17 L21 7 V21 H3 V3 Z M7 3 V10 H17 V3 M7 21 V14 H17 V21' };
  if (original[name]) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), path = document.createElementNS(svg.namespaceURI, 'path');
    svg.setAttribute('viewBox', '0 0 24 24'); svg.setAttribute('fill', 'none'); svg.setAttribute('stroke', 'currentColor');
    svg.setAttribute('stroke-width', '1.7'); svg.setAttribute('stroke-linejoin', 'round'); svg.setAttribute('stroke-linecap', 'round');
    path.setAttribute('d', original[name]); svg.append(path); return el('span', { className: 'icon', 'aria-hidden': 'true' }, svg);
  }
  const names = { home: 'house', community: 'cloud', device: 'printer', settings: 'settings-2', image: 'image', text: 'type',
    shape: 'shapes', ink: 'pencil', model: 'box', chat: 'sparkles', add: 'plus', open: 'folder-open', select: 'mouse-pointer-2',
    pan: 'hand', fit: 'scan-line', undo: 'undo-2', redo: 'redo-2', close: 'x', stop: 'square', send: 'arrow-up', save: 'save', back: 'arrow-left' };
  return el('span', { className: `icon icon-${name}`, 'aria-hidden': 'true' }, el('img', { src: `/icons/${names[name] || 'info'}.svg`, alt: '', draggable: 'false' }));
}

export function showDialog(title, content, actions = []) {
  const dialog = el('dialog', { className: 'dialog' });
  const close = value => { if (!dialog.dispatchEvent(new Event('cavo-close-request', { cancelable: true }))) return; dialog.returnValue = value || ''; dialog.close(); dialog.remove(); };
  const body = typeof content === 'function' ? content(close) : content;
  dialog.append(el('header', {}, el('h2', {}, title), button(icon('close'), () => close(), 'icon-button', { 'aria-label': '关闭' })),
    el('section', { className: 'dialog-content' }, body));
  if (actions.length) dialog.append(el('footer', {}, actions.map(action => button(action.label, () => action.run(close), action.primary ? 'primary' : '', { autofocus: action.cancel || undefined }))));
  dialog.addEventListener('cancel', event => { queueMicrotask(() => { if (!event.defaultPrevented) dialog.remove(); }); });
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
