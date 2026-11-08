import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterAll, describe, expect, it } from 'vitest';
import { IotSettingsStore } from './settings';

const secrets = { encrypt: (p: string) => `enc:${p}`, decrypt: (c: string) => (c.startsWith('enc:') ? c.slice(4) : c) };

const dirs: string[] = [];

function makeStore(): { store: IotSettingsStore; file: string } {
  const dir = mkdtempSync(join(tmpdir(), 'iot-settings-'));
  dirs.push(dir);
  const file = join(dir, 'iot.json');
  return { store: new IotSettingsStore(file, secrets), file };
}

afterAll(() => {
  for (const dir of dirs) rmSync(dir, { recursive: true, force: true });
});

describe('IotSettingsStore', () => {
  it('falls back to defaults when there is no file', async () => {
    const { store } = makeStore();
    await store.load();
    expect(store.current().appId).toBe('B');
    expect(store.current().deviceId).toBe('A');
    expect(store.hasPassword()).toBe(false);
  });

  it('encrypts the password and never exposes it in publicInfo', async () => {
    const { store } = makeStore();
    await store.load();
    await store.update({ password: 'secret' });
    expect(store.password()).toBe('secret');
    expect(store.hasPassword()).toBe(true);
    const publicInfo = store.publicInfo();
    expect('password' in publicInfo).toBe(false);
    expect(publicInfo.hasPassword).toBe(true);
  });

  it('keeps the password when a patch omits it', async () => {
    const { store } = makeStore();
    await store.load();
    await store.update({ password: 'secret' });
    await store.update({ appId: 'C' });
    expect(store.password()).toBe('secret');
    expect(store.current().appId).toBe('C');
  });

  it('persists across reload', async () => {
    const { store, file } = makeStore();
    await store.load();
    await store.update({ ownerId: 'owner-x', password: 'pw' });
    const fresh = new IotSettingsStore(file, secrets);
    await fresh.load();
    expect(fresh.current().ownerId).toBe('owner-x');
    expect(fresh.password()).toBe('pw');
  });
});
