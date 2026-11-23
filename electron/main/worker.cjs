'use strict';
let application, ready, closing = false;
const pending = new Set();
const renders = new Map(); let renderSequence = 0;
const post = value => process.parentPort.postMessage(value);
const errorValue = error => ({ code: error.code || 'failed', message: error.message || '原生宿主操作失败', details: error.details });
process.parentPort.on('message', ({ data: message }) => {
  if (message.type === 'inkRendered') {
    const item = renders.get(message.id);
    if (item) { renders.delete(message.id); message.error ? item.reject(Object.assign(new Error(message.error.message), message.error)) : item.resolve(message.data); }
    return;
  }
  if (message.type === 'initialize') {
    ready = (async () => {
      const { NativeRuntime } = await import('../services/native-runtime.mjs');
      const { Application } = await import('../services/application.mjs');
      application = new Application({ native: new NativeRuntime(), storageRoot: message.storageRoot, renderInk: (source, signal) => new Promise((resolve, reject) => {
        const id = ++renderSequence;
        const cleanup = () => { clearTimeout(timeout); signal?.removeEventListener('abort', abort); renders.delete(id); };
        const abort = () => { cleanup(); reject(signal.reason || new Error('手绘渲染已取消')); };
        const timeout = setTimeout(() => { cleanup(); reject(new Error('手绘渲染超时，草稿仍保留')); }, 30000);
        renders.set(id, { resolve: data => { cleanup(); resolve(data); }, reject: error => { cleanup(); reject(error); } });
        signal?.addEventListener('abort', abort, { once: true }); if (signal?.aborted) { abort(); return; }
        post({ type: 'renderInk', id, source });
      }),
        emit: event => post({ type: 'event', event }) });
      await application.initialize(); post({ type: 'ready' });
    })().catch(error => { post({ type: 'fatal', error: errorValue(error) }); throw error; });
    ready.catch(() => {}); return;
  }
  if (message.type === 'shutdown') {
    closing = true;
    (async () => {
      try { await ready; application.operation?.abort(new Error('应用正在关闭')); application.agent.stop();
        await Promise.allSettled([...pending]); await application.shutdown(); post({ type: 'stopped' }); }
      catch (error) { post({ type: 'fatal', error: errorValue(error) }); }
    })(); return;
  }
  if (message.type !== 'request') return;
  const promise = (async () => {
    try {
      await ready;
      if (closing) throw new Error('应用正在关闭');
      const value = await application.request(message.method, message.params);
      post({ type: 'response', id: message.id, response: { ok: true, value } });
    } catch (error) { post({ type: 'response', id: message.id, response: { ok: false, error: errorValue(error) } }); }
  })();
  pending.add(promise); promise.finally(() => pending.delete(promise));
});
