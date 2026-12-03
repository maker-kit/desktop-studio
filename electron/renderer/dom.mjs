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
  const paths = { community: 'M5 17 C0 17 0 10 5 10 C5 3 15 3 16 9 C23 7 25 17 19 17 Z',
    ink: 'M5 19 L7 13 L17 3 L21 7 L11 17 Z M7 13 L11 17 M4 20 L8 19',
    pan: 'M5 13 L5 8 Q7 6 8 8 L8 5 Q10 3 11 5 L11 8 L11 4 Q13 2 14 4 L14 8 L14 6 Q16 4 17 6 L17 13 L20 11 Q23 12 21 15 L16 21 L9 21 Z',
    stop: 'M5 5 H19 V19 H5 Z', save: 'M5 3 H17 L21 7 V21 H3 V3 Z M7 3 V10 H17 V3 M7 21 V14 H17 V21' };
  if (paths[name]) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), path = document.createElementNS(svg.namespaceURI, 'path');
    for (const [key, value] of Object.entries({ viewBox: '0 0 24 24', fill: 'none', stroke: 'currentColor', 'stroke-width': '1.7', 'stroke-linejoin': 'round', 'stroke-linecap': 'round' })) svg.setAttribute(key, value);
    path.setAttribute('d', paths[name]); svg.append(path); return el('span', { className: 'icon', 'aria-hidden': 'true' }, svg);
  }
  const names = { home: 'house', community: 'cloud', device: 'printer', settings: 'settings-2', image: 'image', text: 'type',
    shape: 'shapes', ink: 'pencil', model: 'box', chat: 'sparkles', add: 'plus', open: 'folder-open', select: 'mouse-pointer-2', check: 'check', move: 'move-3d',
    pan: 'hand', fit: 'scan-line', undo: 'undo-2', redo: 'redo-2', close: 'x', stop: 'square', send: 'arrow-up', promptSend: 'arrow-up-right', next: 'arrow-right', save: 'save', back: 'arrow-left', copy: 'copy', quote: 'reply', user: 'user-round' };
  return el('span', { className: `icon icon-${name}`, 'aria-hidden': 'true' }, el('span', { className: 'icon-mask', style: `--icon-url:url("/icons/${names[name] || 'info'}.svg")` }));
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

// Build text nodes, never HTML from model content. Unsupported syntax remains text.
function inline(parent, text) {
  for (const token of text.split(/(`[^`]+`|\*\*[^*]+\*\*)/g)) {
    if (token.startsWith('`') && token.endsWith('`')) parent.append(el('code', {}, token.slice(1, -1)));
    else if (token.startsWith('**') && token.endsWith('**')) parent.append(el('strong', {}, token.slice(2, -2)));
    else parent.append(document.createTextNode(token));
  }
  return parent;
}
export function markdown(text) {
  const fragment = document.createDocumentFragment(), lines = String(text || '').split('\n');
  let list, listKind, paragraph;
  const reset = () => { list = null; listKind = null; paragraph = null; };
  const cells = value => value.trim().replace(/^\||\|$/g, '').split('|').map(cell => cell.trim());
  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    if (!line.trim()) { reset(); continue; }
    if (/^```/.test(line)) {
      reset(); const block = [];
      while (++i < lines.length && !/^```/.test(lines[i])) block.push(lines[i]);
      fragment.append(el('pre', {}, el('code', {}, block.join('\n')))); continue;
    }
    const heading = /^(#{1,6})\s+(.+)$/.exec(line);
    if (heading) { reset(); fragment.append(inline(el(`h${heading[1].length}`), heading[2])); continue; }
    if (/^>\s?/.test(line)) { reset(); fragment.append(inline(el('blockquote'), line.replace(/^>\s?/, ''))); continue; }
    if (line.includes('|') && i + 1 < lines.length && /^\s*\|?\s*:?-{3,}/.test(lines[i + 1])) {
      reset(); const header = cells(line), table = el('table', {}, el('thead', {}, el('tr', {}, header.map(value => inline(el('th'), value))))), body = el('tbody');
      i++;
      while (i + 1 < lines.length && lines[i + 1].includes('|') && lines[i + 1].trim()) body.append(el('tr', {}, cells(lines[++i]).map(value => inline(el('td'), value))));
      table.append(body); fragment.append(el('div', { className: 'message-table' }, table)); continue;
    }
    const item = /^\s*(?:([-*])|(?:\d+)[.)])\s+(.+)$/.exec(line);
    if (item) {
      paragraph = null; const kind = item[1] ? 'ul' : 'ol';
      if (listKind !== kind) { list = el(kind); listKind = kind; fragment.append(list); }
      list.append(inline(el('li'), item[2])); continue;
    }
    list = null; listKind = null;
    if (!paragraph) { paragraph = el('p'); fragment.append(paragraph); } else paragraph.append(document.createTextNode('\n'));
    inline(paragraph, line);
  }
  return fragment;
}
