'use strict';
const { app, BrowserWindow, utilityProcess, ipcMain, dialog, protocol, net, session, safeStorage } = require('electron');
const { join, resolve, sep } = require('node:path');
const { pathToFileURL } = require('node:url');
const { mkdtempSync, rmSync } = require('node:fs');
const { readFile } = require('node:fs/promises');
const { tmpdir } = require('node:os');
const { validate } = require('./protocol.cjs');
const { confirmClose } = require('./closing.cjs');
if (process.versions.electron !== '37.10.3') throw new Error('此实现仅验证并锁定 Electron 37.10.3，请使用对应运行时');

const smoke = process.argv.includes('--cavo-smoke');
const temporary = smoke ? mkdtempSync(join(tmpdir(), 'cavo-electron-smoke-')) : null;
app.setName('Cavo Electron');
app.setPath('userData', temporary || join(app.getPath('appData'), 'CavoElectron'));
const credentials = require('./credentials.cjs')({ safeStorage, directory: app.getPath('userData') });
protocol.registerSchemesAsPrivileged([{ scheme: 'cavo', privileges: { standard: true, secure: true, supportFetchAPI: true } }]);
let window, host, sequence = 0, initialized, quitting = false, closeChecking = false, shutdownResolve;
const pending = new Map();
const failPending = error => { for (const item of pending.values()) item.reject(error); pending.clear(); };
const errorValue = error => ({ code: error.code || 'failed', message: error.message, details: error.details });
const request = async (method, params = {}) => {
  await initialized;
  if (!host || quitting) throw new Error('原生宿主不可用');
  const id = ++sequence;
  return new Promise((resolve, reject) => { pending.set(id, { resolve, reject }); host.postMessage({ type: 'request', id, method, params }); });
};
function initializeHost() {
  initialized = new Promise((resolveReady, rejectReady) => {
    host = utilityProcess.fork(join(__dirname, 'worker.cjs'), [], { serviceName: 'Cavo Native Host', stdio: 'pipe' });
    host.on('message', message => {
      if (message.type === 'ready') resolveReady();
      else if (message.type === 'credentials') {
        const current = host;
        (async () => {
          try {
            if (smoke) throw new Error('隐藏检查不访问系统凭据');
            const value = await credentials(message.operation, message.key, message.value);
            if (host === current) current.postMessage({ type: 'credentialsResult', id: message.id, value });
          } catch { if (host === current) current.postMessage({ type: 'credentialsResult', id: message.id, error: { code: 'unavailable', message: '系统安全凭据不可用，请检查系统授权，或明确选择仅本次会话' } }); }
        })();
      }
      else if (message.type === 'renderInk') {
        const current = host;
        (async () => {
          try {
            if (!window || window.isDestroyed() || window.webContents.getURL() !== 'cavo://desktop/index.html') throw new Error('手绘画布当前不可用');
            const source = JSON.stringify(JSON.stringify(message.source));
            const data = await window.webContents.executeJavaScript(`import('cavo://desktop/ink.mjs').then(module => module.renderInkSource(JSON.parse(${source})))`);
            current.postMessage({ type: 'inkRendered', id: message.id, data: Buffer.from(data) });
          } catch (error) { if (host === current) current.postMessage({ type: 'inkRendered', id: message.id, error: errorValue(error) }); }
        })();
      }
      else if (message.type === 'fatal') { const error = Object.assign(new Error(message.error.message), message.error); rejectReady(error); failPending(error); }
      else if (message.type === 'event') { if (window && !window.isDestroyed()) window.webContents.send('cavo:event', message.event); }
      else if (message.type === 'stopped') shutdownResolve?.();
      else if (message.type === 'response') {
        const item = pending.get(message.id); if (item) { pending.delete(message.id); item.resolve(message.response); }
      }
    });
    host.on('exit', code => { const error = Object.assign(new Error(`原生宿主已退出（${code}），请重新打开应用`), { code: 'unavailable' });
      rejectReady(error); failPending(error); host = null; shutdownResolve?.();
      if (window && !window.isDestroyed()) window.webContents.send('cavo:event', { type: 'host_error', payload: errorValue(error) });
    });
    host.postMessage({ type: 'initialize', storageRoot: app.getPath('userData') });
  });
  initialized.catch(() => {});
}
const pickers = {
  'studio.open': { properties: ['openDirectory'] },
  'studio.import': { properties: ['openFile'], filters: [{ name: 'Cavo 工程归档', extensions: ['cavo', 'zip'] }] },
  'artwork.image': { properties: ['openFile'], filters: [{ name: '图片', extensions: ['png', 'jpg', 'jpeg', 'webp'] }] },
  'model.import': { properties: ['openFile'], filters: [{ name: 'GLB 模型', extensions: ['glb'] }] },
  'studio.cover': { properties: ['openFile'], filters: [{ name: 'PNG 作品封面', extensions: ['png'] }] },
  'studio.export': { save: true, defaultPath: '作品.cavo', filters: [{ name: 'Cavo 工程归档', extensions: ['cavo'] }] },
  'cam.export': { save: true, defaultPath: '加工预览.json', filters: [{ name: 'SDK 加工计划', extensions: ['json'] }] }
};
ipcMain.handle('cavo:request', async (event, payload) => {
  try {
    if (!window || event.sender !== window.webContents || event.senderFrame !== window.webContents.mainFrame
      || event.senderFrame.url !== 'cavo://desktop/index.html') throw Object.assign(new Error('请求来源无效'), { code: 'permission_denied' });
    if (quitting || closeChecking) throw new Error('应用正在确认关闭');
    const { method, params } = payload || {}; validate(method, params);
    // Paths only originate from native pickers. A renderer cannot supply paths,
    // native method names, process options, or filesystem capabilities.
    const args = { ...params }; delete args.hostPath;
    if (pickers[method]) {
      if (smoke) throw new Error('隐藏测试禁止打开系统选择器');
      const { save, ...options } = pickers[method];
      const selected = save ? await dialog.showSaveDialog(window, options) : await dialog.showOpenDialog(window, options);
      if (selected.canceled) return { ok: true, value: null };
      if (quitting || closeChecking) throw new Error('应用正在确认关闭');
      args.hostPath = save ? selected.filePath : selected.filePaths[0];
    }
    return await request(method, args);
  } catch (error) { return { ok: false, error: errorValue(error) }; }
});
async function createWindow() {
  const renderer = resolve(__dirname, '../renderer');
  protocol.handle('cavo', async requested => {
    const url = new URL(requested.url);
    const icon = /^\/icons\/([a-z0-9-]+\.svg)$/.exec(url.pathname);
    const path = icon ? resolve(__dirname, '../../qt/app/shell/assets/icons', icon[1]) : resolve(renderer, '.' + decodeURIComponent(url.pathname));
    if (url.host !== 'desktop' || (!icon && !path.startsWith(renderer + sep))) return new Response('Forbidden', { status: 403 });
    try {
      const type = path.endsWith('.html') ? 'text/html' : path.endsWith('.css') ? 'text/css' : path.endsWith('.svg') ? 'image/svg+xml' : 'text/javascript';
      return new Response(await readFile(path), { headers: { 'Content-Type': type, 'X-Content-Type-Options': 'nosniff' } });
    } catch { return new Response('Not found', { status: 404 }); }
  });
  session.defaultSession.setPermissionRequestHandler((_contents, _permission, callback) => callback(false));
  session.defaultSession.setPermissionCheckHandler(() => false);
  session.defaultSession.webRequest.onBeforeRequest((details, callback) => {
    const url = new URL(details.url);
    callback({ cancel: !['cavo:', 'blob:', 'data:', 'devtools:'].includes(url.protocol) });
  });
  initializeHost();
  window = new BrowserWindow({ width: 1440, height: 900, minWidth: 1140, minHeight: 700, show: !smoke,
    backgroundColor: '#f1f3f6', title: 'Cavo', webPreferences: { preload: join(__dirname, 'preload.cjs'),
      sandbox: true, contextIsolation: true, nodeIntegration: false, webSecurity: true,
      ...(smoke ? { offscreen: true } : {}) } });
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  window.webContents.on('will-navigate', event => event.preventDefault());
  window.webContents.on('will-attach-webview', event => event.preventDefault());
  window.on('close', event => { if (!quitting) { event.preventDefault(); void closeApplication(); } });
  window.on('closed', () => { window = null; if (!quitting) void closeApplication(); });
  await window.loadURL('cavo://desktop/index.html');
  if (smoke) await smokeCheck();
}
async function smokeCheck() {
  try {
    await initialized;
    const result = await window.webContents.executeJavaScript(`(async () => {
      if (typeof require !== 'undefined' || typeof process !== 'undefined') throw new Error('renderer Node access');
      const until = Date.now() + 10000;
      while (!document.querySelector('h1') && Date.now() < until) await new Promise(resolve => setTimeout(resolve, 20));
      if (!window.cavo || document.querySelectorAll('h1').length !== 1) throw new Error('renderer not mounted: ' + document.body.textContent.slice(0, 1000));
      const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
      const boot = await call('app.bootstrap');
      const workspace = await call('studio.new');
      const stamp = { workspaceId: workspace.id, epoch: workspace.epoch, expectedRevision: workspace.revision };
      await call('artwork.addPath', { ...stamp, pathD: 'M10 10 L80 10 L80 40 L10 40 Z' });
      const edited = (await call('app.bootstrap')).workspace;
      if (!edited.scene.objects.some(o => o.d === 'M10 10 L80 10 L80 40 L10 40 Z')) throw new Error('native edit missing');
      await call('studio.save', { workspaceId: edited.id, epoch: edited.epoch, expectedRevision: edited.revision });
      const forbidden = await call('native.exec', {}).then(() => false, e => e.code === 'permission_denied');
      if (!forbidden) throw new Error('IPC allowlist bypass');
      const ink = { workspaceId: edited.id, epoch: edited.epoch, expectedRevision: edited.revision,
        boundsMm: [0,0,40,25], dpi: 254, strokes: [{ widthMm: 2, eraser: false, rgba16: [12000,18000,22000,65535], points: [[5,5,1],[25,15,.5]] }] };
      const drawing = await call('artwork.ink', ink);
      let current = (await call('app.bootstrap')).workspace;
      const source = await call('artwork.inkSource', { workspaceId: current.id, epoch: current.epoch, expectedRevision: current.revision, id: drawing.sceneObjectId });
      if (source.source.strokes.length !== 1) throw new Error('editable ink source missing');
      const originalObject = current.scene.objects.find(o => o.id === drawing.sceneObjectId);
      await call('artwork.ink', { ...ink, expectedRevision: current.revision, id: drawing.sceneObjectId,
        expectedSourceAssetHash: source.expectedSourceAssetHash, strokes: [...ink.strokes, { ...ink.strokes[0], eraser: true }] });
      current = (await call('app.bootstrap')).workspace;
      const replaced = current.scene.objects.find(o => o.id === drawing.sceneObjectId);
      if (JSON.stringify(replaced.transform) !== JSON.stringify(originalObject.transform)) throw new Error('ink placement changed');
      await call('studio.undo', { workspaceId: current.id, epoch: current.epoch, expectedRevision: current.revision });
      current = (await call('app.bootstrap')).workspace;
      const restored = current.scene.objects.find(o => o.id === drawing.sceneObjectId);
      if (restored.assetHash !== originalObject.assetHash) throw new Error('ink undo failed');
      const card = [...document.querySelectorAll('.work-card')].find(node => node.textContent.includes('活动盖收纳盒'));
      if (!card) throw new Error('example entry missing'); card.click();
      const loadedUntil = Date.now() + 5000;
      let viewport;
      while (!(viewport = document.querySelector('canvas[aria-label="三维画布"]')) && Date.now() < loadedUntil) await new Promise(resolve => setTimeout(resolve, 20));
      while (viewport?.hidden && Date.now() < loadedUntil) await new Promise(resolve => setTimeout(resolve, 20));
      if (!viewport) throw new Error('example workspace did not mount');
      const gl = viewport.getContext('webgl2');
      if (viewport.hidden || !gl || gl.getError() !== gl.NO_ERROR) throw new Error('WebGL2 viewport failed');
      const box = (await call('app.bootstrap')).workspace;
      const paths = await call('cam.generate', { workspaceId: box.id, epoch: box.epoch, expectedRevision: box.revision, target: 'layout' });
      [...document.querySelectorAll('.inspector-tab')].find(b => b.textContent === '加工').click();
      const readyUntil = Date.now() + 5000;
      while (document.querySelector('[data-cam-view]')?.disabled && Date.now() < readyUntil) await new Promise(resolve => setTimeout(resolve, 20));
      document.querySelector('[data-cam-view]').click();
      const plane = document.querySelector('canvas[aria-label="二维画布"]'), pathUntil = Date.now() + 5000;
      while ((plane.hidden || plane.dataset.camPreview !== paths.id) && Date.now() < pathUntil) await new Promise(resolve => setTimeout(resolve, 20));
      if (plane.hidden || plane.dataset.camPreview !== paths.id) throw new Error('SDK toolpaths did not reach Canvas2D: ' + JSON.stringify({ hidden: plane.hidden, preview: plane.dataset.camPreview, errors: document.querySelector('#notifications').textContent }));
      const fraction = document.querySelector('input[aria-label="软件刀路查看比例"]');
      fraction.value = .35; fraction.dispatchEvent(new Event('input'));
      await new Promise(resolve => setTimeout(resolve, 30));
      if (fraction !== document.querySelector('input[aria-label="软件刀路查看比例"]') || plane.dataset.camFraction !== '0.35') throw new Error('toolpath view reset controls');
      const glass = await call('studio.openExample', { id: 'glass-engraving' });
      const points = await call('cam.generate', { workspaceId: glass.id, epoch: glass.epoch, expectedRevision: glass.revision, target: 'glass' });
      const previewUntil = Date.now() + 5000;
      while (viewport.dataset.pointPreview !== points.id && Date.now() < previewUntil) await new Promise(resolve => setTimeout(resolve, 20));
      if (viewport.dataset.pointPreview !== points.id || gl.getError() !== gl.NO_ERROR) throw new Error('SDK point stream did not reach WebGL2');
      await call('studio.new');
      const scoped = async (method, args = {}) => { const current = (await call('app.bootstrap')).workspace; return call(method, { workspaceId: current.id, epoch: current.epoch, expectedRevision: current.revision, ...args }); };
      const first = await scoped('artwork.addPath', { pathD: 'M0 0 L10 0 L10 5 L0 5 Z', transform: [1,0,0,1,20,20] });
      const second = await scoped('artwork.addPath', { pathD: 'M0 0 L10 0 L10 5 L0 5 Z', transform: [1,0,0,1,50,40] });
      await call('studio.select', { objectIds: [first.sceneObjectId, second.sceneObjectId] });
      const selectedUntil = Date.now() + 5000;
      [...document.querySelectorAll('.inspector-tab')].find(b => b.textContent === '编辑').click();
      while (!document.querySelector('.panel-content h3')?.textContent.includes('2 个对象') && Date.now() < selectedUntil) await new Promise(resolve => setTimeout(resolve, 20));
      const alignButton = [...document.querySelectorAll('.panel-content button')].find(b => b.textContent === '应用排版');
      if (!alignButton) throw new Error('multiselection inspector not mounted'); alignButton.click();
      let aligned;
      do { await new Promise(resolve => setTimeout(resolve, 20)); aligned = (await call('app.bootstrap')).workspace; }
      while (aligned.scene.objects.some(o => o.transform[4] !== 20) && Date.now() < selectedUntil);
      if (aligned.scene.objects.some(o => o.transform[4] !== 20)) throw new Error('browser alignment did not commit SDK transforms');
      await scoped('studio.undo');
      if ((await call('app.bootstrap')).workspace.scene.objects.find(o => o.id === second.sceneObjectId).transform[4] !== 50) throw new Error('batch alignment undo missing');
      return { sandbox: true, bridge: true, examples: boot.examples.length, revision: edited.revision, nativeEditSaved: true,
        ipcAllowlist: true, editableInk: true, inkUpdateUndo: true, webgl2Context: true, sdkToolpaths: true, sdkPointPreview: points.plan.pointCount, sdkBatchAlignment: true };
    })()`);
    console.log('CAVO_SMOKE ' + JSON.stringify({ electron: process.versions.electron, ...result }));
    app.exitCode = 0; app.quit();
  } catch (error) { console.error('CAVO_SMOKE_FAILED ' + error.stack); app.exitCode = 1; app.quit(); }
}
app.whenReady().then(() => { if (smoke) app.dock?.hide(); return createWindow(); }).catch(error => {
  console.error(error.stack); app.exitCode = 1; app.quit();
});
async function closeApplication() {
  if (quitting || closeChecking) return;
  closeChecking = true;
  try {
    if (!smoke) {
      const choose = async options => (await dialog.showMessageBox(window || undefined, options)).response;
      const report = (message, detail) => choose({ type: 'warning', title: 'Cavo', message, detail, buttons: ['返回工程'], defaultId: 0, cancelId: 0 });
      const allowed = host ? await confirmClose({ request, choose, report }) : await choose({ type: 'warning', title: 'Cavo',
        message: '原生宿主已退出', detail: '内存中的未保存修改无法从当前进程读取。已保存的工程文件仍保留。', buttons: ['返回', '关闭应用'], defaultId: 0, cancelId: 0 }) === 1;
      if (!allowed) return;
    }
    quitting = true;
    if (host) {
      await new Promise(resolveStopped => {
        const timeout = setTimeout(() => { host?.kill(); resolveStopped(); }, 15000);
        shutdownResolve = () => { clearTimeout(timeout); resolveStopped(); };
        host.postMessage({ type: 'shutdown' });
      });
      host?.kill();
    }
    failPending(new Error('应用已关闭'));
    if (temporary) rmSync(temporary, { recursive: true, force: true });
    app.exit(app.exitCode || 0);
  } catch (error) { console.error(error.message); if (quitting) { host?.kill(); app.exit(1); } }
  finally { closeChecking = false; }
}
app.on('before-quit', event => { if (!quitting) { event.preventDefault(); void closeApplication(); } });
app.on('window-all-closed', () => { void closeApplication(); });
