import { button, el, field, notice } from './dom.mjs';
const numeric = (value, min, max, step = .1) => el('input', { type: 'number', value, min, max, step });

export function materialFields(workspace, node) {
  const setup = workspace.scene.space3d?.pointEngravingSetups?.find(s => s.nodeId === node.id);
  const dims = workspace.scene.space3d?.extensions?.glassSizeMm || [60, 40, 80];
  const bounds = setup?.materialBoundsMm || { min: [-dims[0] / 2, -dims[1] / 2, 0], max: [dims[0] / 2, dims[1] / 2, dims[2]] };
  const sizes = bounds.max.map((n, i) => numeric(n - bounds.min[i], .1, 100000));
  const centers = [numeric((bounds.max[0] + bounds.min[0]) / 2), numeric((bounds.max[1] + bounds.min[1]) / 2), numeric(bounds.min[2])];
  const margin = numeric(setup?.marginMm ?? 1, 0);
  const container = el('div', { className: 'stack' }, el('div', { className: 'field-grid' }, sizes.map((input, i) => field(`${['宽', '深', '高'][i]} · mm`, input))),
    el('div', { className: 'field-grid' }, centers.map((input, i) => field(`${['中心 X', '中心 Y', '底部 Z'][i]} · mm`, input))), field('安全边距 · mm', margin));
  return { container, value: () => {
    const [x, y, z] = centers.map(input => Number(input.value)), [w, d, h] = sizes.map(input => Number(input.value));
    return { nodeId: node.id, materialBoundsMm: { min: [x - w / 2, y - d / 2, z], max: [x + w / 2, y + d / 2, z + h] }, marginMm: Number(margin.value) };
  } };
}

export function glassProperties(container, workspace, node, run) {
  const material = materialFields(workspace, node);
  container.append(el('h3', {}, '玻璃材料'), material.container, button('保存材料范围', () => run('glass.setup', material.value())));
}

export function nodeProperties(container, node, run) {
  const matrix = node.localTransform, position = [12, 13, 14].map(i => numeric(matrix[i])), scale = numeric(100, .1, 10000, 1), rotation = numeric(0, -360, 360, 1);
  container.append(el('div', { className: 'field-grid' }, position.map((input, i) => field(`${['X', 'Y', 'Z'][i]} · mm`, input))),
    field('相对等比缩放 · %', scale), field('绕父坐标 Z 旋转 · °', rotation),
    button('应用模型变换', () => {
      const next = [...matrix], angle = Number(rotation.value) * Math.PI / 180, factor = Number(scale.value) / 100;
      for (let i = 0; i < 3; i++) { const k = i * 4, x = matrix[k], y = matrix[k + 1]; next[k] = (x * Math.cos(angle) - y * Math.sin(angle)) * factor; next[k + 1] = (x * Math.sin(angle) + y * Math.cos(angle)) * factor; next[k + 2] *= factor; }
      position.forEach((input, i) => { next[12 + i] = Number(input.value); });
      return run('model.transform', { id: node.id, localTransform: next });
    }));
}

export function pointControls(container, cam, changed) {
  const progress = el('input', { type: 'range', min: 0, max: 1, step: .001, value: 1, 'aria-label': '软件点序比例' });
  const count = el('span', {}, `${cam.plan.pointCount} / ${cam.plan.pointCount}`);
  progress.addEventListener('input', () => { count.textContent = `${Math.floor(cam.plan.pointCount * Number(progress.value))} / ${cam.plan.pointCount}`; changed({ fraction: Number(progress.value) }); });
  const bounds = cam.plan.materialBoundsMm, slice = el('input', { type: 'range', min: bounds.min[2], max: bounds.max[2], step: .1, value: bounds.max[2], 'aria-label': '软件切片高度' });
  slice.addEventListener('input', () => changed({ sliceHeight: Number(slice.value) }));
  container.append(notice('SDK 点序 · 软件查看'), field('点序比例', progress), count, field('Z 切片 · mm', slice),
    notice(`${cam.plan.pointCount} 个点，${cam.plan.duplicatePointCount} 个重复点。此处比例仅控制预览显示。`));
}
