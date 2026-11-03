import { expect, test } from '@playwright/test';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { canvasFillsViewport, importBitmap, importSvg, launchApp, type LaunchedApp } from './helpers';

let launched: LaunchedApp | null = null;

test.afterEach(async () => {
  await launched?.close();
  launched = null;
});

test('boots with a visible, filled canvas', async () => {
  launched = await launchApp();
  const { page } = launched;

  await expect(page.getByTestId('viewport')).toBeVisible();
  await expect.poll(() => canvasFillsViewport(page)).toBe(true);
  await expect(page.getByTestId('inspector-title')).toHaveText('Nothing selected');
  expect((await launched.state()).objects).toBe(0);
});

test('imports an SVG onto the canvas', async () => {
  launched = await launchApp();
  const { page } = launched;

  await importSvg(page);
  await expect.poll(async () => (await launched!.state()).objects).toBe(2);
  await expect.poll(async () => (await launched!.state()).selection).toBe(2);
  await expect(page.getByTestId('inspector-body')).toContainText('2 shapes');
  await expect(page.getByTestId('status-objects')).toContainText('2');
});

test('imports a bitmap as one image object, draws its pixels, adjusts it and traces it explicitly', async () => {
  launched = await launchApp();
  const { page } = launched;
  const hook = <T,>(fn: string) => page.evaluate((name) => (window as any).__cavoTest[name](), fn) as Promise<T>;

  // D2：导入后保留为一个位图对象（不再自动描摹），画布上画出像素。
  await importBitmap(page);
  await expect.poll(async () => (await launched!.state()).objects).toBe(1);
  await expect.poll(() => hook<number>('bitmapCount')).toBe(1);
  await expect(page.getByTestId('context-bar')).toHaveAttribute('data-kind', 'bitmap');

  // R9b：调节绑定选中对象，可撤销。
  await page.getByTestId('ctx-adjust').click();
  await page.getByTestId('image-invert').click();
  await expect.poll(() => hook<Record<string, unknown> | null>('selectionImageAdjust')).toEqual({ invert: true });
  await page.getByTestId('image-reset').click();
  await expect.poll(() => hook<Record<string, unknown> | null>('selectionImageAdjust')).toBeNull();
  await page.keyboard.press('ControlOrMeta+z');
  await expect.poll(() => hook<Record<string, unknown> | null>('selectionImageAdjust')).toEqual({ invert: true });

  // 描摹是显式动作：经主进程 VTracer 产出矢量，叠在原位。
  await page.getByTestId('ctx-trace').click();
  await expect.poll(async () => (await launched!.state()).objects).toBeGreaterThanOrEqual(2);
});

test('duplicates the selection, then undoes and redoes it', async () => {
  launched = await launchApp();
  const { page } = launched;

  await importSvg(page);
  await expect.poll(async () => (await launched!.state()).objects).toBe(2);
  const base = (await launched.state()).objects;
  expect(base).toBe(2);

  await page.getByTestId('action-duplicate').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(base * 2);

  await page.getByTestId('toolbar-undo').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(base);

  await page.getByTestId('toolbar-redo').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(base * 2);
});

test('exports G-code', async () => {
  launched = await launchApp();
  const { page, outputDir } = launched;

  await importSvg(page);
  await page.getByTestId('job-process').click();
  // 导入的 SVG 未设加工参数：导出前检查弹框，确认后才落盘（v11 R1）。
  await expect(page.getByTestId('preflight-proceed')).toBeVisible();
  await page.getByTestId('preflight-proceed').click();

  await expect.poll(() => readdirSync(outputDir).filter((name) => name.endsWith('.gcode')).length).toBe(1);
  const file = readdirSync(outputDir).find((name) => name.endsWith('.gcode'))!;
  const gcode = readFileSync(join(outputDir, file), 'utf8');

  expect(gcode).toContain('G1');
  expect(gcode).toContain('M5');
  expect(gcode.length).toBeGreaterThan(50);
});

