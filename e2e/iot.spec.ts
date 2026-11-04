import { expect, test } from '@playwright/test';
import { launchApp, type LaunchedApp } from './helpers';

let launched: LaunchedApp;

test.afterEach(async () => {
  await launched?.close();
});

test('fake iot bridge: connects, jogs, sends a job, and auto-reconnects', async () => {
  launched = await launchApp();
  const { page } = launched;

  // 假客户端启动即连：状态行显示“Connected A”。
  await expect(page.getByTestId('iot-state')).toHaveText('Connected A');

  // jog → 成功结果。
  await page.getByTestId('iot-jog').click();
  await expect(page.getByTestId('iot-result')).toContainText('Jog');

  // 加一个矩形，走“下发作业”（upload → download → load → start）。
  await page.keyboard.press('r');
  await page.keyboard.press('Escape');
  await page.getByTestId('iot-dispatch').click();
  const proceed = page.getByTestId('preflight-proceed');
  if (await proceed.isVisible().catch(() => false)) await proceed.click();
  await expect(page.getByTestId('iot-result')).toContainText('Start', { timeout: 15000 });

  // 注入断线 → 显示未连接 → 1s 退避后自动恢复。
  await page.evaluate(() => (window as any).cavoNative.iot.debugDrop('simulated drop'));
  await expect(page.getByTestId('iot-state')).toHaveText('Disconnected');
  await expect(page.getByTestId('iot-state')).toHaveText('Connected A', { timeout: 5000 });
});
