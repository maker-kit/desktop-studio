'use strict';
const { app, BrowserWindow, utilityProcess, ipcMain, dialog, protocol, net, session, safeStorage } = require('electron');
const { join, resolve, sep } = require('node:path');
const { pathToFileURL } = require('node:url');
const { mkdtempSync, rmSync } = require('node:fs');
const { readFile, writeFile } = require('node:fs/promises');
const { tmpdir } = require('node:os');
const { validate } = require('./protocol.cjs');
const { confirmClose } = require('./closing.cjs');
const { presentWindow } = require('./presentation.cjs');
const { profileDirectory } = require('./profile.cjs');
if (process.versions.electron !== '37.10.3') throw new Error('此实现仅验证并锁定 Electron 37.10.3，请使用对应运行时');

const resourcesPath = app.isPackaged ? process.resourcesPath : undefined;
const devFlag = flag => !app.isPackaged && process.argv.includes(flag);
const chainCheck = devFlag('--cavo-chain-check');
const renderCheck = devFlag('--cavo-render-check');
const routingCheck = devFlag('--cavo-routing-check');
const demoLaunch = devFlag('--cavo-demo-launch');
const demoPrepare = devFlag('--cavo-demo-prepare');
const realChain = devFlag('--cavo-real-chain');
// FDM print chain in a hidden production page: --cavo-fdm-check uses the labelled sample on a temporary
// profile; --cavo-fdm-chain asks the configured real model on the profile given by CAVO_ELECTRON_PROFILE_DIR.
const fdmCheck = devFlag('--cavo-fdm-check'), fdmChain = devFlag('--cavo-fdm-chain');
// Real-service modes use the configured demo profile and production connections; only the window is hidden.
const realService = demoPrepare || realChain || fdmChain;
const smoke = devFlag('--cavo-smoke') || devFlag('--cavo-ui-check') || chainCheck || routingCheck || renderCheck || fdmCheck;
const requestProbe = chainCheck ? require('../tests/electron-home.cjs').createRequestProbe() : null;
const hidden = smoke || realService;
const temporary = smoke ? mkdtempSync(join(tmpdir(), 'cavo-electron-smoke-')) : null;
app.setName(resourcesPath ? 'Maker' : 'Cavo Electron');
if ((realService || demoLaunch) && !process.env.CAVO_ELECTRON_PROFILE_DIR) throw new Error('真实服务验证必须通过 CAVO_ELECTRON_PROFILE_DIR 指定独立演示 profile');
const configured = app.commandLine.getSwitchValue('user-data-dir') || process.env.CAVO_ELECTRON_PROFILE_DIR;
app.setPath('userData', profileDirectory({ temporary, appData: app.getPath('appData'), configured, name: resourcesPath ? 'Maker Desktop' : undefined }));
const ownsProfile = smoke || app.requestSingleInstanceLock();
if (!ownsProfile) app.quit();
const credentials = require('./credentials.cjs')({ safeStorage, directory: app.getPath('userData') });
protocol.registerSchemesAsPrivileged([{ scheme: 'cavo', privileges: { standard: true, secure: true, supportFetchAPI: true } }]);
let window, host, sequence = 0, initialized, quitting = false, closeChecking = false, shutdownResolve;
const pending = new Map();
const failPending = error => { for (const item of pending.values()) item.reject(error); pending.clear(); };
const errorValue = error => ({ code: error.code || 'failed', message: error.message, details: error.details });
function presentMainWindow(reason) {
  if (quitting || closeChecking) return;
  const state = presentWindow({ app, window, hidden });
  if (state) console.log('CAVO_WINDOW_SHOWN ' + JSON.stringify({ pid: process.pid, reason, ...state }));
}
const request = async (method, params = {}) => {
  if (requestProbe) await requestProbe.beforeRequest(method);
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
            // Hidden checks use only their isolated temporary credential file.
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
      else if (message.type === 'inspectImage') {
        const current = host;
        (async () => {
          try {
            const bytes = Buffer.from(message.bytes);
            if (!window || window.isDestroyed() || window.webContents.getURL() !== 'cavo://desktop/index.html' || bytes.length > 16 * 1024 * 1024) throw new Error('照片检查当前不可用');
            const value = await window.webContents.executeJavaScript(`import('cavo://desktop/image.mjs').then(module => module.inspectImage(${JSON.stringify(bytes.toString('base64'))}))`);
            if (host === current) current.postMessage({ type: 'imageInspected', id: message.id, value });
          } catch (error) { if (host === current) current.postMessage({ type: 'imageInspected', id: message.id, error: errorValue(error) }); }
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
    host.postMessage({ type: 'initialize', storageRoot: app.getPath('userData'), smoke, resourcesPath });
  });
  initialized.catch(() => {});
}
const pickers = {
  'studio.open': { properties: ['openDirectory'] },
  'studio.relocate': { properties: ['openDirectory'], title: '重新定位工程目录' },
  'studio.import': { properties: ['openFile'], filters: [{ name: 'Cavo 工程归档', extensions: ['cavo', 'zip'] }] },
  'artwork.image': { properties: ['openFile'], filters: [{ name: '图片', extensions: ['png', 'jpg', 'jpeg', 'webp'] }] },
  'model.import': { properties: ['openFile'], filters: [{ name: 'GLB / 内嵌 glTF 模型', extensions: ['glb', 'gltf'] }] },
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
      if (realService) throw new Error('真实服务验证禁止打开系统选择器');
      if (smoke) {
        if (!['studio.export', 'studio.import', 'model.import'].includes(method)) throw new Error('隐藏测试禁止打开系统选择器');
        args.hostPath = join(temporary, method === 'model.import' ? 'ui-model.glb' : 'ui-roundtrip.cavo');
      } else {
        const { save, ...options } = pickers[method];
        const selected = save ? await dialog.showSaveDialog(window, options) : await dialog.showOpenDialog(window, options);
        if (selected.canceled) return { ok: true, value: null };
        if (quitting || closeChecking) throw new Error('应用正在确认关闭');
        args.hostPath = save ? selected.filePath : selected.filePaths[0];
      }
    }
    return await request(method, args);
  } catch (error) { return { ok: false, error: errorValue(error) }; }
});
async function createWindow() {
  if (smoke) {
    const { modelFixture } = await import('../tests/helpers/model.mjs');
    await writeFile(join(temporary, 'ui-model.glb'), modelFixture({ appearance: true }));
  }
  const renderer = resolve(__dirname, '../renderer');
  const brand = resourcesPath ? join(resourcesPath, 'assets/brand') : resolve(__dirname, '../../docs/design/ui/assets/home');
  const icons = resourcesPath ? join(resourcesPath, 'assets/icons') : resolve(__dirname, '../../qt/app/shell/assets/icons');
  protocol.handle('cavo', async requested => {
    const url = new URL(requested.url);
    const icon = /^\/icons\/([a-z0-9-]+\.svg)$/.exec(url.pathname);
    const brandAsset = url.pathname === '/brand/loading-v.svg' ? join(brand, 'loading-v.svg') : null;
    const threeRoot = resolve(__dirname, '../node_modules/three');
    const threeAsset = /^\/vendor\/three\/(build\/(?:three\.core|three\.webgpu|three\.tsl)\.js|examples\/jsm\/[a-zA-Z0-9_/-]+\.js)$/.exec(url.pathname);
    const vendor = threeAsset ? resolve(threeRoot, threeAsset[1]) : null;
    const path = vendor || brandAsset || (icon ? join(icons, icon[1]) : resolve(renderer, '.' + decodeURIComponent(url.pathname)));
    if (url.host !== 'desktop' || (vendor && !path.startsWith(threeRoot + sep)) || (!vendor && !icon && !brandAsset && !path.startsWith(renderer + sep))) return new Response('Forbidden', { status: 403 });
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
  window = new BrowserWindow({ width: 1440, height: 900, minWidth: 1144, minHeight: 700, show: !hidden,
    backgroundColor: '#f1f3f6', title: resourcesPath ? 'Maker' : 'Cavo', webPreferences: { preload: join(__dirname, 'preload.cjs'),
      sandbox: true, contextIsolation: true, nodeIntegration: false, webSecurity: true,
      ...(hidden ? { offscreen: true } : {}) } });
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  window.webContents.on('will-navigate', event => event.preventDefault());
  window.webContents.on('will-attach-webview', event => event.preventDefault());
  window.once('ready-to-show', () => presentMainWindow('ready-to-show'));
  window.webContents.on('did-fail-load', (_event, code, description, _url, mainFrame) => {
    if (mainFrame) console.error('CAVO_WINDOW_LOAD_FAILED ' + JSON.stringify({ pid: process.pid, code, description }));
  });
  window.webContents.on('render-process-gone', (_event, details) => console.error('CAVO_RENDERER_EXITED ' + JSON.stringify({ pid: process.pid, ...details })));
  window.on('close', event => { if (!quitting) { event.preventDefault(); void closeApplication(); } });
  window.on('closed', () => { window = null; if (!quitting) void closeApplication(); });
  await window.loadURL('cavo://desktop/index.html');
  if (renderCheck) {
    try {
      await initialized;
      const result = await require('../tests/electron-render.cjs')(window);
      console.log('CAVO_RENDER_CHECK ' + JSON.stringify({ electron: process.versions.electron, gpu: app.getGPUFeatureStatus(), ...result })); app.exitCode = 0;
    } catch (error) { console.error('CAVO_RENDER_CHECK_FAILED ' + error.stack); app.exitCode = 1; }
    app.quit();
  } else if (routingCheck) {
    try {
      await initialized;
      const restartHost = async () => {
        const previous = host, previousPid = previous.pid;
        await new Promise((resolveStopped, reject) => {
          const timeout = setTimeout(() => reject(new Error('隐藏宿主未完成关闭')), 15000);
          shutdownResolve = () => { clearTimeout(timeout); resolveStopped(); };
          previous.postMessage({ type: 'shutdown' });
        });
        shutdownResolve = null;
        await new Promise(resolveExit => { previous.once('exit', resolveExit); previous.kill(); });
        initializeHost(); await initialized;
        await new Promise((resolveLoad, reject) => {
          window.webContents.once('did-finish-load', resolveLoad);
          window.webContents.once('did-fail-load', (_event, code) => reject(new Error(`隐藏重载失败 ${code}`)));
          window.webContents.reload();
        });
        const encrypted = await readFile(join(temporary, 'credentials.enc'));
        if (!encrypted.length || encrypted.includes(Buffer.from('routing-ui-fixture-only'))) throw new Error('测试凭据未加密');
        return { previousPid, pid: host.pid, encryptedFile: true };
      };
      const result = await require('../tests/electron-routing.cjs')(window, restartHost);
      console.log('CAVO_ROUTING_CHECK ' + JSON.stringify({ electron: process.versions.electron, ...result })); app.exitCode = 0;
    } catch (error) { console.error('CAVO_ROUTING_CHECK_FAILED ' + error.stack); app.exitCode = 1; }
    app.quit();
  } else if (chainCheck) {
    try {
      await initialized;
      const home = await require('../tests/electron-home.cjs')(window, requestProbe);
      const flow = await require('../tests/electron-flow.cjs')(window);
      const conversations = await require('../tests/electron-conversations.cjs')(window);
      console.log('CAVO_CHAIN_CHECK ' + JSON.stringify({ electron: process.versions.electron, ...home, ...flow, ...conversations }));
      app.exitCode = 0;
    } catch (error) { console.error('CAVO_CHAIN_CHECK_FAILED ' + error.stack); app.exitCode = 1; }
    app.quit();
  } else if (demoLaunch && !demoPrepare) {
    let relogin = true;
    while (window && !quitting) {
      try {
        await initialized;
        const prepared = await require('./demo.cjs').prepare({
          request, credentials, relogin, log: line => console.log('CAVO_DEMO ' + line),
        });
        console.log('CAVO_DEMO_READY ' + JSON.stringify(prepared));
        break;
      } catch (error) {
        console.error('CAVO_DEMO_PREPARE_FAILED ' + error.stack);
        if (!window || quitting) break;
        const { response } = await dialog.showMessageBox(window, {
          type: 'warning', title: '演示设备未就绪', message: error.message,
          buttons: ['进入编辑器', '重试连接'], defaultId: 0, cancelId: 0,
        });
        if (response !== 1) break;
        relogin = false;
      }
    }
  } else if (demoPrepare || realChain) {
    try {
      await initialized;
      const demo = require('./demo.cjs'), prepared = await demo.prepare({ request, credentials, log: line => console.log('CAVO_DEMO ' + line), relogin: process.argv.includes('--relogin') });
      if (realChain) {
        const result = await require('../tests/electron-real-chain.cjs')(window, request, prepared);
        console.log('CAVO_REAL_CHAIN ' + JSON.stringify({ electron: process.versions.electron, ...result }));
      } else console.log('CAVO_DEMO_READY ' + JSON.stringify(prepared));
      app.exitCode = 0;
    } catch (error) { console.error((realChain ? 'CAVO_REAL_CHAIN_FAILED ' : 'CAVO_DEMO_PREPARE_FAILED ') + error.stack); app.exitCode = 1; }
    app.quit();
  } else if (fdmCheck || fdmChain) {
    try {
      await initialized;
      console.log('CAVO_FDM ' + JSON.stringify({ electron: process.versions.electron, ...await require('../tests/electron-fdm.cjs')(window, { realModel: fdmChain }) }));
      app.exitCode = 0;
    } catch (error) { console.error('CAVO_FDM_FAILED ' + error.stack); app.exitCode = 1; }
    app.quit();
  } else if (smoke) await require('../tests/electron-smoke.cjs')({ window, app, initialized });
}

app.whenReady().then(() => { if (!ownsProfile) return; if (hidden) app.dock?.hide(); return createWindow(); }).catch(error => {
  console.error(error.stack); app.exitCode = 1; app.quit();
});
app.on('activate', () => presentMainWindow('activate'));
app.on('second-instance', () => presentMainWindow('second-instance'));
async function closeApplication() {
  if (quitting || closeChecking) return;
  closeChecking = true;
  try {
    if (!hidden) {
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
