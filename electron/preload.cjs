const { contextBridge, ipcRenderer } = require('electron');

const isE2E = process.env.CAVO_E2E === '1';

contextBridge.exposeInMainWorld('cavoNative', {
  e2e: isE2E,
  openFile: isE2E ? null : (filters) => ipcRenderer.invoke('cavo:open-file', filters),
  readFile: (filePath) => ipcRenderer.invoke('cavo:read-file', filePath),
  saveFile: isE2E
    ? (name, data) => ipcRenderer.invoke('cavo:e2e-save', name, data)
    : (name, data) => ipcRenderer.invoke('cavo:save-file', name, data),
  fontPaths: () => ipcRenderer.invoke('cavo:font-paths'),
  setMenu: (labels) => ipcRenderer.send('cavo:menu-labels', labels),
  platform: process.platform,
});
