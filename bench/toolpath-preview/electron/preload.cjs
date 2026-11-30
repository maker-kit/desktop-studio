'use strict';
const { contextBridge, ipcRenderer } = require('electron');
contextBridge.exposeInMainWorld('bench', {
  onCommand: callback => ipcRenderer.on('command', (_event, message) => callback(message)),
  reply: (id, value) => ipcRenderer.send('reply', { id, value }),
  clock: () => performance.timeOrigin + performance.now()
});
