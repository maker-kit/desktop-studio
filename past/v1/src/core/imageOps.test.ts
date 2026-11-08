import { describe, expect, it } from 'vitest';
import { applyImageAdjust } from './imageOps';
import { runImageAdjust } from '../worker/workerClient';

// 单像素 RGBA（一个像素）便于逐通道断言。
function px(r: number, g: number, b: number, a = 255): Uint8Array {
  return new Uint8Array([r, g, b, a]);
}

describe('applyImageAdjust pixel ops', () => {
  it('inverts RGB channels, keeps alpha', () => {
    const out = applyImageAdjust(px(10, 20, 30, 128), { invert: true });
    expect([...out]).toEqual([245, 235, 225, 128]);
  });

  it('grayscales using luminance weights', () => {
    const out = applyImageAdjust(px(255, 0, 0), { grayscale: true });
    // 0.299 * 255 ≈ 76。
    expect(out[0]).toBe(76);
    expect(out[0]).toBe(out[1]);
    expect(out[1]).toBe(out[2]);
    expect(out[3]).toBe(255);
  });

  it('brightness adds and clamps to [0,255]', () => {
    expect([...applyImageAdjust(px(100, 100, 100), { brightness: 50 })].slice(0, 3)).toEqual([150, 150, 150]);
    expect([...applyImageAdjust(px(240, 240, 240), { brightness: 50 })].slice(0, 3)).toEqual([255, 255, 255]);
    expect([...applyImageAdjust(px(10, 10, 10), { brightness: -50 })].slice(0, 3)).toEqual([0, 0, 0]);
  });

  it('contrast pushes values away from mid-gray when positive', () => {
    // 正对比度：>128 更亮，<128 更暗。
    const bright = applyImageAdjust(px(200, 200, 200), { contrast: 50 });
    const dark = applyImageAdjust(px(50, 50, 50), { contrast: 50 });
    expect(bright[0]).toBeGreaterThan(200);
    expect(dark[0]).toBeLessThan(50);
    // 中灰 128 对比度下不变。
    expect(applyImageAdjust(px(128, 128, 128), { contrast: 50 })[0]).toBe(128);
  });

  it('is a no-op with empty ops', () => {
    expect([...applyImageAdjust(px(12, 34, 56, 78), {})]).toEqual([12, 34, 56, 78]);
  });

  it('does not mutate the input buffer', () => {
    const input = px(10, 20, 30);
    applyImageAdjust(input, { invert: true });
    expect([...input]).toEqual([10, 20, 30, 255]);
  });
});

describe('runImageAdjust via worker client (fallback path)', () => {
  it('returns the same result as applyImageAdjust', async () => {
    const rgba = new Uint8Array([10, 20, 30, 255, 200, 150, 100, 255]);
    const expected = applyImageAdjust(rgba, { invert: true, brightness: 10 });
    const result = await runImageAdjust(rgba.slice(), 2, 1, { invert: true, brightness: 10 });
    expect(result.width).toBe(2);
    expect(result.height).toBe(1);
    expect([...result.rgba]).toEqual([...expected]);
  });
});
