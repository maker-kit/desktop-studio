import { createHash } from 'node:crypto';
import { failure } from './workspace/tasks.mjs';

// Main-process close dialogs use these fixed operations. They are not renderer IPC.
export class ApplicationLifecycle {
  constructor(application) { this.app = application; this.prepared = false; }
  state() {
    const app = this.app, w = app.workspace;
    const projects = [...w.contexts.values()].map(context => {
      const scene = context.read();
      return { id: context.id, epoch: context.epoch, revision: scene.revision, headToken: scene.headToken,
        dirty: scene.dirty, title: scene.projectTitle || '未命名作品', proposal: context.proposal?.state };
    });
    const blockers = [];
    if (w.workflowLocked) blockers.push('设备作业尚无权威终态，请在加工面板停止或同步设备状态。');
    if (w.tasks.pending.size) blockers.push('SDK 任务尚未释放，请等待停止排空。');
    if (app.agent.active) blockers.push('AI 回合仍在处理，请先停止并等待执行记录结束。');
    if (app.connections.camera.active && !app.connections.camera.active.terminal) blockers.push('相机拍摄尚无权威终态，请先取消或同步相机。');
    if (app.operation || [...w.contexts.values()].some(c => c.busy)) blockers.push('工程操作尚未结束。');
    if (app.connections.busy || app.connections.requests.size || app.connections.account.busy) blockers.push('账户、社区或设备请求尚未结束。');
    const token = createHash('sha256').update(JSON.stringify({ projects, blockers })).digest('hex');
    return { token, projects, blockers, dirty: projects.filter(p => p.dirty), candidates: projects.filter(p => p.proposal === 'ready').length };
  }
  prepare({ token, action } = {}) {
    if (!['save', 'discard'].includes(action)) throw failure('invalid_arguments', '关闭动作无效');
    const state = this.state();
    if (state.blockers.length) throw failure('conflict', state.blockers.join('\n'));
    if (token !== state.token) throw failure('conflict', '关闭确认期间工程已变化，请重新确认');
    this.prepared = true;
    try {
      if (action === 'save') {
        for (const project of state.dirty) {
          const context = this.app.workspace.contexts.get(project.id);
          context.assertRevision(project.revision); context.request('save', {}, { expectedRevision: project.revision });
        }
      }
      this.app.workspace.publish();
      return { prepared: true };
    } catch (error) { this.prepared = false; this.app.workspace.publish(); throw error; }
  }
}
