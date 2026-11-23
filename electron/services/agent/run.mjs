import { createHash } from 'node:crypto';
import { fault } from './configuration.mjs';

const failureCodes = new Set(['invalid_arguments', 'conflict', 'permission_denied', 'cancelled', 'timeout', 'unavailable', 'failed']);
export function toolFailure(error) {
  let code = error?.code || 'failed';
  if (!failureCodes.has(code)) {
    if (/conflict|revision|stale/.test(code)) code = 'conflict';
    else if (/cancel/.test(code)) code = 'cancelled';
    else if (/timeout|deadline/.test(code)) code = 'timeout';
    else if (/invalid|argument|not_found/.test(code)) code = 'invalid_arguments';
    else if (/unavailable|unsupported|not_configured/.test(code)) code = 'unavailable';
    else code = 'failed';
  }
  return { ok: false, error: { code, message: error?.message || '工具执行失败', retryable: false,
    ...(error?.details ? { details: error.details } : {}) } };
}

export class NativeRun {
  constructor({ native, engine, run, workspace, scope, emit, signal, operations, timeoutMs = 300000 }) {
    Object.assign(this, { native, engine, run, workspace, scope, emit, signal, operations });
    this.pending = new Map();
    this.terminal = null;
    this.closed = false;
    this.settling = false;
    this.cancelled = false;
    this.controller = new AbortController();
    this.promise = new Promise((resolve, reject) => { this.resolve = resolve; this.reject = reject; });
    this.onAbort = () => this.cancel(signal.reason || fault('cancelled', '已停止'));
    signal.addEventListener('abort', this.onAbort, { once: true });
    this.deadline = setTimeout(() => this.cancel(fault('timeout', '本轮执行超时，正在停止并核对结果')), timeoutMs);
    this.timer = setInterval(() => this.poll(), 20);
    if (signal.aborted) this.onAbort();
    this.poll();
  }

  call(method, handle, request = {}, extra = '') {
    return this.native.invoke('core', method, handle, request, Buffer.alloc(0), extra);
  }

  cancel(reason) {
    if (this.cancelled || this.settling) return;
    this.cancelled = true;
    this.cancelReason = reason;
    this.controller.abort(reason);
    this.emit({ type: 'status', state: 'stopping', message: '正在停止，保留已完成的修改' });
    try { this.call('cancel', this.run); } catch (error) { this.emit({ type: 'diagnostic', stage: 'cancel', message: error.message }); }
  }

  poll() {
    if (this.settling) return;
    try {
      for (let count = 0; count < 64; count++) {
        const next = this.call('pollHost', this.engine);
        if (next.code === 2 || !next.value) break;
        if (next.code !== 1) throw fault('failed', 'AI 工具通道返回了无效状态');
        const message = next.value;
        if (!message.request_id || !['call', 'cancel'].includes(message.type)) throw fault('failed', 'AI 工具请求缺少正式标识');
        if (message.type === 'cancel') this.pending.get(message.request_id)?.controller.abort(fault('cancelled', '工具请求已取消'));
        else this.dispatch(message);
      }
      for (let count = 0; count < 64; count++) {
        const next = this.call('poll', this.run);
        if (next.code === 2) break;
        if (next.code === 3) {
          this.closed = true;
          if (!this.terminal) this.terminal = { type: 'error', reason: 'interrupted', message: 'AI 执行流意外关闭，已保留工程与会话' };
          break;
        }
        if (next.code !== 1 || !next.value?.event?.type) throw fault('failed', 'AI 返回了无效的事件格式');
        const event = next.value.event;
        if (event.type === 'done' || event.type === 'error') {
          this.terminal = event;
          this.emit({ type: 'phase', state: 'settling', message: '正在核对执行结果', run_id: next.value.run_id }); break;
        }
        this.emit({ ...event, run_id: next.value.run_id, event });
      }
      if (this.terminal) void this.finish();
    } catch (error) {
      if (!this.cancelled) this.cancel(error);
      // A malformed event or a transient polling error does not prove that
      // the native run ended. Cancel and retain ownership until Core confirms.
      if (!this.pollFault) {
        this.pollFault = error;
        this.emit({ type: 'diagnostic', stage: 'poll', message: error.message });
      }
      try {
        const result = this.call('status', this.engine);
        const status = Number(result.code ?? result.value?.status ?? result.value);
        if ([2, 3, 4, 5].includes(status)) {
          this.terminal = { type: 'error', reason: error.code || 'failed', message: error.message };
          void this.finish();
        }
      } catch { /* Keep the native handle owned until its worker can drain. */ }
    }
  }

