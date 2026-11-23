import { button, el, field, notice, showDialog } from './dom.mjs';
import { stamp } from './inspector.mjs';

export function projectDialog({ workspace, request, onWorkspace, onError, onModel }) {
  const frozen = workspace && stamp(workspace);
  const status = notice(''), actions = el('div', { className: 'stack' });
  let busy = false, checkout = workspace?.checkout;
  const run = async (method, args = {}, done) => {
    if (busy) return;
    busy = true; status.textContent = '正在处理…';
    for (const control of actions.querySelectorAll('button,input')) control.disabled = true;
    try {
      const value = await request(method, { ...frozen, ...args });
      if (value === null) { status.textContent = '已取消'; return; }
      status.textContent = '操作已确认'; await done?.(value);
    } catch (error) { status.textContent = error.message; onError(error); }
    finally { busy = false; for (const control of actions.querySelectorAll('button,input')) control.disabled = false; refresh.disabled = !checkout; }
  };
  const open = method => run(method, {}, value => { busy = false; modal.close(); onWorkspace(value); });
  const refresh = button('从工作区刷新', () => run('studio.refresh', { workspaceBaseToken: checkout.workspaceBaseToken }, result => {
    status.textContent = result.changed ? '工作区修改已通过 SDK 校验并读入，可撤销；请保存。' : '工作区内容没有变化';
  }), '', { disabled: !checkout });
  actions.append(button('新建作品', () => open('studio.new')), button('打开工程目录', () => open('studio.open')), button('导入工程归档', () => open('studio.import')));
  if (workspace && onModel) actions.append(button('导入 GLB 模型', () => { modal.close(); onModel(); }, '', { 'aria-label': '导入 GLB 模型' }));
  if (workspace) {
    const name = el('input', { value: workspace.title || '', maxlength: 160 });
    actions.append(field('作品名称', name), button('重命名', () => run('studio.rename', { title: name.value }, () => { busy = false; modal.close(); })),
      button('保存工程', () => run('studio.save')), button('导出工程归档', () => run('studio.export', {}, () => { status.textContent = 'SDK 工程归档已导出'; })),
      el('details', {}, el('summary', {}, '外部工作区编辑'), notice('签出当前版本后，可在工程目录的 workspace 中编辑。刷新使用签出版本与 token 校验；过期或无效内容保留当前工程。'),
        notice(workspace.root),
        button('签出当前工作区', () => run('studio.checkout', {}, result => { checkout = result; status.textContent = `工作区已签出 · revision ${result.revision}`; })),
        button('检查工作区', () => run('studio.check', {}, result => { status.textContent = `${({ unchanged: '工作区没有变化', changed: '发现外部修改，可以刷新', conflict: '签出版本已过期，请重新签出', invalid: '工作区内容无效' })[result.state] || result.state}${result.diagnostics?.length ? '\n' + result.diagnostics.join('\n') : ''}`; })), refresh));
  }
  const modal = showDialog('工程', el('div', { className: 'stack' }, actions, status));
  modal.dialog.addEventListener('cavo-close-request', event => { if (busy) event.preventDefault(); });
  modal.dialog.addEventListener('cancel', event => { if (busy) event.preventDefault(); });
  return modal;
}