test('preflight lists unset parameters and cancelling writes no file', async () => {
  launched = await launchApp();
  const { page, outputDir } = launched;

  await importSvg(page);
  await page.keyboard.press('Escape');
  await expect(page.getByTestId('param-overview')).toBeVisible();
  await expect(page.getByTestId('overview-row').first()).toContainText('Adjust parameters');

  await page.getByTestId('job-process').click();
  await expect(page.getByTestId('preflight-confirm')).toContainText('no processing parameters');
  await page.getByTestId('preflight-cancel').click();
  await expect(page.getByTestId('preflight-confirm')).toHaveCount(0);
  await page.waitForTimeout(300);
  expect(readdirSync(outputDir).filter((name) => name.endsWith('.gcode'))).toHaveLength(0);
});

test('speed is shown in mm/s and stored as mm/min in the exported G-code', async () => {
  launched = await launchApp();
  const { page, outputDir } = launched;

  await importSvg(page);
  // 取消选择 → 右侧是图层激光面板；在图层上设速度 16 mm/s，对象继承图层参数（显式设参，不再弹预检）。
  await page.keyboard.press('Escape');
  const speed = page.locator('.laser-panel .field', { hasText: 'Speed (mm/s)' }).locator('input');
  await speed.fill('16');
  await speed.press('Enter');
  await page.getByTestId('job-process').click();

  await expect.poll(() => readdirSync(outputDir).filter((name) => name.endsWith('.gcode')).length).toBe(1);
  const file = readdirSync(outputDir).find((name) => name.endsWith('.gcode'))!;
  expect(readFileSync(join(outputDir, file), 'utf8')).toContain('F960');
});

test('choosing a project material fills unset objects and survives selection changes', async () => {
  launched = await launchApp();
  const { page } = launched;

  await importSvg(page);
  await page.keyboard.press('Escape');
  await expect(page.getByTestId('overview-row').first()).toContainText('Adjust parameters');

  await page.getByTestId('job-material').selectOption('plywood-3');
  await expect(page.getByTestId('job-thickness')).toHaveValue('3');
  await expect(page.getByTestId('param-overview')).not.toContainText('Adjust parameters');

  // 选中再取消：材料是工程属性，不随选择重置（原先会被重置为未知材料）。
  await page.getByTestId('overview-row').first().click();
  await page.keyboard.press('Escape');
  await expect(page.getByTestId('job-material')).toHaveValue('plywood-3');
  await expect(page.getByTestId('job-device')).toBeVisible();
});

test('save writes back to the same project, tracks unsaved changes and fills Recent on the home view', async () => {
  launched = await launchApp();
  const { page, outputDir, userDataDir } = launched;

  await importSvg(page);
  await expect(page.getByTestId('file-dirty')).toBeVisible();
  await page.getByTestId('toolbar-save').click();
  await expect(page.getByTestId('file-dirty')).toHaveCount(0);
  const cavoFiles = () => readdirSync(outputDir).filter((name) => name.endsWith('.cavo'));
  await expect.poll(() => cavoFiles().length).toBe(1);

  // 再改再存：写回同一工程，不产生第二个文件。
  await page.keyboard.press('Escape');
  await page.getByTestId('job-material').selectOption('plywood-3');
  await expect(page.getByTestId('file-dirty')).toBeVisible();
  await page.keyboard.press('ControlOrMeta+s');
  await expect(page.getByTestId('file-dirty')).toHaveCount(0);
  expect(cavoFiles()).toHaveLength(1);
  const projectName = cavoFiles()[0];
  await launched.close();

  launched = await launchApp({ userDataDir, outputDir, stayOnHome: true });
  const home = launched.page;
  await expect(home.getByTestId('home-recent-item').first()).toContainText(projectName);
  await home.getByTestId('home-recent-item').first().click();
  await home.waitForSelector('[data-testid="viewport"] canvas');
  await expect(home.getByTestId('file-title')).toHaveText(projectName);
  await expect.poll(async () => (await launched!.state()).objects).toBe(2);
  await expect(home.getByTestId('file-title')).toHaveText(projectName);
  await expect(home.getByTestId('job-material')).toHaveValue('plywood-3');
});

