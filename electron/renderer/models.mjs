import { button, el, field, notice, showDialog } from './dom.mjs';
import { stamp } from './inspector.mjs';
import { multiply } from './geometry.mjs';
const numeric = (value, min, max, step = .1) => el('input', { type: 'number', value, min, max, step });

export function modelImportDialog({ workspace, capabilities, request, onError }) {
  if (!workspace || workspace.readOnly) return;
  const frozen = stamp(workspace), modes = capabilities?.scene3d?.gltfImportModes || [];
  const mode = el('select', { 'aria-label': '模型导入方式' }, modes.map(value => el('option', { value }, value === 'strict' ? '严格导入' : '仅导入几何')));
  const description = notice('');
  const describe = () => { description.textContent = mode.value === 'geometryOnly' ? '保留模型几何、层级和原始文件；材质、纹理等外观信息不会导入。动画、骨骼及不支持的扩展仍无法导入。' : '按 SDK 支持的模型格式严格检查，遇到不支持的内容时停止导入。'; };
  mode.addEventListener('change', describe); describe();
  showDialog('导入三维模型', el('div', { className: 'stack' }, field('导入方式', mode), description), [
    { label: '取消', cancel: true, run: close => close() }, { label: '选择 GLB 文件并导入', primary: true, run: close => { close(); request('model.import', { ...frozen, mode: mode.value }).catch(onError); } }
  ]);
}

export function nodeProperties(container, node, workspace, run) {
  const matrix = node.localTransform, position = [12, 13, 14].map(i => numeric(matrix[i]));
  const definition = workspace.scene.space3d.definitions.find(d => d.id === node.definitionId);
  const bounds = definition?.boundsMm, originalWidth = bounds ? (bounds.max[0] - bounds.min[0]) * Math.hypot(...matrix.slice(0, 3)) : 0;
  const width = originalWidth > 0 ? numeric(originalWidth, .001, 100000) : null, scale = numeric(100, .1, 10000, 1);
  const rotation = [0, 1, 2].map(() => numeric(0, -360, 360, 1));
  container.append(el('div', { className: 'field-grid' }, position.map((input, i) => field(`${['X', 'Y', 'Z'][i]} · mm`, input))),
    width ? field('模型宽度 · mm（等比）', width) : field('相对等比缩放 · %', scale),
    el('div', { className: 'field-grid' }, rotation.map((input, i) => field(`相对旋转 ${['X', 'Y', 'Z'][i]} · °`, input))),
    button('应用模型变换', () => {
      const [x, y, z] = rotation.map(input => Number(input.value) * Math.PI / 180), cx = Math.cos(x), sx = Math.sin(x), cy = Math.cos(y), sy = Math.sin(y), cz = Math.cos(z), sz = Math.sin(z);
      const rx = [1,0,0,0,0,cx,sx,0,0,-sx,cx,0,0,0,0,1], ry = [cy,0,-sy,0,0,1,0,0,sy,0,cy,0,0,0,0,1], rz = [cz,sz,0,0,-sz,cz,0,0,0,0,1,0,0,0,0,1];
      const next = multiply(multiply(multiply(rz, ry), rx), matrix), factor = width ? Number(width.value) / originalWidth : Number(scale.value) / 100;
      for (const base of [0, 4, 8]) for (let i = 0; i < 3; i++) next[base + i] *= factor;
      position.forEach((input, i) => { next[12 + i] = Number(input.value); });
      return run('model.transform', { id: node.id, localTransform: next });
    }), button('删除所选模型', () => showDialog('删除所选模型', notice('所选模型及其子级将被删除，可通过撤销恢复。若关联表面仍有加工内容，SDK 将拒绝删除。'), [
      { label: '取消', cancel: true, run: close => close() }, { label: '删除模型', run: close => { close(); run('model.delete', { id: node.id, confirmed: true }); } }
    ]), 'danger'));
}
