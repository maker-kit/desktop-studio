import { safeStorage } from 'electron';
import type { IotSecrets } from './settings';

// 生产用的密码加密：safeStorage（Keychain）。单独放，避免 settings 单测依赖 electron。
export function electronSecrets(): IotSecrets {
  return {
    encrypt: (plain) => safeStorage.encryptString(plain).toString('base64'),
    decrypt: (cipher) => safeStorage.decryptString(Buffer.from(cipher, 'base64')),
  };
}