test('going home with unsaved changes asks first; cancel stays, discard leaves', async () => {
  launched = await launchApp();
  const { page } = launched;

  await importSvg(page);
  await page.getByTestId('toolbar-home').click();
  await expect(page.getByTestId('unsaved-cancel')).toBeVisible();
  await page.getByTestId('unsaved-cancel').click();
  await expect(page.getByTestId('viewport')).toBeVisible();

  await page.getByTestId('toolbar-home').click();
  await page.getByTestId('unsaved-discard').click();
  await expect(page.getByTestId('home')).toBeVisible();
});

test('the context bar edits size in mm with a locked ratio and flips the selection', async () => {
  launched = await launchApp();
  const { page } = launched;

  await page.keyboard.press('r');
  await expect(page.getByTestId('context-bar')).toHaveAttribute('data-kind', 'path');
  const width = () => page.evaluate(() => (window as any).__cavoTest.selectionWidth() as number);
  const before = await width();
  expect(before).toBeGreaterThan(0);

  await page.getByTestId('ctx-w').fill(String(before * 2));
  await page.getByTestId('ctx-w').press('Enter');
  await expect.poll(width).toBeCloseTo(before * 2, 1);
  const height = Number(await page.getByTestId('ctx-h').inputValue());
  expect(height).toBeGreaterThan(0);

  await page.getByTestId('ctx-flip-h').click();
  await page.keyboard.press('ControlOrMeta+z');
  await page.keyboard.press('ControlOrMeta+z');
  await expect.poll(width).toBeCloseTo(before, 1);

  await page.keyboard.press('Escape');
  await expect(page.getByTestId('context-bar')).toHaveCount(0);
});

test('the app center searches tools and inserts a material test grid in one undo step', async () => {
  launched = await launchApp();
  const { page } = launched;

  await page.getByTestId('rail-apps').click();
  await expect(page.getByTestId('app-center')).toBeVisible();
  await expect(page.getByTestId('app-nesting')).toBeDisabled();
  await page.getByTestId('app-search').fill('material');
  await expect(page.getByTestId('app-measure')).toHaveCount(0);

  await page.getByTestId('app-material-test').click();
  await expect(page.getByTestId('mt-apply')).toBeVisible();
  await page.getByTestId('mt-apply').click();
  // 默认 4 列 × 3 行 = 12 格；标签对象（若有字体）不参与加工。
  await expect.poll(async () => (await launched!.state()).objects).toBeGreaterThanOrEqual(12);
  await expect(page.getByTestId('app-recent')).toContainText('Material test grid');

  await page.keyboard.press('ControlOrMeta+z');
  await expect.poll(async () => (await launched!.state()).objects).toBe(0);
});

test('polygon and star insert from the shape flyout, and the line tool draws by dragging', async () => {
  launched = await launchApp();
  const { page } = launched;

  await page.getByTestId('rail-group-shape').click();
  await page.getByTestId('tool-polygon').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(1);
  await page.getByTestId('rail-group-shape').click();
  await page.getByTestId('tool-star').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(2);

  await page.keyboard.press('Escape');
  await page.keyboard.press('l');
  const box = (await page.getByTestId('viewport').boundingBox())!;
  await page.mouse.move(box.x + box.width * 0.3, box.y + box.height * 0.3);
  await page.mouse.down();
  await page.mouse.move(box.x + box.width * 0.5, box.y + box.height * 0.4, { steps: 5 });
  await page.mouse.up();
  await expect.poll(async () => (await launched!.state()).objects).toBe(3);
  await expect(page.getByTestId('context-bar')).toHaveAttribute('data-kind', 'path');
});

