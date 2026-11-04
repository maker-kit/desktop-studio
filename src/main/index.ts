import { app, BrowserWindow, dialog, ipcMain, Menu, type MenuItemConstructorOptions } from 'electron';
import fs from 'node:fs/promises';
import path from 'node:path';
import { addRecent, listRecent, removeRecent } from './recent';
import { FakeIotClient } from './iot/FakeIotClient';
import { HttpCloudFiles } from './iot/CloudFiles';
import { FakeCloudFiles } from './iot/fakeCloud';
import { IotService } from './iot/IotService';
import { electronSecrets } from './iot/electronSecrets';
import { registerIotIpc } from './iot/ipc';
import { NativeIotClient } from './iot/nativeIotClient';
import { IotSettingsStore } from './iot/settings';

const isDev = Boolean(process.env.ELECTRON_RENDERER_URL);
const e2eUserData = process.env.CAVO_E2E_USER_DATA;
const e2eOutputDir = process.env.CAVO_E2E_OUTPUT;
const isE2E = process.env.CAVO_E2E === '1';

if (e2eUserData) app.setPath('userData', e2eUserData);

const DEFAULT_MENU_LABELS = {
  app: 'Cavo',
  about: 'About Cavo',
  services: 'Services',
  hide: 'Hide Cavo',
  hideOthers: 'Hide Others',
  showAll: 'Show All',
  quit: 'Quit Cavo',
  edit: 'Edit',
  undo: 'Undo',
  redo: 'Redo',
  cut: 'Cut',
  copy: 'Copy',
  paste: 'Paste',
  selectAll: 'Select All',
  view: 'View',
  reload: 'Reload',
  devTools: 'Toggle Developer Tools',
  resetZoom: 'Actual Size',
  zoomIn: 'Zoom In',
  zoomOut: 'Zoom Out',
  fullscreen: 'Toggle Full Screen',
  window: 'Window',
  minimize: 'Minimize',
  zoom: 'Zoom',
  close: 'Close Window',
  front: 'Bring All to Front',
  help: 'Help',
};

type MenuLabels = typeof DEFAULT_MENU_LABELS;

let menuLabels: MenuLabels = { ...DEFAULT_MENU_LABELS };

function buildMenu(): void {
  const label = menuLabels;
  const template: MenuItemConstructorOptions[] = [];

  if (process.platform === 'darwin') {
    template.push({
      label: label.app,
      submenu: [
        { role: 'about', label: label.about },
        { type: 'separator' },
        { role: 'services', label: label.services },
        { type: 'separator' },
        { role: 'hide', label: label.hide },
        { role: 'hideOthers', label: label.hideOthers },
        { role: 'unhide', label: label.showAll },
        { type: 'separator' },
        { role: 'quit', label: label.quit },
      ],
    });
  }

  template.push(
    {
      label: label.edit,
      submenu: [
        { role: 'undo', label: label.undo },
        { role: 'redo', label: label.redo },
        { type: 'separator' },
        { role: 'cut', label: label.cut },
        { role: 'copy', label: label.copy },
        { role: 'paste', label: label.paste },
        { role: 'selectAll', label: label.selectAll },
      ],
    },
    {
      label: label.view,
      submenu: [
        { role: 'reload', label: label.reload },
        { role: 'toggleDevTools', label: label.devTools },
        { type: 'separator' },
        { role: 'resetZoom', label: label.resetZoom },
        { role: 'zoomIn', label: label.zoomIn },
        { role: 'zoomOut', label: label.zoomOut },
        { type: 'separator' },
        { role: 'togglefullscreen', label: label.fullscreen },
      ],
    },
    {
      label: label.window,
      submenu: [
        { role: 'minimize', label: label.minimize },
        { role: 'zoom', label: label.zoom },
        { role: 'close', label: label.close },
        { type: 'separator' },
        { role: 'front', label: label.front },
      ],
    },
  );

  if (process.platform !== 'darwin') {
    template.push({ label: label.help, submenu: [{ role: 'about', label: label.about }] });
  }

  Menu.setApplicationMenu(Menu.buildFromTemplate(template));
}

