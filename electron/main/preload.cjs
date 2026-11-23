'use strict';
const { contextBridge, ipcRenderer } = require('electron');
contextBridge.exposeInMainWorld('cavo', Object.freeze({
  request: (method, params = {}) => ipcRenderer.invoke('cavo:request', { method, params }),
  onEvent: callback => {
    if (typeof callback !== 'function') throw new TypeError('callback must be a function');
    const listener = (_event, payload) => callback(payload);
    ipcRenderer.on('cavo:event', listener);
    return () => ipcRenderer.removeListener('cavo:event', listener);
  }
}));