test('dragging an object lands where it was released without snapping back first', async () => {
  launched = await launchApp();
  const { page } = launched;

  await page.keyboard.press('r');
  const result = await page.evaluate(() => {
    const hook = (window as any).__cavoTest;
    const host = document.querySelector('[data-testid="viewport"]') as HTMLElement;
    const corner = hook.selectionHandleClient('tl');
    const far = hook.selectionHandleClient('br');
    const start = { x: (corner.x + far.x) / 2, y: (corner.y + far.y) / 2 };
    const fire = (type: string, x: number, y: number) =>
      host.dispatchEvent(new PointerEvent(type, { bubbles: true, clientX: x, clientY: y, button: 0, buttons: 1, pointerId: 1 }));
    const before = hook.selectionPositions();
    fire('pointerdown', start.x, start.y);
    fire('pointermove', start.x + 40, start.y + 25);
    const during = hook.selectionPositions();
    fire('pointerup', start.x + 40, start.y + 25);
    // 同一任务内立刻读：React 还没重渲染，若先结束预览再落库，这里会读到原位置（弹回）。
    const after = hook.selectionPositions();
    return { before, during, after };
  });

  expect(result.during.rendered.x).toBeGreaterThan(result.before.stored.x);
  expect(result.after.stored.x).toBeGreaterThan(result.before.stored.x);
  expect(result.after.rendered.x).toBeCloseTo(result.after.stored.x, 5);
  expect(result.after.rendered.y).toBeCloseTo(result.after.stored.y, 5);
  expect(result.after.rendered.x).toBeCloseTo(result.during.rendered.x, 5);
});

test('text: T places default text and edits in place; double-click and right-click re-edit it', async () => {
  launched = await launchApp();
  const { page } = launched;
  const title = page.getByTestId('inspector-title');

  // 不弹窗：直接生成默认文字并进入原地编辑。
  await page.keyboard.press('t');
  const editor = page.getByTestId('text-edit');
  await expect(editor).toBeVisible();
  await expect.poll(async () => (await launched!.state()).objects).toBe(1);
  await editor.fill('Hello');
  await editor.press('Enter');
  await expect(editor).toHaveCount(0);
  await expect(title).toHaveText('Hello');
  await expect(page.getByTestId('ctx-text-style')).toBeVisible();

  // 双击重新编辑；Esc 取消不改内容。
  const box = (await page.getByTestId('viewport').boundingBox())!;
  const center = await page.evaluate(() => {
    const hook = (window as any).__cavoTest;
    const a = hook.selectionHandleClient('tl');
    const b = hook.selectionHandleClient('br');
    return { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 };
  });
  expect(center.x).toBeGreaterThan(box.x);
  await page.mouse.dblclick(center.x, center.y);
  await expect(editor).toHaveValue('Hello');
  await editor.press('Escape');
  await expect(editor).toHaveCount(0);
  await expect(title).toHaveText('Hello');

  // 右键菜单“编辑文字”。
  await page.mouse.click(center.x, center.y, { button: 'right' });
  await page.getByTestId('context-menu').getByTestId('ctx-edit-text').click();
  await editor.fill('World');
  await editor.press('Enter');
  await expect(title).toHaveText('World');

  await page.keyboard.press('ControlOrMeta+z');
  await expect(title).toHaveText('Hello');
});

