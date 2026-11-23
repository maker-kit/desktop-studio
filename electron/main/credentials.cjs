'use strict';
const { readFile, writeFile, rename, rm, mkdir } = require('node:fs/promises');
const { join } = require('node:path');
const { randomUUID } = require('node:crypto');
module.exports = function credentialStore({ safeStorage, directory }) {
  let queue = Promise.resolve();
  const path = join(directory, 'credentials.enc');
  return (operation, key, value) => {
    const execute = async () => {
      if (!['read', 'write', 'remove'].includes(operation) || !/^[a-f0-9]{64}$/.test(key || '')) throw new Error('安全凭据请求无效');
      if (!safeStorage.isEncryptionAvailable() || (process.platform === 'linux' && safeStorage.getSelectedStorageBackend() === 'basic_text')) throw new Error('系统安全凭据存储不可用，可明确选择仅本次会话');
      let values = {};
      try { const bytes = await readFile(path); if (bytes.length > 2 * 1024 * 1024) throw new Error('安全凭据文件过大'); values = JSON.parse(safeStorage.decryptString(bytes)); }
      catch (error) { if (error.code !== 'ENOENT') throw new Error('系统无法读取 Electron 安全凭据，请检查系统授权'); }
      if (operation === 'read') return values[key] || null;
      if (operation === 'remove') delete values[key]; else values[key] = value;
      const source = JSON.stringify(values); if (Buffer.byteLength(source) > 1024 * 1024) throw new Error('安全凭据超过存储上限');
      await mkdir(directory, { recursive: true, mode: 0o700 });
      const temporary = join(directory, `.credentials-${randomUUID()}`);
      try { await writeFile(temporary, safeStorage.encryptString(source), { mode: 0o600, flag: 'wx' }); await rename(temporary, path); }
      finally { await rm(temporary, { force: true }); }
      return { saved: true };
    };
    const result = queue.then(execute); queue = result.catch(() => {}); return result;
  };
};
