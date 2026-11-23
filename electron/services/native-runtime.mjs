import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { resolve, dirname } from 'node:path';
import { existsSync } from 'node:fs';

const require = createRequire(import.meta.url);
const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const repository = resolve(root, '../../..');
export class NativeRuntime {
  constructor(paths = {}) {
    this.paths = {
      maker: paths.maker || resolve(repository, 'maker-kit/maker-sdk/target/release/libmaker_sdk.dylib'),
      core: paths.core || resolve(repository, 'mako-kit/mako-core/target/release/libmako_core.dylib'),
      iot: paths.iot || resolve(repository, 'iot-kit/sdk/target/release/libiot_app_ffi.dylib'),
    };
    for (const [domain, path] of Object.entries(this.paths)) {
      if (!existsSync(path)) throw Object.assign(new Error(`${domain} 原生库不存在，请先准备正式 SDK`), { code: 'unavailable' });
    }
    this.addon = require(resolve(root, 'build/cavo-native.node'));
    this.runtime = this.addon.create(this.paths.maker, this.paths.core, this.paths.iot);
  }
  invoke(domain, method, handle = 0, request = {}, data = Buffer.alloc(0), extra = '') {
    try {
      const raw = this.addon.call(this.runtime, domain, method, handle,
        typeof request === 'string' ? request : JSON.stringify(request), Buffer.from(data), String(extra));
      return { ...raw, ...(raw.json ? { value: JSON.parse(raw.json) } : {}) };
    } catch (error) {
      const match = /^maker:(\d+):/.exec(error.message);
      const codes = { 1: 'invalid_arguments', 2: 'unavailable', 3: 'conflict', 4: 'failed', 5: 'failed', 6: 'unavailable', 7: 'failed', 8: 'conflict', 9: 'cancelled' };
      error.code = match ? codes[match[1]] || 'failed' : error.code === 'native_unavailable' ? 'unavailable' : 'failed';
      throw error;
    }
  }
}

export const electronRoot = root;
export const workspaceRoot = repository;