test('ctrl-click adds to the selection, marquee selects by dragging, and groups move as one', async () => {
  launched = await launchApp();
  const { page } = launched;
  const box = (await page.getByTestId('viewport').boundingBox())!;
  const centerOf = () => page.evaluate(() => {
    const hook = (window as any).__cavoTest;
    const a = hook.selectionHandleClient('tl'); const b = hook.selectionHandleClient('br');
    return { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 };
  });

  await page.keyboard.press('r');
  const first = await centerOf();
  await page.keyboard.press('c');
  const second = await centerOf();
  await page.keyboard.press('Escape');

  // Ctrl+点击：逐个加入选区。
  await page.mouse.click(first.x, first.y);
  await page.keyboard.down('Control');
  await page.mouse.click(second.x, second.y);
  await page.keyboard.up('Control');
  await expect.poll(async () => (await launched!.state()).selection).toBe(2);

  // 框选：从空白处拖出矩形，覆盖两个图形。
  await page.keyboard.press('Escape');
  await page.mouse.move(box.x + 8, box.y + 8);
  await page.mouse.down();
  await page.mouse.move(box.x + box.width - 8, box.y + box.height - 8, { steps: 6 });
  await expect(page.locator('.stage')).toBeVisible();
  await page.mouse.up();
  await expect.poll(async () => (await launched!.state()).selection).toBe(2);

  // 右键 → 组合；之后点其中一个 = 选中整组。
  await page.mouse.click(first.x, first.y, { button: 'right' });
  await page.getByTestId('context-menu').getByTestId('ctx-group').click();
  await page.keyboard.press('Escape');
  await page.mouse.click(first.x, first.y);
  await expect.poll(async () => (await launched!.state()).selection).toBe(2);

  // 右键 → 取消组合；之后点一个只选它。
  await page.mouse.click(first.x, first.y, { button: 'right' });
  await page.getByTestId('context-menu').getByTestId('ctx-ungroup').click();
  await page.keyboard.press('Escape');
  await page.mouse.click(first.x, first.y);
  await expect.poll(async () => (await launched!.state()).selection).toBe(1);
});

test('exports the xTool dialect as a .gc file after the unverified-format warning', async () => {
  launched = await launchApp();
  const { page, outputDir } = launched;

  await page.keyboard.press('r');
  await page.keyboard.press('Escape');
  await page.getByTestId('job-material').selectOption('acrylic-3');
  await page.getByTestId('job-dialect').selectOption('xtool');
  await page.getByTestId('job-process').click();
  await expect(page.getByTestId('preflight-confirm')).toContainText('xTool');
  await page.getByTestId('preflight-proceed').click();

  await expect.poll(() => readdirSync(outputDir).filter((name) => name.endsWith('.gc')).length).toBe(1);
  const gc = readFileSync(join(outputDir, readdirSync(outputDir).find((name) => name.endsWith('.gc'))!), 'utf8');
  expect(gc).toContain('# P100 VECTOR HEAD');
  expect(gc).toContain('M2519S3T0');
  expect(gc).toMatch(/G1X[\d.]+Y[\d.]+S700F500/);
  expect(gc.trimEnd().endsWith('M6 P1')).toBe(true);
});

test('hovering a resize handle enlarges it and shows a resize cursor', async () => {
  launched = await launchApp();
  const { page } = launched;
  await page.keyboard.press('r');
  const corner = await page.evaluate(() => (window as any).__cavoTest.selectionHandleClient('br'));
  const viewport = page.getByTestId('viewport');
  await page.mouse.move(corner.x - 40, corner.y - 40);
  await expect.poll(() => page.evaluate(() => (window as any).__cavoTest.hotHandle())).toBeNull();
  await page.mouse.move(corner.x + 2, corner.y + 2);
  await expect.poll(() => page.evaluate(() => (window as any).__cavoTest.hotHandle())).toBe('br');
  await expect(viewport).toHaveCSS('cursor', 'nwse-resize');
  await page.mouse.move(corner.x - 40, corner.y - 40);
  await expect.poll(() => page.evaluate(() => (window as any).__cavoTest.hotHandle())).toBeNull();
  await expect(viewport).not.toHaveCSS('cursor', 'nwse-resize');
});

