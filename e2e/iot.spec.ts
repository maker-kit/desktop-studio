import { expect, test } from '@playwright/test';
import { launchApp, type LaunchedApp } from './helpers';

let launched: LaunchedApp;

test.afterEach(async () => {
  await launched?.close();
});

test('fake iot bridge: connects, jogs, sends a job, and auto-reconnects', async () => {
  launched = await launchApp();
  const { page } = launched;

  // 设备身份与连接状态分开显示。
  await expect(page.getByTestId('iot-device-name')).toHaveText('Device A');
  await expect(page.getByTestId('iot-state')).toHaveText('Status: Connected');
  await expect(page.getByTestId('iot-position')).toContainText('X 0 · Y 0 · Z 0');

  // 按下只发 start，松开补 stop。
  const jog = page.getByTestId('iot-jog-x-plus');
  await jog.dispatchEvent('pointerdown', { button: 0, isPrimary: true, pointerId: 1 });
  await expect(page.getByTestId('iot-result')).toContainText('Jog');
  await jog.dispatchEvent('pointerup', { button: 0, isPrimary: true, pointerId: 1 });
  await expect(page.getByTestId('iot-result')).toContainText('Stop');
  await expect(page.getByTestId('iot-position')).toContainText('X 0.1');

  // 键盘按住/释放使用同一 start/stop 语义。
  const keyboardJog = page.getByTestId('iot-jog-y-minus');
  await keyboardJog.focus();
  await page.keyboard.down('Enter');
  await expect(page.getByTestId('iot-result')).toContainText('Jog');
  await page.keyboard.up('Enter');
  await expect(page.getByTestId('iot-result')).toContainText('Stop');

  // 加一个矩形，走“下发作业”（upload → download → load → start）。
  await page.keyboard.press('r');
  await page.keyboard.press('Escape');
  await page.getByTestId('iot-dispatch').click();
  const proceed = page.getByTestId('preflight-proceed');
  if (await proceed.isVisible().catch(() => false)) await proceed.click();
  await expect(page.getByTestId('iot-job-state')).toContainText('Finished (finished)', { timeout: 15000 });
  await expect(page.getByTestId('iot-device-progress')).toContainText('100%');
  await expect(page.getByTestId('iot-device-progress').locator('progress')).toHaveAttribute('value', '100');
  await expect(page.getByTestId('iot-runtime-state')).toContainText('Simulated · time scale ×20');
  await expect(page.getByTestId('iot-job-done')).toContainText('Job sent');

  // 注入断线 → 显示未连接 → 1s 退避后自动恢复。
  await page.evaluate(() => (window as any).cavoNative.iot.debugDrop('simulated drop'));
  await expect(page.getByTestId('iot-state')).toHaveText('Status: Disconnected');
  await expect(page.getByTestId('iot-state')).toHaveText('Status: Connected', { timeout: 5000 });
});
