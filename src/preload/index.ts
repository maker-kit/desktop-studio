import { contextBridge, ipcRenderer } from 'electron';

const isE2E = process.env.CAVO_E2E === '1';

contextBridge.exposeInMainWorld('cavoNative', {
  e2e: isE2E,
  openFile: isE2E
    ? null
    : (filters?: Array<{ name: string; extensions: string[] }>) => ipcRenderer.invoke('cavo:open-file', filters),
  readFile: (filePath: string) => ipcRenderer.invoke('cavo:read-file', filePath),
  saveFile: isE2E
    ? (name: string, data: Uint8Array) => ipcRenderer.invoke('cavo:e2e-save', name, data)
    : (name: string, data: Uint8Array) => ipcRenderer.invoke('cavo:save-file', name, data),
  fontPaths: () => ipcRenderer.invoke('cavo:font-paths'),
  traceBitmap: (data: Uint8Array, options?: Record<string, unknown>) =>
    ipcRenderer.invoke('cavo:trace-bitmap', data, options) as Promise<string>,
  setMenu: (labels: Record<string, string>) => ipcRenderer.send('cavo:menu-labels', labels),
  platform: process.platform,
});
