import { createRequire } from 'node:module';
import { randomBytes, createCipheriv, createDecipheriv } from 'node:crypto';

// Node tests exercise the production encrypted-file transaction with a local
// cipher fixture. The hidden Electron test separately uses real safeStorage.
const credentialStore = createRequire(import.meta.url)('../../main/credentials.cjs');
export function encryptedCredentialFixture(directory) {
  const key = randomBytes(32);
  const fixture = { failReads: false, failWrites: false };
  const safeStorage = {
    isEncryptionAvailable: () => true,
    encryptString(value) {
      const iv = randomBytes(12), cipher = createCipheriv('aes-256-gcm', key, iv);
      return Buffer.concat([iv, cipher.update(value, 'utf8'), cipher.final(), cipher.getAuthTag()]);
    },
    decryptString(bytes) {
      const cipher = createDecipheriv('aes-256-gcm', key, bytes.subarray(0, 12));
      cipher.setAuthTag(bytes.subarray(-16));
      return Buffer.concat([cipher.update(bytes.subarray(12, -16)), cipher.final()]).toString('utf8');
    }
  };
  fixture.open = () => {
    const store = credentialStore({ safeStorage, directory });
    return (operation, ...args) => {
      if ((fixture.failReads && operation === 'read') || (fixture.failWrites && operation !== 'read')) throw new Error('fixture secure store unavailable');
      return store(operation, ...args);
    };
  };
  return fixture;
}
