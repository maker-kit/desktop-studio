'use strict';
let application, ready, closing = false;
const pending = new Set();
const renders = new Map(); let renderSequence = 0;
const credentials = new Map(); let credentialSequence = 0;
const post = value => process.parentPort.postMessage(value);
const errorValue = error => ({ code: error.code || 'failed', message: error.message || '原生宿主操作失败', details: error.details });
process.parentPort.on('message', ({ data: message }) => {
  if (message.type === 'credentialsResult') {
    const item = credentials.get(message.id); if (item) { credentials.delete(message.id); message.error ? item.reject(Object.assign(new Error(message.error.message), message.error)) : item.resolve(message.value); } return;
  }
  if (message.type === 'inkRendered' || message.type === 'imageInspected') {
    const item = renders.get(message.id);
    if (item) { renders.delete(message.id); message.error ? item.reject(Object.assign(new Error(message.error.message), message.error)) : item.resolve(message.type === 'inkRendered' ? message.data : message.value); }
    return;
  }
  if (message.type === 'initialize') {
    ready = (async () => {
      const { NativeRuntime } = await import('../services/native-runtime.mjs');
      const { Application } = await import('../services/application.mjs');
      const testConnections = message.smoke ? await (await import('../tests/helpers/smoke.mjs')).smokeConnections() : {};
      application = new Application({ native: new NativeRuntime({}, message.resourcesPath), storageRoot: message.storageRoot,
        ...testConnections,
        inspectImage: (bytes, signal) => new Promise((resolve, reject) => {
          const id = ++renderSequence;
          const cleanup = () => { clearTimeout(timeout); signal?.removeEventListener('abort', abort); renders.delete(id); };
          const abort = () => { cleanup(); reject(signal.reason || new Error('照片检查已停止')); };
          const timeout = setTimeout(() => { cleanup(); reject(new Error('照片解码检查超时')); }, 15000);
          renders.set(id, { resolve: value => { cleanup(); resolve(value); }, reject: error => { cleanup(); reject(error); } });
          signal?.addEventListener('abort', abort, { once: true }); if (signal?.aborted) { abort(); return; }
          post({ type: 'inspectImage', id, bytes });
        }),
        secureStore: (operation, key, value) => new Promise((resolve, reject) => {
          const id = ++credentialSequence, timeout = setTimeout(() => { credentials.delete(id); reject(new Error('系统安全凭据操作超时')); }, 60000);
          credentials.set(id, { resolve: value => { clearTimeout(timeout); resolve(value); }, reject: error => { clearTimeout(timeout); reject(error); } });
          post({ type: 'credentials', id, operation, key, value });
        }), renderInk: (source, signal) => new Promise((resolve, reject) => {
        const id = ++renderSequence;
        const cleanup = () => { clearTimeout(timeout); signal?.removeEventListener('abort', abort); renders.delete(id); };
        const abort = () => { cleanup(); reject(signal.reason || new Error('手绘渲染已取消')); };
        const timeout = setTimeout(() => { cleanup(); reject(new Error('手绘渲染超时，草稿仍保留')); }, 30000);
        renders.set(id, { resolve: data => { cleanup(); resolve(data); }, reject: error => { cleanup(); reject(error); } });
        signal?.addEventListener('abort', abort, { once: true }); if (signal?.aborted) { abort(); return; }
        post({ type: 'renderInk', id, source });
      }),
        emit: event => post({ type: 'event', event }) });
      await application.initialize();
      if (message.smoke) testConnections.deviceTransport.session = application.connections.device;
      post({ type: 'ready' });
    })().catch(error => { post({ type: 'fatal', error: errorValue(error) }); throw error; });
    ready.catch(() => {}); return;
  }
  if (message.type === 'shutdown') {
    closing = true;
    (async () => {
      try { await ready; application.operation?.abort(new Error('应用正在关闭')); application.agent.stop();
        application.connections.stop();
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
