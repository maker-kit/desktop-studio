import { button, el, field, icon, notice, showDialog } from './dom.mjs';
import { jobDispatch } from './job-dispatch.mjs';

const numeric = (value, step = 1) => el('input', { type: 'number', value, step });
const heading = (title, detail, content) => el('div', { className: 'fdm-heading' }, el('h3', {}, title),
  button('?', () => showDialog(detail, el('div', { className: 'fdm-detail' }, content())), 'fdm-help',
    { 'aria-label': detail, 'aria-haspopup': 'dialog', title: detail }));

function status(label, attrs, complete = false) {
  return el('p', { ...attrs, className: complete ? 'fdm-status fdm-complete' : 'fdm-status' },
    complete ? icon('check') : null, label);
}

export function fdmLayerBar(state, renderLayer) {
  const slider = el('input', { type: 'range', min: 1, step: 1, 'aria-label': '打印层' });
  const count = el('output', {});
  const refresh = () => {
    count.textContent = `${state.layer} / ${slider.max} 层`;
    slider.setAttribute('aria-valuetext', `第 ${count.textContent}`);
    for (const control of modes.children)
      control.setAttribute('aria-pressed', String(control.dataset.layerMode === state.layerMode));
  };
  const modes = el('div', { className: 'fdm-layer-modes', role: 'group', 'aria-label': '刀路显示模式' },
    ...[['cumulative', '累计'], ['single', '单层']].map(([mode, label]) => button(label, () => {
      state.layerMode = mode;
      refresh();
      renderLayer();
    }, '', { 'data-layer-mode': mode })));
  const node = el('div', { className: 'fdm-layer-bar', role: 'group', 'aria-label': '分层刀路', hidden: true }, slider, count, modes);
  slider.addEventListener('input', () => {
    state.layer = Number(slider.value);
    refresh();
    renderLayer();
  });
  return { node, update(layers) {
    node.hidden = !layers;
    if (!layers) return;
    slider.max = layers;
    slider.value = state.layer;
    refresh();
  } };
}

