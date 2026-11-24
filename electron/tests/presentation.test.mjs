import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const { presentWindow } = createRequire(import.meta.url)('../main/presentation.cjs');

test('ordinary presentation restores and activates the same window', () => {
  const calls = [];
  const app = { focus: options => calls.push(['activate', options]) };
  const window = { id: 42, isDestroyed: () => false, isMinimized: () => true,
    restore: () => calls.push('restore'), show: () => calls.push('show'), focus: () => calls.push('focus'),
    isVisible: () => true, isFocused: () => true, getBounds: () => ({ x: 10, y: 20, width: 1440, height: 900 }) };
  const state = presentWindow({ app, window });
  assert.deepEqual(calls, ['restore', 'show', ['activate', { steal: true }], 'focus']);
  assert.equal(state.browserWindowId, 42); assert.equal(state.visible, true); assert.equal(state.focused, true);
});

test('hidden checks and absent/destroyed windows never show or take focus', () => {
  const forbidden = () => assert.fail('hidden check tried to access or present a window');
  const window = { isDestroyed: forbidden, isMinimized: forbidden, show: forbidden, focus: forbidden };
  assert.equal(presentWindow({ app: { focus: forbidden }, window, hidden: true }), null);
  assert.equal(presentWindow({ app: { focus: forbidden }, window: null }), null);
  assert.equal(presentWindow({ app: { focus: forbidden }, window: { ...window, isDestroyed: () => true } }), null);
});