ipcMain.on('cavo:menu-labels', (_event, labels: Partial<MenuLabels>) => {
  if (!labels || typeof labels !== 'object') return;
  menuLabels = { ...DEFAULT_MENU_LABELS, ...labels };
  buildMenu();
});

interface CloseLabels {
  message: string;
  detail: string;
  save: string;
  discard: string;
  cancel: string;
}

// C3：renderer 推送脏标记与本地化文案；关窗时有未保存改动则询问。E2E 不弹（无法驱动原生对话框）。
let dirty = false;
let closeLabels: CloseLabels = {
  message: 'Save changes before closing?',
  detail: 'Your changes will be lost if you do not save them.',
  save: 'Save',
  discard: "Don't Save",
  cancel: 'Cancel',
};
const forceClose = new WeakSet<BrowserWindow>();

ipcMain.on('cavo:dirty', (_event, value: boolean, labels?: Partial<CloseLabels>) => {
  dirty = Boolean(value);
  if (labels && typeof labels === 'object') closeLabels = { ...closeLabels, ...labels };
});

ipcMain.on('cavo:close-now', (event) => {
  const win = BrowserWindow.fromWebContents(event.sender);
  if (!win) return;
  forceClose.add(win);
  win.close();
});

function guardClose(win: BrowserWindow): void {
  win.on('close', (event) => {
    if (isE2E || !dirty || forceClose.has(win)) return;
    event.preventDefault();
    void dialog
      .showMessageBox(win, {
        type: 'warning',
        buttons: [closeLabels.save, closeLabels.discard, closeLabels.cancel],
        defaultId: 0,
        cancelId: 2,
        message: closeLabels.message,
        detail: closeLabels.detail,
      })
      .then(({ response }) => {
        if (response === 0) win.webContents.send('cavo:save-before-close');
        else if (response === 1) {
          forceClose.add(win);
          win.close();
        }
      });
  });
}

function recentFile(): string {
  return path.join(app.getPath('userData'), 'recent.json');
}

ipcMain.handle('cavo:recent-list', () => listRecent(recentFile()));
ipcMain.handle('cavo:recent-add', (_event, filePath: string) => addRecent(recentFile(), filePath));
ipcMain.handle('cavo:recent-remove', (_event, filePath: string) => removeRecent(recentFile(), filePath));

function createWindow(): void {
  const win = new BrowserWindow({
    width: 1440,
    height: 920,
    minWidth: 1080,
    minHeight: 680,
    backgroundColor: '#0b0d10',
    title: 'Cavo',
    titleBarStyle: 'hiddenInset',
    trafficLightPosition: { x: 16, y: 16 },
    // E2E 在后台跑：不显示窗口、不抢焦点；关掉后台节流，隐藏窗口里画布照常渲染。
    show: !isE2E,
    webPreferences: {
      preload: path.join(__dirname, '../preload/index.mjs'),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: false,
      backgroundThrottling: !isE2E,
    },
  });

  guardClose(win);
  if (isDev && process.env.ELECTRON_RENDERER_URL) {
    void win.loadURL(process.env.ELECTRON_RENDERER_URL);
  } else {
    void win.loadFile(path.join(__dirname, '../renderer/index.html'));
  }
}

ipcMain.handle('cavo:open-file', async (_event, filters?: Array<{ name: string; extensions: string[] }>) => {
  const result = await dialog.showOpenDialog({
    properties: ['openFile'],
    filters: filters ?? [
      { name: 'Design files', extensions: ['svg', 'dxf', 'png', 'jpg', 'jpeg', 'cavo'] },
      { name: 'All files', extensions: ['*'] },
    ],
  });
  if (result.canceled || result.filePaths.length === 0) return null;
  const filePath = result.filePaths[0];
  const data = await fs.readFile(filePath);
  return { path: filePath, name: path.basename(filePath), data };
});

ipcMain.handle('cavo:read-file', async (_event, filePath: string) => {
  const data = await fs.readFile(filePath);
  return { path: filePath, name: path.basename(filePath), data };
});

