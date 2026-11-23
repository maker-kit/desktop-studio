import { el, button, icon, notice } from './dom.mjs';
import { stamp } from './inspector.mjs';
import { artworkBounds } from './selection.mjs';

// Native font shaping remains authoritative; this is a temporary editing overlay.
export function inlineTextEditor({ viewport, canvas2d, object, workspace, request, onError }) {
  viewport.querySelector('.inline-text-editor')?.remove();
  const frozen = stamp(workspace), view = canvas2d.view;
  const bounds = object ? artworkBounds(object, true) : null;
  const input = el('textarea', { value: object?.content || '', rows: 2, 'aria-label': object ? '编辑画布文字' : '添加画布文字', placeholder: '输入文字' });
  const editor = el('div', { className: 'inline-text-editor', 'data-workspace': workspace.id, 'data-revision': workspace.revision });
  const apply = async () => {
    if (!input.value.trim()) { input.focus(); return; }
    try { await request('artwork.text', { ...frozen, objectId: object?.id, text: input.value }); editor.remove(); }
    catch (error) { onError(error); }
  };
  editor.append(input, el('div', { className: 'row' }, notice('⌘ Enter 确认 · Esc 取消'), button(icon('close'), () => editor.remove(), 'icon-button', { 'aria-label': '取消文字编辑' }), button('完成', apply, 'primary')));
  if (bounds) {
    editor.style.left = `${Math.max(32, Math.min(viewport.clientWidth - 290, view.x + bounds.x * view.scale))}px`;
    editor.style.top = `${Math.max(80, Math.min(viewport.clientHeight - 160, view.y + bounds.y * view.scale))}px`;
  }
  input.addEventListener('keydown', event => { if (event.key === 'Escape') editor.remove(); if ((event.metaKey || event.ctrlKey) && event.key === 'Enter') { event.preventDefault(); apply(); } });
  viewport.append(editor); input.focus(); input.select();
}
