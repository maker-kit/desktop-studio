import { button, el, field, notice, showDialog } from './dom.mjs';
import { glassProperties, materialFields, pointControls } from './glass.mjs';
import { nodeProperties } from './models.mjs';
import { boxDetails } from './furniture.mjs';
import { imageProperties, laserProperties } from './object-properties.mjs';
import { devicePanel } from './connections.mjs';
import { artworkBounds, batchProperties } from './selection.mjs';
import { layoutTools } from './layout.mjs';
import { fdmPanel } from './fdm.mjs';

export const stamp = workspace => ({ workspaceId: workspace.id, epoch: workspace.epoch, expectedRevision: workspace.revision });
const numeric = (value, min, max, step = 0.1) => el('input', { type: 'number', value, min, max, step });
const generatorFor = workspace => workspace?.scene?.space3d?.definitions?.map(d => d.extensions?.generator).find(g => g?.params);
export class Inspector {
  constructor(container, { request, onError, pointView = () => {} }) {
    this.request = request; this.onError = onError; this.pointView = pointView; this.mode = 'edit'; this.content = el('div', { className: 'panel-content' });
    this.editButton = button('编辑', () => this.setMode('edit'), 'inspector-tab active');
    this.processButton = button('加工', () => this.setMode('process'), 'inspector-tab');
    this.printButton = button('打印', () => this.setMode('print'), 'inspector-tab');
    this.fdmState = { show: { extrude: true, tower: true, toolchange: true, travel: false, custom: false } };
    container.append(el('header', { className: 'panel-header' }, this.editButton, this.processButton, this.printButton), this.content);
  }
  setMode(mode) { this.mode = mode; if (mode === 'edit') this.camView?.(false); this.update(this.workspace); }
  update(workspace) {
    // An assistant-generated print model opens on its print panel once.
    if (workspace?.fdm?.generated && !workspace.proposalId && this.printOpened !== workspace.id) { this.printOpened = workspace.id; this.mode = 'print'; }
    if (this.mode === 'print' && !workspace?.fdm) this.mode = 'edit';
    this.workspace = workspace; this.onUpdate?.(); this.content.replaceChildren(); this.printButton.hidden = !workspace?.fdm;
    this.printButton.classList.toggle('active', this.mode === 'print');
    this.editButton.classList.toggle('active', this.mode === 'edit'); this.processButton.classList.toggle('active', this.mode === 'process');
    if (!workspace) return;
    const frozen = stamp(workspace);
    const run = (method, args = {}) => this.request(method, { ...frozen, ...args }).catch(this.onError);
    if (this.mode === 'print') fdmPanel(this.content, { workspace, state: this.fdmState, run, request: this.request, onError: this.onError, view: this.fdmView });
    else if (this.mode === 'process') this.process(workspace, run);
    else this.edit(workspace, run);
    if (workspace.readOnly) {
      this.content.prepend(notice(workspace.proposalId ? '生成预览 · 尚未应用' : '正在处理工程操作'));
      for (const control of this.content.querySelectorAll('input,textarea,select,button')) if (!control.closest('.device-panel')) control.disabled = true;
      for (const control of this.content.querySelectorAll('[data-cancel-cam],[data-keep-enabled]')) control.removeAttribute('disabled');
      for (const control of this.content.querySelectorAll('[data-cancel-camera],[data-camera-sync]')) control.removeAttribute('disabled');
    }
  }
  edit(workspace, run) {
    if (batchProperties(this.content, workspace, run)) return;
    const object = workspace.scene.objects.find(o => o.id === workspace.selection?.objectId);
    if (object) {
      this.content.append(el('h3', {}, object.name || '选中对象'));
      if (object.kind === 'text') {
        const text = el('textarea', { rows: 3, value: object.content });
        const size = numeric(object.sizeMm, 0.1, 500);
        this.content.append(field('文字', text), field('字号 · mm', size), button('更新文字', () => run('artwork.text', { objectId: object.id, text: text.value, sizeMm: Number(size.value) })));
      }
      const [a, b, c, d, tx, ty] = object.transform;
      const sx = Math.hypot(a, b), sy = Math.hypot(c, d), angle = Math.atan2(b, a), bounds = artworkBounds(object, false);
      const x = numeric(tx), y = numeric(ty), width = numeric(bounds.width * sx, 0.1), height = numeric(bounds.height * sy, 0.1), rotation = numeric(angle * 180 / Math.PI, -360, 360);
      this.content.append(el('div', { className: 'field-grid' }, field('X · mm', x), field('Y · mm', y), field('W · mm', width), field('H · mm', height), field('旋转 · °', rotation)),
        button('应用位置与尺寸', () => {
          const radians = Number(rotation.value) * Math.PI / 180, nx = Number(width.value) / bounds.width, ny = Number(height.value) / bounds.height;
          return run('artwork.transform', { id: object.id, transform: [Math.cos(radians) * nx, Math.sin(radians) * nx, -Math.sin(radians) * ny, Math.cos(radians) * ny, Number(x.value), Number(y.value)] });
        }));
      if (object.kind === 'image') imageProperties(this.content, object, run, (method, args) => this.request(method, { ...stamp(workspace), ...args }), this.onError);

      this.content.append(button('删除对象', () => showDialog('删除对象', notice(`删除“${object.name || '选中对象'}”后，可以通过撤销恢复。`), [
        { label: '取消', cancel: true, run: close => close() }, { label: '删除', run: close => { close(); run('artwork.delete', { id: object.id, confirmed: true }); } }
      ]), 'danger'));
    } else this.content.append(notice('点选画布中的内容，调整位置、尺寸与样式。'));
    const nodes = (workspace.scene.space3d?.nodes || []).filter(n => !n.extensions?.cavoFdm);
    if (nodes.length) {
      const node = nodes.find(n => n.id === workspace.selection?.nodeId) || (nodes.length === 1 ? nodes[0] : null), definition = workspace.scene.space3d.definitions.find(d => d.id === node?.definitionId);
      const parts = el('select', { 'aria-label': '选中板件' }, el('option', { value: '' }, '选择板件 / 模型'), nodes.map(n => el('option', { value: n.id }, n.name)));
      parts.value = node?.id || ''; parts.addEventListener('change', () => run('studio.select', { nodeId: parts.value }));
      this.content.append(el('h3', {}, '板件与模型'), parts);
      if (node) {
        const role = node.extensions?.furnitureRole || definition?.extensions?.generator?.role;
        if (['front', 'lid', 'top'].includes(role) || workspace.scene.space3d.surfaceBindings?.some(b => b.nodeId === node.id))
          this.content.append(button('编辑板面', () => run('studio.view', { mode: 'surface', nodeId: node.id })));
        nodeProperties(this.content, node, workspace, run);
        if (definition?.kind === 'pointSet') glassProperties(this.content, workspace, node, run);
        if (definition?.kind === 'mesh' && !definition.extensions?.generator) this.content.append(button('生成内雕候选点', () => this.sampleDialog(workspace, node, run)));
      }
    }
    const generator = generatorFor(workspace);
    if (['finger-joint-box', 'single-sheet-table'].includes(generator?.id)) this.furniture(generator, run);
    else if (generator) this.content.append(notice('此板件组合没有参数面板，请在聊天中描述要修改的设计。'));
    if (workspace.modelImportWarnings?.length) this.content.append(notice('上次模型导入的 SDK 警告：'),
      el('pre', { className: 'error-message' }, JSON.stringify(workspace.modelImportWarnings, null, 2)));
  }
  furniture(generator, run) {
    const params = structuredClone(generator.params), box = generator.id === 'finger-joint-box';
    const fields = box ? [['widthMm', '宽'], ['depthMm', '深'], ['heightMm', '高'], ['materialThicknessMm', '板厚'], ['fingerWidthMm', '指接宽'], ['fitClearanceMm', '配合间隙']]
      : [['tableLengthMm', '长'], ['tableWidthMm', '宽'], ['tableHeightMm', '高'], ['materialThicknessMm', '板厚'], ['tenonWidthMm', '榫宽'], ['layoutGapMm', '排版间距']];
    this.content.append(el('h3', {}, box ? '规则盒' : '单板桌'));
    const grid = el('div', { className: 'field-grid' });
    for (const [key, title] of fields) {
      const input = numeric(params[key], key === 'fitClearanceMm' ? 0 : 0.1);
      input.addEventListener('input', () => { params[key] = Number(input.value); }); grid.append(field(`${title} · mm`, input));
    }
    this.content.append(grid);
    if (box) {
      const lid = el('select', {}, el('option', { value: 'none' }, '无盖'), el('option', { value: 'removable' }, '活动盖'));
      lid.value = params.lid?.kind || 'none'; lid.addEventListener('change', () => { params.lid = lid.value === 'none' ? { kind: 'none' } : { kind: 'removable', clearanceMm: 0.2 }; });
      this.content.append(field('盒盖', lid));
      boxDetails(this.content, params);
    }
    this.content.append(button('更新作品', () => run('furniture.edit', box ? { design: { ...params, kind: 'fingerJointBox' } } : { params }), 'primary'));
  }
  sampleDialog(workspace, node, run) {
    const spacing = numeric(1, .2, 2), material = materialFields(workspace, node);
    showDialog('玻璃内雕候选点', el('div', { className: 'stack' }, field('点间距 · mm', spacing), material.container, notice('SDK 网格表面采样会保存真实候选点与材料范围，暂不支持设备下发。')), [
      { label: '取消', cancel: true, run: close => close() }, { label: '生成', primary: true, run: close => { close(); run('model.sample', { ...material.value(), targetSpacingMm: Number(spacing.value) }); } }
    ]);
  }
  process(workspace, run) {
    layoutTools(this.content, workspace, this.deviceState, run);
    const selectedObject = workspace.scene.objects.find(o => o.id === workspace.selection?.objectId);
    if (selectedObject) laserProperties(this.content, selectedObject, run);
    const cam = workspace.cam;
    this.content.append(el('h3', {}, '加工预览'), notice(cam?.message || '按当前工程、材料与加工范围生成预览。'));
    if (workspace.view.mode === 'surface') this.content.append(notice('当前范围：所选板面雕刻 · 局部毫米坐标 · 仅虚拟设备'),
      ...(!workspace.scene.space3d?.surfaceBindings?.some(binding => binding.id === workspace.selection?.surfaceBindingId && binding.objectIds.length)
        ? [notice('请先在板面导入木纹图片或添加其他雕刻内容。')] : []));
    if (cam?.state === 'running') { this.content.append(button('停止生成', () => this.request('cam.cancel').catch(this.onError), '', { 'data-cancel-cam': 'true' })); return; }
    const generator = generatorFor(workspace);
    const space = workspace.scene.space3d, pointNode = space?.nodes?.find(n => n.id === workspace.selection?.nodeId && space.definitions.some(d => d.id === n.definitionId && d.kind === 'pointSet'))
      || (!generator && space?.nodes?.find(n => space.definitions.some(d => d.id === n.definitionId && d.kind === 'pointSet')));
    let router;
    if (generator?.id === 'single-sheet-table' && workspace.view.mode !== 'surface') {
      const tabletop = space?.nodes?.find(node => {
        const definition = space.definitions.find(d => d.id === node.definitionId);
        const part = definition?.extensions?.generator;
        return part?.id === 'single-sheet-table' && (node.extensions?.furnitureRole || part.role) === 'top';
      });
      this.content.append(notice('整板开料仅供软件预览。桌板雕刻需单独生成板面作业。'));
      if (tabletop) this.content.append(button('进入桌板雕刻', () => run('studio.view', { mode: 'surface', nodeId: tabletop.id })));
      const diameter = numeric(3, 1, 8), depth = numeric(2, 1, 5);
      this.content.append(field('刀具直径 · mm', diameter), field('每层深度 · mm', depth));
      router = () => ({ toolDiameterMm: Number(diameter.value), stockThicknessMm: generator.params.materialThicknessMm,
        stepDownMm: Number(depth.value), stockAllowanceMm: 0, insideCornerRelief: 'dogbone', tabs: { widthMm: 8, heightMm: 2, countPerOuterContour: 4 } });
    }
    this.content.append(button('生成加工预览', () => run('cam.generate', pointNode ? { target: 'glass', nodeId: pointNode.id } : router ? { router: router() } : {}), 'primary'));
    if (cam?.state === 'ready') {
      if (cam.target === 'glass') pointControls(this.content, cam, this.pointView);
      else {
        const progress = el('input', { type: 'range', min: 0, max: 1, step: .001, value: 1, 'aria-label': '软件刀路查看比例' });
        progress.addEventListener('input', () => this.camView?.(true, Number(progress.value)));
        this.content.append(notice(`${cam.plan.operations?.length || 0} 项加工操作`), button('在画布查看路径', () => this.camView?.(true, Number(progress.value)), '', { 'data-cam-view': 'true' }),
          button('返回作品视图', () => this.camView?.(false)), field('软件路径比例', progress), notice('虚线为空移，彩色为 SDK 加工路径；比例仅控制显示，不表示设备进度。'));
      }
      this.content.append(button('导出计划', () => run('cam.export')),
        button('查看原始计划', () => showDialog('SDK 加工计划', el('pre', { className: 'error-message' }, JSON.stringify(cam.plan, null, 2)))));
    }
    const device = el('div', { className: 'device-panel' });
    devicePanel(device, { state: this.deviceState, cam, workspace, request: this.request, onError: this.onError, account: () => this.onAccount?.() });
    this.content.append(device);
  }
}
