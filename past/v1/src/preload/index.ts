import { contextBridge, ipcRenderer } from 'electron';

const isE2E = process.env.CAVO_E2E === '1';

contextBridge.exposeInMainWorld('cavoNative', {
  e2e: isE2E,
  openFile: isE2E
    ? null
    : (filters?: Array<{ name: string; extensions: string[] }>) => ipcRenderer.invoke('cavo:open-file', filters),
  readFile: (filePath: string) => ipcRenderer.invoke('cavo:read-file', filePath),
  saveFile: isE2E
    ? (name: string, data: Uint8Array, targetPath?: string) => ipcRenderer.invoke('cavo:e2e-save', name, data, targetPath)
    : (name: string, data: Uint8Array, targetPath?: string) => ipcRenderer.invoke('cavo:save-file', name, data, targetPath),
  setDirty: (dirty: boolean, labels?: Record<string, string>) => ipcRenderer.send('cavo:dirty', dirty, labels),
  onSaveBeforeClose: (callback: () => void) => {
    ipcRenderer.removeAllListeners('cavo:save-before-close');
    ipcRenderer.on('cavo:save-before-close', () => callback());
  },
  closeNow: () => ipcRenderer.send('cavo:close-now'),
  recentList: () => ipcRenderer.invoke('cavo:recent-list'),
  recentAdd: (filePath: string) => ipcRenderer.invoke('cavo:recent-add', filePath),
  recentRemove: (filePath: string) => ipcRenderer.invoke('cavo:recent-remove', filePath),
  fontPaths: () => ipcRenderer.invoke('cavo:font-paths'),
  traceBitmap: (data: Uint8Array, options?: Record<string, unknown>) =>
    ipcRenderer.invoke('cavo:trace-bitmap', data, options) as Promise<string>,
  setMenu: (labels: Record<string, string>) => ipcRenderer.send('cavo:menu-labels', labels),
  platform: process.platform,
  iot: {
    state: () => ipcRenderer.invoke('cavo:iot-state'),
    run: (command: CavoIotCommand) => ipcRenderer.invoke('cavo:iot-run', command),
    dispatchJob: (bytes: Uint8Array) => ipcRenderer.invoke('cavo:iot-dispatch-job', bytes),
    settingsGet: () => ipcRenderer.invoke('cavo:iot-settings-get'),
    settingsSet: (patch: Record<string, unknown>) => ipcRenderer.invoke('cavo:iot-settings-set', patch),
    onEvent: (callback: (event: unknown) => void) => {
      ipcRenderer.removeAllListeners('cavo:iot-event');
      ipcRenderer.on('cavo:iot-event', (_event, payload) => callback(payload));
    },
    debugDrop: isE2E ? (reason?: string) => ipcRenderer.invoke('cavo:iot-e2e-drop', reason) : null,
  },
});
