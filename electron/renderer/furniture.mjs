import { button, el, field, notice, showDialog } from './dom.mjs';
const number = (value, min, max, step = .1) => el('input', { type: 'number', value, min, max, step });
export function boxDetails(container, params) {
  const holes = el('div', { className: 'stack' }), dividers = el('div', { className: 'stack' });
  params.holeArrays ||= []; params.dividers ||= [];
  const remove = (title, array, item, render) => showDialog(`移除${title}`, notice('更新作品后生效，可撤销。'), [
    { label: '取消', cancel: true, run: close => close() }, { label: '移除', run: close => { array.splice(array.indexOf(item), 1); render(); close(); } }
  ]);
  const renderHoles = () => {
    holes.replaceChildren(...params.holeArrays.map((item, index) => {
      const part = el('select', {}, ['front', 'back', 'left', 'right', 'bottom', ...(params.lid?.kind === 'removable' ? ['lid'] : []), ...params.dividers.map(d => `divider-${d.id}`)].map(role => el('option', { value: role }, ({ front: '前板', back: '后板', left: '左板', right: '右板', bottom: '底板', lid: '盖板' })[role] || role)));
      part.value = item.partRole; part.addEventListener('change', () => { item.partRole = part.value; });
      const details = el('details', {}, el('summary', {}, `孔阵列 ${index + 1}`), field('板件', part));
      const grid = el('div', { className: 'field-grid' });
      for (const [key, label, min, max, step] of [['rows', '行数', 1, 100, 1], ['columns', '列数', 1, 100, 1], ['holeDiameterMm', '孔径 · mm', .1], ['rowSpacingMm', '行距 · mm', .1], ['columnSpacingMm', '列距 · mm', .1], ['originXMm', '起点 X · mm', 0], ['originYMm', '起点 Y · mm', 0], ['edgeMarginMm', '安全边距 · mm', 0]]) {
        const input = number(item[key], min, max, step); input.addEventListener('input', () => { item[key] = Number(input.value); }); grid.append(field(label, input));
      }
      details.append(grid, button('移除此阵列', () => remove('孔阵列', params.holeArrays, item, renderHoles), 'danger')); return details;
    }));
  };
  const renderDividers = () => {
    dividers.replaceChildren(...params.dividers.map(item => {
      const direction = el('select', {}, el('option', { value: 'frontBack' }, '前后纵向'), el('option', { value: 'leftRight' }, '左右横向'));
      direction.value = item.orientation; direction.addEventListener('change', () => { item.orientation = direction.value; });
      const position = number(item.positionMm, .1); position.addEventListener('input', () => { item.positionMm = Number(position.value); });
      return el('div', { className: 'stack' }, field('分隔板方向', direction), field('距外侧原点 · mm', position), button('移除此隔板', () => remove('分隔板', params.dividers, item, () => { renderDividers(); renderHoles(); }), 'danger'));
    }));
  };
  renderHoles(); renderDividers();
  container.append(el('details', {}, el('summary', {}, '规则孔阵列'), holes, button('添加孔阵列', () => {
    params.holeArrays.push({ id: `holes-${crypto.randomUUID().slice(0, 8)}`, partRole: 'front', rows: 2, columns: 3, holeDiameterMm: 5, rowSpacingMm: 15, columnSpacingMm: 15, originXMm: 30, originYMm: 30, edgeMarginMm: 5 }); renderHoles();
  })), el('details', {}, el('summary', {}, '分隔板'), dividers, button('添加分隔板', () => {
    params.dividers.push({ id: `divider-${crypto.randomUUID().slice(0, 8)}`, orientation: 'frontBack', positionMm: params.widthMm / 2 }); renderDividers(); renderHoles();
  })));
  const sheet = el('div', { className: 'field-grid' });
  for (const [key, label] of [['sheetLengthMm', '板材长 · mm'], ['sheetWidthMm', '板材宽 · mm'], ['layoutGapMm', '排版间距 · mm']]) {
    const input = number(params[key], key === 'layoutGapMm' ? 0 : .1); input.addEventListener('input', () => { params[key] = Number(input.value); }); sheet.append(field(label, input));
  }
  container.append(el('details', {}, el('summary', {}, '板材排版'), sheet), notice('SDK 校验孔、槽与板边的相交和留距；无效参数保留原工程并显示原因。'));
}