// FDM print panel: placement, filament slots, slicing, layer preview, preflight
// and dispatch. Every value shown comes from the host snapshot of the project.
export function fdmPanel(container, { workspace, state, run, request, onError, view }) {
  const fdm = workspace.fdm, job = fdm.job, frozen = { workspaceId: workspace.id, epoch: workspace.epoch, expectedRevision: workspace.revision };
  container.append(heading('FDM 打印', '打印配置', () => notice(`${fdm.printer.label} · ${fdm.engine.id} ${fdm.engine.version} · ${fdm.process}`)));

  const min = [0, 1].map(axis => Math.min(...fdm.parts.map(part => part.boundsMm.min[axis]))), max = [0, 1].map(axis => Math.max(...fdm.parts.map(part => part.boundsMm.max[axis])));
  const x = numeric(((min[0] + max[0]) / 2).toFixed(1)), y = numeric(((min[1] + max[1]) / 2).toFixed(1));
  container.append(heading('摆放', '摆放说明', () => [
    notice(`打印床 ${fdm.printer.bedMm[0]} × ${fdm.printer.bedMm[1]} mm，高 ${fdm.printer.heightMm} mm。模型底面贴床。`),
    notice('用箭头选中一个部件，再拖动画布上的「拖动摆放模型」。所有部件会一起沿打印床移动。'),
  ]), el('div', { className: 'field-grid' }, field('中心 X · mm', x), field('中心 Y · mm', y)),
    el('div', { className: 'fdm-row' }, button('居中', () => run('fdm.place', {}), 'fdm-action'), button('摆放到打印床', () => run('fdm.place', { x: Number(x.value), y: Number(y.value) }), 'fdm-action', { 'data-fdm-place': 'true' })));

  container.append(heading('部件与耗材槽', '耗材槽说明', () => notice(fdm.parts.length === 1
    ? '这个模型只有一个部件，整件共用一个耗材槽。要分别指派颜色，请将模型拆成多个部件。'
    : '为每个部件选择耗材槽。切片将按各槽的耗材与颜色生成刀路。')));
  for (const part of fdm.parts) {
    const slot = el('select', { 'aria-label': `${part.name} 的耗材槽`, 'data-fdm-part': part.name }, el('option', { value: '' }, '未指派'),
      fdm.slots.map((_, index) => el('option', { value: index }, `槽 ${index + 1}`)));
    slot.value = part.slot === null ? '' : String(part.slot);
    slot.addEventListener('change', () => run('fdm.setup', { parts: { [part.nodeId]: slot.value === '' ? null : Number(slot.value) } }));
    container.append(el('div', { className: 'fdm-row' }, el('span', { className: 'fdm-swatch', style: `background:${part.color || 'transparent'}`, title: part.color ? `设计颜色 ${part.color}` : '没有设计颜色' }),
      button(part.name, () => run('studio.select', { nodeId: part.nodeId }), 'text-button fdm-name'), slot));
  }
  fdm.slots.forEach((slot, index) => {
    const color = el('input', { type: 'color', value: slot.color, 'aria-label': `槽 ${index + 1} 耗材颜色` });
    const material = el('select', { 'aria-label': `槽 ${index + 1} 耗材`, 'data-fdm-slot': index + 1 }, el('option', { value: '' }, '未装载'), fdm.materials.map(item => el('option', { value: item.id }, item.label)));
    material.value = slot.material || '';
    const commit = () => run('fdm.setup', { slots: fdm.slots.map((current, i) => i === index ? { material: material.value || null, color: color.value } : current) });
    color.addEventListener('change', commit); material.addEventListener('change', commit);
    container.append(el('div', { className: 'fdm-row' }, color, el('span', { className: 'fdm-name' }, `槽 ${index + 1}`), material));
  });

  container.append(heading('切片与预检', '切片作业明细', () => {
    const preflight = notice('预检检查打印床范围、耗材槽、机型与工程版本。');
    if (!job) return [preflight, notice('切片后可查看作业明细。')];
    const stats = job.stats;
    const used = stats.filamentUsedG.map((grams, index) => `槽 ${index + 1} ${grams.toFixed(2)} g / ${(stats.filamentUsedMm[index] / 1000).toFixed(2)} m`).join('，');
    return [preflight, notice(`作业 ${job.id} · ${job.vase ? '花瓶模式' : '标准切片'}`), notice(`工程修订 ${job.revision} · ${job.size} B`),
      notice(`SHA-256 ${job.sha256}`), notice(`用料 ${used}`),
      notice(`预计 ${stats.estimatedTime || '未知'} · ${stats.layers} 层 · 换料 ${stats.toolChanges} 次`)];
  }));
  const vase = el('input', { type: 'checkbox', checked: fdm.vase, 'aria-label': '花瓶模式' });
  vase.addEventListener('change', () => run('fdm.setup', { vase: vase.checked }));
  container.append(el('label', { className: 'fdm-toggle', title: '单件单耗材，保留底层，外壁连续抬升' }, vase, '花瓶模式'));
  const issues = [...fdm.issues, ...(job?.stale ? [{ code: 'job_stale', message: '摆放或耗材已变化，旧作业已过期，需要重新切片' }] : [])];
  if (issues.length) container.append(el('ul', { className: 'fdm-issues', 'aria-label': '预检问题' }, issues.map(issue => el('li', { 'data-fdm-issue': issue.code },
    issue.target?.nodeId ? button(issue.message, () => run('studio.select', { nodeId: issue.target.nodeId }), 'text-button', { title: '在视图中定位该部件' }) : issue.message))));
  else if (!job && !fdm.slicing) container.append(notice('可以切片'));
  if (fdm.slicing) {
    container.append(el('progress', { max: 100, value: fdm.slicing.percent, 'aria-label': '切片进度' }), notice(`${fdm.slicing.percent}% · ${fdm.slicing.message}`),
      button('停止切片', () => request('fdm.cancel').catch(onError), 'fdm-action fdm-wide', { 'data-keep-enabled': 'true' }));
    return;
  }
  // One primary button at a time: the next step of slice, dispatch, start.
  const current = Boolean(job) && !job.stale;
  container.append(button(job ? '重新切片' : '切片', () => run('fdm.slice'), current ? 'fdm-action fdm-wide' : 'primary fdm-wide', { 'data-fdm-slice': 'true', disabled: fdm.issues.length > 0 }));

  if (job) {
    if (current) container.append(status('切片完成', { 'data-fdm-job': job.id, 'data-fdm-preflight': 'passed' }, true));
    if (!job.stale) {
      const previewing = state.previewJob === job.id;
      container.append(button(previewing ? '返回模型视图' : '查看逐层预览', () => previewing ? view.hide() : view.show(job), 'fdm-action fdm-wide', { 'data-fdm-preview': 'true' }));
      if (previewing) {
        const updateLayer = () => view.layer(state.layer, state.show, state.layerMode);
        const toggles = () => [['extrude', '挤出'], ['tower', '换料塔'], ['toolchange', '换料'], ['travel', '空移'], ['custom', '起止动作']].map(([kind, label]) => {
          const box = el('input', { type: 'checkbox', checked: state.show[kind], 'aria-label': `显示${label}` });
          box.addEventListener('change', () => { state.show[kind] = box.checked; updateLayer(); });
          return el('label', { className: 'fdm-toggle' }, box, label);
        });
        container.append(heading('分层刀路', '刀路图例', () => [el('div', { className: 'fdm-legend' }, toggles()),
          notice('彩色为各槽挤出路径；模型旁的墙是切片引擎为换料生成的换料塔，紫色标记为换料位置。空移和起止动作（开头排料、结束停靠）默认隐藏。网格为打印床边界；全部来自本作业的 G-code。')]));
      }
    }
  }

  const device = el('div', { className: 'device-panel' }), receipt = fdm.receipt;
  const complete = receipt?.state === 'finished';
  const labels = { received: '已接收 · 待启动', printing: '打印中', finished: '作业完成' };
  const start = receipt?.state === 'received';
  const dispatch = () => button(receipt ? '重新下发' : '下发', () => request('fdm.dispatch',
    { ...frozen, jobId: job.id, deviceId: fdm.device.id }).catch(onError), 'primary fdm-wide',
  { 'data-fdm-dispatch': 'true', disabled: !fdm.canDispatch });
  const startButton = () => button('启动打印…', () => showDialog('启动打印', notice(`在「${fdm.device.label}」上启动作业 ${receipt.jobId}？`), [
    { label: '取消', cancel: true, run: close => close() },
    { label: '确认启动', primary: true, run: close => { close(); request('fdm.start', { ...frozen, jobId: job.id, receiptId: receipt.receiptId, confirmed: true }).catch(onError); } },
  ]), 'primary fdm-wide');
  const percent = complete ? 100 : receipt?.progress?.percent;
  jobDispatch(device, {
    name: fdm.device.label,
    status: labels[receipt?.state] || (fdm.canDispatch ? '待下发' : '等待有效切片'),
    attributes: receipt && { 'data-device-job': receipt.jobId, 'data-fdm-receipt': receipt.state },
    complete,
    progress: receipt?.progress && { percent, label: `${percent}% · 第 ${receipt.progress.layer} / ${receipt.layers} 层`,
      attributes: { 'aria-label': '作业进度', 'data-fdm-progress': receipt.state } },
    actions: start ? [startButton()] : receipt?.state === 'printing' ? [] : [dispatch()],
    details: () => [notice('本机 HTTP · 模拟打印'),
      ...(receipt ? [notice(`作业 ${receipt.jobId}`), notice(`回执 ${receipt.receiptId}`),
        notice(`收到 ${receipt.receivedBytes} B`), notice(`SHA-256 ${receipt.sha256}`),
        notice(`接收时间 ${receipt.receivedAt}`), ...(receipt.finishedAt ? [notice(`完成时间 ${receipt.finishedAt}`)] : []),
        ...(start && fdm.canDispatch ? [dispatch()] : [])] : [])],
  });
  container.append(device);
}
