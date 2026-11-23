import { setTimeout as delay } from 'node:timers/promises';

export const failure = (code, message, details) => Object.assign(new Error(message), { code, details });

export class TaskPool {
  constructor(native) { this.native = native; this.pending = new Map(); }
  hasPending(project) { return project === undefined ? this.pending.size > 0 : [...this.pending.values()].some(task => task.project === project); }
  async run(project, method, request, data, { signal, timeoutMs = 60_000, consume } = {}) {
    if (signal?.aborted) throw failure('cancelled', '操作已停止');
    const { handle } = this.native.invoke('maker', method, project, request, data);
    const task = { handle, project, cancelled: false, deadline: Date.now() + timeoutMs };
    this.pending.set(handle, task);
    let terminal = false;
    const cancel = () => {
      if (!task.cancelled) {
        task.cancelled = true;
        task.drainDeadline = Date.now() + 10_000;
        this.native.invoke('maker', 'cancelTask', handle);
      }
    };
    signal?.addEventListener('abort', cancel, { once: true });
    try {
      for (;;) {
        if (Date.now() >= task.deadline) { task.timedOut = true; cancel(); }
        const poll = this.native.invoke('maker', 'pollTask', handle).value;
        if (poll.state !== 'queued' && poll.state !== 'running') {
          terminal = true;
          if (task.cancelled) throw failure(task.timedOut ? 'timeout' : 'cancelled', task.timedOut ? 'SDK 操作超时' : '操作已停止', poll);
          if (poll.state !== 'succeeded') throw failure(poll.state === 'cancelled' ? 'cancelled' : 'failed',
            typeof poll.error === 'string' ? poll.error : poll.error?.message || `SDK 任务失败：${poll.state}`, poll);
          if (poll.stale) throw failure('conflict', '工程已变化，请按当前版本重试', poll);
          return consume ? await consume(handle, poll) : this.native.invoke('maker', 'takeJson', handle).value;
        }
        if (task.cancelled && Date.now() > task.drainDeadline) {
          task.requiresWorkerRestart = true;
          throw failure('unavailable', 'SDK 尚未确认停止；请保留当前工程并重新打开应用', { requiresWorkerRestart: true });
        }
        await delay(5);
      }
    } finally {
      signal?.removeEventListener('abort', cancel);
      if (terminal) {
        const release = this.native.invoke('maker', 'releaseTask', handle);
        if (!release.busy) this.pending.delete(handle);
      }
      // A BUSY handle stays owned by pending until shutdown drains it. It is
      // never dropped because a timeout or UI cancellation occurred.
    }
  }
  async read(reader, limit = 256 * 1024 * 1024) {
    const chunks = []; let size = 0;
    try {
      for (;;) {
        const value = this.native.invoke('maker', 'read', reader);
        if (!value.length) break;
        size += value.length;
        if (size > limit) throw failure('failed', '资产超过应用读取上限');
        chunks.push(value.buffer.subarray(0, value.length));
      }
      return Buffer.concat(chunks, size);
    } finally { this.native.invoke('maker', 'releaseReader', reader); }
  }
  async shutdown() {
    for (const task of this.pending.values()) this.native.invoke('maker', 'cancelTask', task.handle);
    const until = Date.now() + 10_000;
    while (this.pending.size && Date.now() < until) {
      for (const [id] of this.pending) {
        this.native.invoke('maker', 'pollTask', id);
        if (!this.native.invoke('maker', 'releaseTask', id).busy) this.pending.delete(id);
      }
      if (this.pending.size) await delay(5);
    }
    if (this.pending.size) throw failure('unavailable', '原生任务仍在停止；隔离进程必须结束后才能释放运行库');
  }
}
