'use strict';
let application, ready, closing = false;
const pending = new Set();
const post = value => process.parentPort.postMessage(value);
const errorValue = error => ({ code: error.code || 'failed', message: error.message || '原生宿主操作失败', details: error.details });
process.parentPort.on('message', ({ data: message }) => {
  if (message.type === 'initialize') {
    ready = (async () => {
      const { NativeRuntime } = await import('../services/native-runtime.mjs');
      const { Application } = await import('../services/application.mjs');
      application = new Application({ native: new NativeRuntime(), storageRoot: message.storageRoot,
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
