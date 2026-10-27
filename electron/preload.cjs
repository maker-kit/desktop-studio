const { contextBridge, ipcRenderer } = require('electron');

contextBridge.exposeInMainWorld('cavoNative', {
  openFile: (filters) => ipcRenderer.invoke('cavo:open-file', filters),
  readFile: (filePath) => ipcRenderer.invoke('cavo:read-file', filePath),
  saveFile: (name, data) => ipcRenderer.invoke('cavo:save-file', name, data),
  fontPaths: () => ipcRenderer.invoke('cavo:font-paths'),
  setMenu: (labels) => ipcRenderer.send('cavo:menu-labels', labels),
  platform: process.platform,
});