test('the highlighted handle follows the pointer while resizing', async () => {
  launched = await launchApp();
  const { page } = launched;
  await page.keyboard.press('r');
  const corner = await page.evaluate(() => (window as any).__cavoTest.selectionHandleClient('br'));
  await page.mouse.move(corner.x, corner.y);
  await page.mouse.down();
  await page.mouse.move(corner.x + 60, corner.y + 40, { steps: 6 });
  // 拖动中（未松手）：高亮手柄应在鼠标处，而不是停在原来的角上。
  const during = await page.evaluate(() => (window as any).__cavoTest.hotHandleClient());
  expect(Math.abs(during.x - (corner.x + 60))).toBeLessThan(2);
  expect(Math.abs(during.y - (corner.y + 40))).toBeLessThan(2);
  await page.mouse.up();
  const after = await page.evaluate(() => (window as any).__cavoTest.selectionHandleClient('br'));
  expect(Math.abs(after.x - (corner.x + 60))).toBeLessThan(2);
});

test('saves a .cavo project and restores it', async () => {
  launched = await launchApp();
  const { page, outputDir } = launched;

  await importSvg(page);
  await expect.poll(async () => (await launched!.state()).objects).toBe(2);
  const before = await launched.state();

  await page.getByTestId('toolbar-save').click();
  await expect.poll(() => readdirSync(outputDir).filter((name) => name.endsWith('.cavo')).length).toBe(1);
  const cavo = readdirSync(outputDir).find((name) => name.endsWith('.cavo'))!;

  await page.getByTestId('action-union').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(1);

  await page.getByTestId('toolbar-open').click();
  await page.setInputFiles('#browser-file', join(outputDir, cavo));
  // 合并后有未保存改动：打开另一工程前先询问（C3），选“不保存”。
  await page.getByTestId('unsaved-discard').click();

  await expect.poll(async () => (await launched!.state()).objects).toBe(before.objects);
  await expect(page.getByTestId('file-title')).toHaveText(cavo);
});

test('toolrail group opens a flyout and the shape tool adds an object', async () => {
  launched = await launchApp();
  const { page } = launched;

  // 点「图形」一级大类 → 右侧二级浮层出现。
  await page.getByTestId('rail-group-shape').click();
  await expect(page.getByTestId('tool-flyout')).toBeVisible();

  // 选浮层里的矩形（tool 项）→ 新增一个对象，浮层收起。
  await page.getByTestId('tool-rect').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(1);
  await expect(page.getByTestId('tool-flyout')).toHaveCount(0);

  // 占位大类（3D）不开浮层，仅提示。
  await page.getByTestId('rail-group-3d').click();
  await expect(page.getByTestId('tool-flyout')).toHaveCount(0);
});

test('drags a corner handle to resize the selected object, then undoes it', async () => {
  launched = await launchApp();
  const { page } = launched;

  // 加一个矩形并选中（图形大类 → 矩形）。
  await page.getByTestId('rail-group-shape').click();
  await page.getByTestId('tool-rect').click();
  await expect.poll(async () => (await launched!.state()).objects).toBe(1);
  await expect.poll(async () => (await launched!.state()).selection).toBe(1);

  const widthBefore = await page.evaluate(() => (window as any).__cavoTest.selectionWidth());
  expect(widthBefore).toBeGreaterThan(0);

  // 取右下角手柄的 client 坐标，拖向右下 120px。
  const handle = await page.evaluate(() => (window as any).__cavoTest.selectionHandleClient('br'));
  expect(handle).not.toBeNull();

  await page.mouse.move(handle.x, handle.y);
  await page.mouse.down();
  await page.mouse.move(handle.x + 60, handle.y + 60, { steps: 4 });
  await page.mouse.move(handle.x + 120, handle.y + 120, { steps: 4 });
  await page.mouse.up();

  // 宽度变大（可撤销的 TransformObjectsCommand 已提交）。
  await expect.poll(async () => page.evaluate(() => (window as any).__cavoTest.selectionWidth())).toBeGreaterThan(widthBefore + 1);

  // 撤销 → 还原到原宽度。
  await page.keyboard.press('Control+z');
  await expect
    .poll(async () => Math.round(await page.evaluate(() => (window as any).__cavoTest.selectionWidth())))
    .toBe(Math.round(widthBefore));
});