  dispatch(message) {
    const { request_id: id, operation_id: operation, tool, arguments: args = {} } = message;
    if (this.pending.has(id)) return;
    const controller = new AbortController();
    const abort = () => controller.abort(this.controller.signal.reason);
    this.controller.signal.addEventListener('abort', abort, { once: true });
    if (this.controller.signal.aborted || this.cancelled || this.terminal) controller.abort(this.cancelReason || fault('cancelled', '本轮已结束'));
    const timeout = setTimeout(() => controller.abort(fault('timeout', '工具执行超时')), 60000);
    const signature = createHash('sha256').update(JSON.stringify({ tool, args, project: this.scope.id, epoch: this.scope.epoch })).digest('hex');
    const entry = { controller, promise: null };
    this.pending.set(id, entry);
    entry.promise = (async () => {
      let response;
      try {
        controller.signal.throwIfAborted();
        if (operation && this.operations.has(operation)) {
          const cached = this.operations.get(operation);
          if (cached.signature !== signature) throw fault('conflict', '同一操作标识的内容发生变化，未重放修改');
          response = cached.response;
        } else {
          this.emit({ type: 'status', state: 'executing', tool, requestId: id, message: '正在执行工程操作' });
          const content = await this.workspace.executeTool(tool, args, this.scope, controller.signal);
          // A tool may commit before cancellation arrives. Its confirmed fact
          // remains visible even when Core can no longer accept the reply.
          response = { ok: true, content, summary: '已执行', metadata: { operation_id: operation || null } };
          if (Number.isSafeInteger(content?.confirmedRevision)) this.scope.revision = content.confirmedRevision;
          if (operation) {
            this.operations.set(operation, { signature, response });
            if (this.operations.size > 256) this.operations.delete(this.operations.keys().next().value);
          }
        }
      } catch (error) {
        const fact = error.details?.execution;
        if (fact?.projectId === this.scope.id && fact.epoch === this.scope.epoch && Number.isSafeInteger(fact.confirmedRevision)) {
          this.scope.revision = fact.confirmedRevision;
          this.emit({ type: 'execution_fact', tool, requestId: id, ...fact,
            message: fact.partialMutation ? '操作未全部完成，已保留 SDK 确认的工程版本' : '操作未修改工程' });
        }
        response = toolFailure(error);
      }
      this.emit({ type: 'tool_result', tool, requestId: id, operationId: operation, result: response });
      try { this.call('complete', this.engine, response, id); }
      catch (error) {
        // Core rejects late/duplicate/cancelled replies. Never re-execute the
        // domain mutation to manufacture another completion.
        this.emit({ type: 'diagnostic', stage: 'host_completion', requestId: id, message: error.message });
      } finally {
        clearTimeout(timeout);
        this.controller.signal.removeEventListener('abort', abort);
        this.pending.delete(id);
      }
    })();
  }

  async finish() {
    if (this.settling) return;
    this.settling = true;
    clearInterval(this.timer);
    clearTimeout(this.deadline);
    this.signal.removeEventListener('abort', this.onAbort);
    this.controller.abort(this.cancelReason || fault('cancelled', '模型回合已结束'));
    await Promise.allSettled([...this.pending.values()].map(entry => entry.promise));
    try { this.call('releaseRun', this.run); }
    catch (error) { this.reject(error); return; }
    if (this.cancelled) {
      const reason = this.cancelReason || fault('cancelled', '已停止');
      this.emit({ type: reason.code === 'timeout' ? 'error' : 'stopped', reason: reason.code, message: reason.message });
      this.resolve({ state: reason.code === 'timeout' ? 'timeout' : 'stopped', event: this.terminal });
    } else if (this.terminal?.type === 'error') {
      this.emit(this.terminal);
      this.resolve({ state: 'failed', event: this.terminal });
    } else { this.emit({ ...this.terminal, type: 'done', confirmedRevision: this.scope.revision }); this.resolve({ state: 'done', event: this.terminal }); }
  }
}