// targetPath 有值 = 写回已知工程路径（⌘S 第二次起不弹框，C3）；否则弹“另存为”。
ipcMain.handle('cavo:save-file', async (_event, name: string, data: Uint8Array, targetPath?: string) => {
  if (targetPath) {
    await fs.writeFile(targetPath, Buffer.from(data));
    return targetPath;
  }
  const result = await dialog.showSaveDialog({ defaultPath: name });
  if (result.canceled || !result.filePath) return null;
  await fs.writeFile(result.filePath, Buffer.from(data));
  return result.filePath;
});

ipcMain.handle('cavo:e2e-save', async (_event, name: string, data: Uint8Array, targetPath?: string) => {
  if (!e2eOutputDir) return null;
  await fs.mkdir(e2eOutputDir, { recursive: true });
  const filePath = path.join(e2eOutputDir, path.basename(targetPath || name));
  await fs.writeFile(filePath, Buffer.from(data));
  return filePath;
});

// 位图描摹：在主进程用 VTracer(wasm, 无原生依赖)把图片字节转 SVG。
// 放主进程的原因：VTracer 是 nodejs-target wasm（glue 走 CJS/Node 加载），
// renderer/Worker 不便直接加载；描摹非实时，经 IPC 调用即可，且不占 UI 线程。
let vtracerModule: { convertBuffer(bytes: Uint8Array, options?: Record<string, unknown>): string } | null = null;
async function loadVtracer() {
  if (!vtracerModule) {
    vtracerModule = (await import('@visioncortex/vtracer')) as unknown as typeof vtracerModule;
  }
  return vtracerModule!;
}

ipcMain.handle('cavo:trace-bitmap', async (_event, data: Uint8Array, options?: Record<string, unknown>) => {
  const vt = await loadVtracer();
  // 默认：黑白阈值 + 样条，贴合激光雕刻/切割的矢量需求；可被 options 覆盖。
  const opts = { clustering: 'bw', mode: 'spline', filterSpeckle: 4, ...(options ?? {}) };
  return vt.convertBuffer(data instanceof Uint8Array ? data : new Uint8Array(data), opts);
});

ipcMain.handle('cavo:font-paths', async () => {
  const candidates = [
    '/System/Library/Fonts/Supplemental/Arial.ttf',
    '/System/Library/Fonts/Supplemental/Arial Unicode.ttf',
    '/System/Library/Fonts/Supplemental/NISC18030.ttf',
    '/System/Library/Fonts/Hiragino Sans GB.ttc',
    '/System/Library/Fonts/Supplemental/Helvetica.ttf',
    '/System/Library/Fonts/Helvetica.ttc',
    '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',
    'C:\\Windows\\Fonts\\arial.ttf',
    'C:\\Windows\\Fonts\\msyh.ttc',
    'C:\\Windows\\Fonts\\simsun.ttc',
  ];
  const found: string[] = [];
  for (const candidate of candidates) {
    try {
      await fs.access(candidate);
      found.push(candidate);
    } catch {
      // ignore missing platform fonts
    }
  }
  return found;
});

app.whenReady().then(() => {
  // E2E 时不在 Dock 出现图标、不激活应用。
  if (isE2E && process.platform === 'darwin') app.dock?.hide();
  buildMenu();
  createWindow();

  // —— iot 桥接装配 ——
  const isIotIT = process.env.CAVO_IOT_IT === '1';
  const useFakeIot = isE2E && !isIotIT;
  const store = new IotSettingsStore(path.join(app.getPath('userData'), 'iot.json'), electronSecrets());
  const broadcast = (event: unknown) => {
    for (const win of BrowserWindow.getAllWindows()) win.webContents.send('cavo:iot-event', event);
  };
  const client = useFakeIot ? new FakeIotClient() : new NativeIotClient();
  const cloud = useFakeIot
    ? new FakeCloudFiles()
    : new HttpCloudFiles({
        cloudUrl: () => store.current().cloudUrl,
        ownerId: () => store.current().ownerId,
      });
  const iot = new IotService(client, cloud, store, broadcast, useFakeIot);
  registerIotIpc(iot, useFakeIot);
  void iot.init();

  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) createWindow();
  });
});

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') app.quit();
});
