'use strict';

// Only the main process calls the fixed lifecycle operations and native dialogs.
async function confirmClose({ request, choose, report }) {
  const call = async (method, params) => {
    const response = await request(method, params);
    if (!response.ok) throw Object.assign(new Error(response.error.message), response.error);
    return response.value;
  };
  try {
    const state = await call('app.closeState');
    if (state.blockers.length) {
      await report('当前操作尚未结束', state.blockers.join('\n')); return false;
    }
    let action = 'discard';
    if (state.dirty.length || state.candidates) {
      const response = await choose({ type: 'question', title: '关闭 Cavo', message: state.dirty.length ? '关闭前保存工程修改？' : '关闭尚未应用的候选？',
        detail: [...state.dirty.map(p => `• ${p.title}`), ...(state.candidates ? [`另有 ${state.candidates} 个未应用候选，关闭后将移除。`] : [])].join('\n'),
        buttons: state.dirty.length ? ['取消', '保存并关闭', '放弃修改并关闭'] : ['取消', '关闭'], defaultId: 0, cancelId: 0, noLink: true });
      if (response === 0) return false;
      action = state.dirty.length && response === 1 ? 'save' : 'discard';
    }
    await call('app.prepareClose', { token: state.token, action });
    return true;
  } catch (error) { await report('未能安全关闭', error.message); return false; }
}
module.exports = { confirmClose };
