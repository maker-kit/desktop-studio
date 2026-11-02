import { _electron as electron, expect, type ElectronApplication, type Page } from '@playwright/test';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

export interface AppState {
  objects: number;
  selection: number;
  background: number;
  screen: { width: number; height: number };
  zoom: number;
  theme: string;
  language: string;
}

export interface LaunchedApp {
  app: ElectronApplication;
  page: Page;
  userDataDir: string;
  outputDir: string;
  close(): Promise<void>;
  state(): Promise<AppState>;
}

export function tempDir(prefix: string): string {
  return mkdtempSync(join(tmpdir(), prefix));
}

export interface LaunchOptions {
  userDataDir?: string;
  outputDir?: string;
  /** Force the UI language so assertions do not depend on the host locale. */
  language?: 'en' | 'system';
  /** Stay on the home view instead of entering the editor (v11 R12). */
  stayOnHome?: boolean;
}

export async function launchApp(options: LaunchOptions = {}): Promise<LaunchedApp> {
  const userDataDir = options.userDataDir ?? tempDir('cavo-e2e-userdata-');
  const outputDir = options.outputDir ?? tempDir('cavo-e2e-out-');
  const language = options.language ?? 'en';

  const app = await electron.launch({
    args: ['.'],
    env: {
      ...process.env,
      CAVO_E2E: '1',
      CAVO_E2E_USER_DATA: userDataDir,
      CAVO_E2E_OUTPUT: outputDir,
    },
  });

  const page = await app.firstWindow();
  page.on('console', (msg) => console.log(`[renderer:${msg.type()}] ${msg.text()}`));
  page.on('pageerror', (error) => console.log(`[renderer:pageerror] ${error.message}`));
  const waitReady = async (): Promise<void> => {
    try {
      // v11 R12：启动先到首页；默认点“新建项目”进入编辑器。
      await page.waitForSelector('[data-testid="home"], [data-testid="viewport"] canvas');
      if (options.stayOnHome) return;
      if (await page.getByTestId('home').isVisible().catch(() => false)) await page.getByTestId('home-new').click();
      await page.waitForSelector('[data-testid="viewport"] canvas');
      await page.waitForFunction(() => Boolean((window as any).__cavoTest));
    } catch (error) {
      const snapshot = await page
        .evaluate(() => document.documentElement.outerHTML.slice(0, 4000))
        .catch(() => '<unavailable>');
      console.log(`[e2e] waitReady failed; document snapshot:\n${snapshot}`);
      throw error;
    }
  };
  await waitReady();

  if (language !== 'system') {
    const stored = await page.evaluate(() => localStorage.getItem('cavo.lang'));
    if (stored !== language) {
      await page.evaluate((value) => localStorage.setItem('cavo.lang', value), language);
      await page.reload();
      await waitReady();
    }
  }

  const readState = async (): Promise<AppState> => {
    const state = await page.evaluate(() => {
      const hook = (window as any).__cavoTest;
      if (!hook) return null;
      return {
        objects: hook.objectCount(),
        selection: hook.selectionCount(),
        background: hook.backgroundHex(),
        screen: hook.screen(),
        zoom: hook.zoom(),
        theme: hook.theme(),
        language: hook.language(),
      };
    });
    if (!state) throw new Error('cavo test hook is unavailable');
    return state as AppState;
  };

  return {
    app,
    page,
    userDataDir,
    outputDir,
    state: readState,
    close: async () => {
      await app.close();
    },
  };
}

export async function canvasFillsViewport(page: Page): Promise<boolean> {
  const viewport = await page.getByTestId('viewport').boundingBox();
  const canvas = await page.getByTestId('viewport').locator('canvas').boundingBox();
  if (!viewport || !canvas) return false;
  return Math.abs(viewport.width - canvas.width) <= 2 && Math.abs(viewport.height - canvas.height) <= 2;
}

export async function importSvg(page: Page, name = 'shapes.svg'): Promise<void> {
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="120" height="120" viewBox="0 0 120 120">
  <rect x="10" y="10" width="60" height="40"/>
  <circle cx="80" cy="70" r="25"/>
</svg>`;
  const before = await objectCount(page);
  await openImport(page);
  await page.setInputFiles('#browser-file', {
    name,
    mimeType: 'image/svg+xml',
    buffer: Buffer.from(svg),
  });
  // 导入是异步的：等对象真正落进画布再返回，避免后续按键（如 Esc 取消选择）抢在导入完成之前。
  await expect.poll(() => objectCount(page)).toBeGreaterThan(before);
}

function objectCount(page: Page): Promise<number> {
  return page.evaluate(() => (window as any).__cavoTest.objectCount() as number);
}

/** V7：导入入口在「图片」大类的二级浮层里。先点一级图片，再点浮层内的导入项。 */
async function openImport(page: Page): Promise<void> {
  await page.getByTestId('rail-group-image').click();
  await page.getByTestId('tool-import').click();
}

/** 构造一张带黑色方块的 24bit BMP（供描摹用例：VTracer 应描出至少一个轮廓）。 */
export function makeBmp(size = 16): Buffer {
  const rowSize = Math.ceil((size * 3) / 4) * 4;
  const pixels = Buffer.alloc(rowSize * size, 0xff); // 白底
  // 中间画一个黑色实心方块
  const lo = Math.floor(size / 4);
  const hi = Math.floor((size * 3) / 4);
  for (let y = lo; y < hi; y++) {
    for (let x = lo; x < hi; x++) {
      const o = y * rowSize + x * 3;
      pixels[o] = 0; pixels[o + 1] = 0; pixels[o + 2] = 0;
    }
  }
  const fileSize = 54 + pixels.length;
  const bmp = Buffer.alloc(fileSize);
  bmp.write('BM', 0);
  bmp.writeUInt32LE(fileSize, 2);
  bmp.writeUInt32LE(54, 10);
  bmp.writeUInt32LE(40, 14);
  bmp.writeInt32LE(size, 18);
  bmp.writeInt32LE(size, 22);
  bmp.writeUInt16LE(1, 26);
  bmp.writeUInt16LE(24, 28);
  bmp.writeUInt32LE(pixels.length, 34);
  pixels.copy(bmp, 54);
  return bmp;
}

export async function importBitmap(page: Page, name = 'mark.bmp'): Promise<void> {
  const before = await objectCount(page);
  await openImport(page);
  await page.setInputFiles('#browser-file', {
    name,
    mimeType: 'image/bmp',
    buffer: makeBmp(),
  });
  await expect.poll(() => objectCount(page)).toBeGreaterThan(before);
}

export async function expectObjectCount(launched: LaunchedApp, count: number): Promise<void> {
  await expect.poll(async () => (await launched.state()).objects).toBe(count);
}
