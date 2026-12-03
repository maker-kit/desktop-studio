import { button, el, field, notice, showDialog } from './dom.mjs';

const numeric = (value, step = 1) => el('input', { type: 'number', value, step });
const short = hash => `${hash.slice(0, 12)}…${hash.slice(-6)}`;

// FDM print panel: placement, filament slots, slicing, layer preview, preflight
// and dispatch. Every value shown comes from the host snapshot of the project.
export function fdmPanel(container, { workspace, state, run, request, onError, view }) {
  const fdm = workspace.fdm, job = fdm.job, frozen = { workspaceId: workspace.id, epoch: workspace.epoch, expectedRevision: workspace.revision };
  container.append(el('h3', {}, 'FDM 打印'), notice(`${fdm.printer.label} · ${fdm.engine.id} ${fdm.engine.version} · ${fdm.process}`));

  const min = [0, 1].map(axis => Math.min(...fdm.parts.map(part => part.boundsMm.min[axis]))), max = [0, 1].map(axis => Math.max(...fdm.parts.map(part => part.boundsMm.max[axis])));
  const x = numeric(((min[0] + max[0]) / 2).toFixed(1)), y = numeric(((min[1] + max[1]) / 2).toFixed(1));
  container.append(el('h3', {}, '摆放'), el('div', { className: 'field-grid' }, field('中心 X · mm', x), field('中心 Y · mm', y)),
    el('div', { className: 'fdm-row' }, button('居中', () => run('fdm.place', {}), 'fdm-action'), button('摆放到打印床', () => run('fdm.place', { x: Number(x.value), y: Number(y.value) }), 'fdm-action', { 'data-fdm-place': 'true' })), notice(`打印床 ${fdm.printer.bedMm[0]} × ${fdm.printer.bedMm[1]} mm，高 ${fdm.printer.heightMm} mm；模型底面落在床面。`));
  container.append(notice('用箭头选中一个部件，再拖动画布上的「拖动摆放模型」。所有部件会一起沿打印床移动。'));


  container.append(el('h3', {}, '部件与耗材槽'));
  if (fdm.parts.length === 1) container.append(notice('该模型只有一个部件，没有可分别指派的材料区域（纹理颜色不能作为耗材区域）。整体使用下面所选的槽；多色打印需要模型拆分为多个部件。'));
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

  container.append(el('h3', {}, '切片与预检'));
  const issues = [...fdm.issues, ...(job?.stale ? [{ code: 'job_stale', message: '摆放或耗材已变化，旧作业已过期，需要重新切片' }] : [])];
  if (issues.length) container.append(el('ul', { className: 'fdm-issues', 'aria-label': '预检问题' }, issues.map(issue => el('li', { 'data-fdm-issue': issue.code },
    issue.target?.nodeId ? button(issue.message, () => run('studio.select', { nodeId: issue.target.nodeId }), 'text-button', { title: '在视图中定位该部件' }) : issue.message))));
  else container.append(el('p', { className: 'notice fdm-pass', 'data-fdm-preflight': job ? 'passed' : 'ready' }, job ? '预检通过：打印床范围、耗材槽映射、目标机型与作业版本一致。' : '设置检查通过，可以切片。'));
  if (fdm.slicing) {
    container.append(el('progress', { max: 100, value: fdm.slicing.percent, 'aria-label': '切片进度' }), notice(`${fdm.slicing.percent}% · ${fdm.slicing.message}`),
      button('停止切片', () => request('fdm.cancel').catch(onError), 'fdm-action fdm-wide', { 'data-keep-enabled': 'true' }));
    return;
  }
  // One primary button at a time: the next step of slice, dispatch, start.
  const current = Boolean(job) && !job.stale;
  container.append(button(job ? '重新切片' : '切片', () => run('fdm.slice'), current ? 'fdm-action fdm-wide' : 'primary fdm-wide', { 'data-fdm-slice': 'true', disabled: fdm.issues.length > 0 }));

  if (job) {
    const stats = job.stats, used = stats.filamentUsedG.map((grams, index) => `槽 ${index + 1} ${grams.toFixed(2)} g / ${(stats.filamentUsedMm[index] / 1000).toFixed(2)} m`).join('，');
    container.append(el('p', { className: 'notice device-identity', 'data-fdm-job': job.id }, `作业：${job.id}`),
      notice(`工程 revision ${job.revision} · ${job.size} B · SHA-256 ${short(job.sha256)}`),
      notice(`用料：${used}`), notice(`预计时长 ${stats.estimatedTime || '未知'} · ${stats.layers} 层 · 换料 ${stats.toolChanges} 次`));
    if (!job.stale) {
      const previewing = state.previewJob === job.id;
      container.append(button(previewing ? '返回模型视图' : '查看逐层预览', () => previewing ? view.hide() : view.show(job), 'fdm-action fdm-wide', { 'data-fdm-preview': 'true' }));
      if (previewing) {
        const layer = el('input', { type: 'range', min: 1, max: stats.layers, step: 1, value: state.layer, 'aria-label': '打印层' }), output = el('output', {});
        const toggles = [['extrude', '挤出'], ['tower', '换料塔'], ['toolchange', '换料'], ['travel', '空移'], ['custom', '起止动作']].map(([kind, label]) => {
          const box = el('input', { type: 'checkbox', checked: state.show[kind], 'aria-label': `显示${label}` });
          box.addEventListener('change', () => { state.show[kind] = box.checked; view.layer(state.layer, state.show); });
          return el('label', { className: 'fdm-toggle' }, box, label);
        });
        const describe = () => { output.textContent = `第 ${state.layer} / ${stats.layers} 层`; };
        layer.addEventListener('input', () => { state.layer = Number(layer.value); describe(); view.layer(state.layer, state.show); });
        describe();
        container.append(field('层', layer), output, el('div', { className: 'fdm-row fdm-toggles' }, toggles),
          notice('彩色为各槽挤出路径；模型旁的墙是切片引擎为换料生成的换料塔，紫色标记为换料位置。空移和起止动作（开头排料、结束停靠）默认隐藏。网格为打印床边界；全部来自本作业的 G-code。'));
      }
    }
  }

  const device = el('div', { className: 'device-panel' }), target = el('select', { 'aria-label': '打印设备' }, el('option', { value: fdm.device.id }, fdm.device.label));
  device.append(el('h3', {}, '打印设备'), target, notice('当前只接入虚拟打印机：它实际接收并校验作业字节后返回回执，不代表实机验证。'),
    button(fdm.receipt ? '重新下发' : '下发', () => request('fdm.dispatch', { ...frozen, jobId: job.id, deviceId: target.value }).catch(onError), fdm.receipt ? 'fdm-action fdm-wide' : 'primary fdm-wide', { 'data-fdm-dispatch': 'true', disabled: !fdm.canDispatch }));
  if (fdm.receipt) {
    const receipt = fdm.receipt;
    device.append(el('p', { className: 'notice device-identity', 'data-device-job': receipt.jobId, 'data-fdm-receipt': receipt.state }, `打印机已收到作业：${receipt.jobId}`),
      notice(`回执 ${receipt.receiptId} · 收到 ${receipt.receivedBytes} B · SHA-256 ${short(receipt.sha256)}${receipt.sha256 === job.sha256 ? '（与预览作业一致）' : ''}`),
      notice(receipt.state === 'received' ? `状态：已接收，尚未启动 · ${receipt.receivedAt}` : receipt.state === 'finished' ? `虚拟打印完成 · ${receipt.finishedAt}` : '虚拟打印进行中'));
    if (receipt.progress) device.append(el('progress', { max: 100, value: receipt.state === 'finished' ? 100 : receipt.progress.percent, 'aria-label': '虚拟打印进度', 'data-fdm-progress': receipt.state }),
      notice(`${receipt.state === 'finished' ? 100 : receipt.progress.percent}% · 第 ${receipt.state === 'finished' ? receipt.layers : receipt.progress.layer} / ${receipt.layers} 层 · 虚拟设备按时间模拟的进度，不是实机测量`));
    if (receipt.state === 'received') device.append(button('启动打印…', () => showDialog('启动打印', notice(`将在${fdm.device.label}上启动作业 ${receipt.jobId}。这是虚拟设备，不会驱动实机。`), [
      { label: '取消', cancel: true, run: close => close() },
      { label: '确认启动', primary: true, run: close => { close(); request('fdm.start', { ...frozen, jobId: job.id, receiptId: receipt.receiptId, confirmed: true }).catch(onError); } }]), 'primary fdm-wide'));
  }
  container.append(device);
}
