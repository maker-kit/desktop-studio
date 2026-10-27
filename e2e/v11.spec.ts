import { expect, test } from '@playwright/test';
import { canvasFillsViewport, launchApp, tempDir, type LaunchedApp } from './helpers';

let launched: LaunchedApp | null = null;

test.afterEach(async () => {
  await launched?.close();
  launched = null;
});

function luminance(hex: number): number {
  const r = (hex >> 16) & 0xff;
  const g = (hex >> 8) & 0xff;
  const b = hex & 0xff;
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

test('switching language re-renders the UI and the native menu', async () => {
  launched = await launchApp();
  const { page, app } = launched;

  await expect(page.getByTestId('toolbar-save')).toContainText('Save');

  await page.getByTestId('pref-lang').selectOption('zh');
  await expect(page.getByTestId('toolbar-save')).toContainText('保存');
  await expect(page.getByTestId('toolbar-export')).toContainText('导出');
  await expect(page.getByTestId('inspector-title')).toHaveText('未选择对象');

  await expect
    .poll(async () => app.evaluate(({ Menu }) => Menu.getApplicationMenu()?.items.map((item) => item.label) ?? []))
    .toContain('编辑');

  await expect(page.getByTestId('pref-lang')).toHaveValue('zh');
  expect(await page.evaluate(() => localStorage.getItem('cavo.lang'))).toBe('zh');

  await page.getByTestId('pref-lang').selectOption('en');
  await expect(page.getByTestId('toolbar-save')).toContainText('Save');
});

test('theme switch recolors the canvas, light is brighter than dark', async () => {
  launched = await launchApp();
  const { page } = launched;

  await page.getByTestId('pref-theme').selectOption('dark');
  await expect.poll(async () => (await launched!.state()).theme).toBe('dark');
  const dark = (await launched.state()).background;

  await page.getByTestId('pref-theme').selectOption('light');
  await expect.poll(async () => (await launched!.state()).theme).toBe('light');
  const light = (await launched.state()).background;

  expect(dark).toBe(0x0b0d10);
  expect(light).toBe(0xeef1f6);
  expect(luminance(light)).toBeGreaterThan(luminance(dark) * 4);
  expect(luminance(light)).toBeGreaterThan(200);
  expect(await page.evaluate(() => document.documentElement.dataset.theme)).toBe('light');
});

test('keeps language and theme after a restart', async () => {
  const userDataDir = tempDir('cavo-e2e-persist-');

  launched = await launchApp({ userDataDir, language: 'system' });
  await launched.page.getByTestId('pref-lang').selectOption('zh');
  await launched.page.getByTestId('pref-theme').selectOption('light');
  await expect.poll(async () => (await launched!.state()).theme).toBe('light');
  await launched.close();
  launched = null;

  launched = await launchApp({ userDataDir, language: 'system' });
  const { page } = launched;

  await expect(page.getByTestId('pref-lang')).toHaveValue('zh');
  await expect(page.getByTestId('pref-theme')).toHaveValue('light');
  await expect(page.getByTestId('toolbar-save')).toContainText('保存');
  await expect.poll(async () => (await launched!.state()).theme).toBe('light');
});

test('canvas follows the window when it is resized', async () => {
  launched = await launchApp();
  const { page, app } = launched;

  await expect.poll(() => canvasFillsViewport(page)).toBe(true);
  const initial = (await launched.state()).screen;

  await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].setBounds({ width: 1200, height: 780 }));
  await expect.poll(async () => (await launched!.state()).screen.width).toBeLessThan(initial.width);
  const shrunk = (await launched.state()).screen;
  await expect.poll(() => canvasFillsViewport(page)).toBe(true);

  await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].setBounds({ width: 1400, height: 900 }));
  await expect.poll(async () => (await launched!.state()).screen.width).toBeGreaterThan(shrunk.width);
  const grown = (await launched.state()).screen;
  expect(grown.height).toBeGreaterThan(shrunk.height);
  await expect.poll(() => canvasFillsViewport(page)).toBe(true);
});
