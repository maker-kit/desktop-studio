import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
const { profileDirectory } = createRequire(import.meta.url)('../main/profile.cjs');

test('demo profile is explicit and the ordinary profile remains the default', () => {
  const appData = join(tmpdir(), 'cavo-app-data');
  assert.equal(profileDirectory({ appData }), join(appData, 'CavoElectron'));
  const configured = join(tmpdir(), 'cavo-electron-demo');
  assert.equal(profileDirectory({ appData, configured }), configured);
  for (const configured of ['', 'relative/demo'])
    assert.throws(() => profileDirectory({ appData, configured }), /绝对路径/);
});

test('hidden checks ignore even an invalid production profile override', () => {
  const temporary = join(tmpdir(), 'cavo-isolated-check');
  assert.equal(profileDirectory({ temporary, configured: 'relative/profile' }), temporary);
});
