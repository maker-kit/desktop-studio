import { button, el, field, notice, showDialog } from './dom.mjs';

export const selectedIds = workspace => workspace.selection?.objectIds?.includes(workspace.selection.objectId)
  ? workspace.selection.objectIds : workspace.selection?.objectId ? [workspace.selection.objectId] : [];

// Browser SVG display bounds, never a replacement for SDK geometry/CAM checks.
export function artworkBounds(object, world = true) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), group = document.createElementNS(svg.namespaceURI, 'g');
  const primitive = document.createElementNS(svg.namespaceURI, object.kind === 'image' ? 'rect' : 'path');
  if (object.kind === 'image') { primitive.setAttribute('width', object.widthMm); primitive.setAttribute('height', object.heightMm); }
  else primitive.setAttribute('d', object.d || object.outlineD || '');
  if (world) primitive.setAttribute('transform', `matrix(${object.transform.join(' ')})`);
  svg.style.cssText = 'position:absolute;visibility:hidden;pointer-events:none'; group.append(primitive); svg.append(group); document.body.append(svg);
  try { const { x, y, width, height } = group.getBBox(); return { x, y, width, height }; } finally { svg.remove(); }
}

export function batchProperties(container, workspace, run) {
  const ids = selectedIds(workspace), objects = ids.map(id => workspace.scene.objects.find(o => o.id === id)).filter(Boolean);
  if (objects.length < 2) return false;
  const dx = el('input', { type: 'number', value: 0, step: 1 }), dy = el('input', { type: 'number', value: 0, step: 1 });
  const align = el('select', {}, [['left', '左对齐'], ['center', '水平居中'], ['right', '右对齐'], ['top', '顶对齐'], ['middle', '垂直居中'], ['bottom', '底对齐'], ['horizontal', '水平等间距'], ['vertical', '垂直等间距']].map(([value, label]) => el('option', { value }, label)));
  container.append(el('h3', {}, `已选择 ${objects.length} 个对象`), notice('Shift 点选增减；空白处拖动框选；拖动选区整体移动。'),
    el('div', { className: 'field-grid' }, field('水平移动 · mm', dx), field('垂直移动 · mm', dy)),
    button('整体移动', () => run('artwork.batch', { action: 'translate', ids, dxMm: Number(dx.value), dyMm: Number(dy.value) })), field('对齐与分布', align),
    button('应用排版', () => {
      const items = objects.map(object => ({ object, bounds: artworkBounds(object) })), horizontal = ['left', 'center', 'right', 'horizontal'].includes(align.value),
        axis = horizontal ? 'x' : 'y', size = horizontal ? 'width' : 'height';
      const min = Math.min(...items.map(item => item.bounds[axis])), max = Math.max(...items.map(item => item.bounds[axis] + item.bounds[size]));
      const distribute = ['horizontal', 'vertical'].includes(align.value);
      if (distribute && items.length < 3) return;
      const sorted = [...items].sort((a, b) => a.bounds[axis] - b.bounds[axis]),
        gap = (max - min - items.reduce((n, item) => n + item.bounds[size], 0)) / (items.length - 1);
      let cursor = min;
      const targets = new Map(sorted.map(({ object, bounds }) => { const at = cursor; cursor += bounds[size] + gap; return [object.id, at]; }));
      const transforms = items.map(({ object, bounds }) => {
        const target = distribute ? targets.get(object.id) : ['left', 'top'].includes(align.value) ? min
          : ['right', 'bottom'].includes(align.value) ? max - bounds[size] : (min + max - bounds[size]) / 2;
        const transform = [...object.transform]; transform[horizontal ? 4 : 5] += target - bounds[axis]; return { id: object.id, transform };
      });
      return run('artwork.batch', { action: 'transforms', ids, transforms });
    }), button('复制选中对象', () => run('artwork.batch', { action: 'duplicate', ids })),
    button('删除选中对象', () => showDialog('批量删除', notice(`删除 ${objects.length} 个对象，可通过一次撤销恢复。`), [
      { label: '取消', cancel: true, run: close => close() },
      { label: '删除', run: close => { close(); run('artwork.batch', { action: 'delete', ids, confirmed: true }); } }
    ]), 'danger'));
  return true;
}
