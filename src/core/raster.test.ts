import { describe, expect, it } from 'vitest';
import { grayToPower, rasterScan, DEFAULT_RASTER_MAP, type RasterSource } from './raster';

describe('grayToPower', () => {
  it('maps dark to high power, light to low', () => {
    const map = { ...DEFAULT_RASTER_MAP, maxPower: 100 };
    expect(grayToPower(0, map)).toBe(100);      // 纯黑 → 满功率
    expect(grayToPower(255, map)).toBe(0);      // 纯白 → 0（white 阈值内）
    expect(grayToPower(128, map)).toBeGreaterThan(0);
    expect(grayToPower(128, map)).toBeLessThan(100);
  });

  it('skips pixels at/above white threshold', () => {
    expect(grayToPower(250, DEFAULT_RASTER_MAP)).toBe(0);
    expect(grayToPower(255, DEFAULT_RASTER_MAP)).toBe(0);
  });

  it('gamma bends the response curve', () => {
    const linear = grayToPower(128, { ...DEFAULT_RASTER_MAP, gamma: 1 });
    const gamma2 = grayToPower(128, { ...DEFAULT_RASTER_MAP, gamma: 2 });
    // gamma>1 压低中间调功率。
    expect(gamma2).toBeLessThan(linear);
  });
});

describe('rasterScan — 真 2.5D 分水岭', () => {
  // 黑→白水平渐变：gray[x] = x（左黑右白），256×1 像素，画布 100×1 mm。
  function gradientSource(): RasterSource {
    const width = 256;
    const height = 1;
    const gray = new Uint8Array(width * height);
    for (let x = 0; x < width; x += 1) gray[x] = x;
    return { width, height, gray, worldRect: { x: 0, y: 0, width: 100, height: 1 } };
  }

  it('produces per-pixel power that decreases along x (not a single scalar)', () => {
    const rows = rasterScan(gradientSource(), { ...DEFAULT_RASTER_MAP, maxPower: 100 }, 1, 'uni');
    expect(rows.length).toBeGreaterThan(0);
    const segments = rows[0].segments;
    expect(segments.length).toBeGreaterThan(5); // 多段变功率，而非整行一个功率

    // 功率随 x（段起点）单调递减：左侧黑=高功率，右侧白=低功率。
    const byX = [...segments].sort((a, b) => Math.min(a.x0, a.x1) - Math.min(b.x0, b.x1));
    for (let i = 1; i < byX.length; i += 1) {
      expect(byX[i].power).toBeLessThanOrEqual(byX[i - 1].power);
    }
    // 不是单一标量：首尾功率明显不同。
    expect(byX[0].power).toBeGreaterThan(byX[byX.length - 1].power + 20);
  });

  it('skips white pixels (no segment near the white end)', () => {
    const rows = rasterScan(gradientSource(), DEFAULT_RASTER_MAP, 1, 'uni');
    const maxX = Math.max(...rows[0].segments.flatMap((s) => [s.x0, s.x1]));
    // 白端（x→100mm 对应 gray→255）应无加工段。
    expect(maxX).toBeLessThan(100);
  });

  it('bi-directional scan alternates row direction', () => {
    const tall: RasterSource = {
      width: 4,
      height: 4,
      gray: new Uint8Array(16).fill(0), // 全黑，保证每行都有段
      worldRect: { x: 0, y: 0, width: 4, height: 4 },
    };
    const rows = rasterScan(tall, { ...DEFAULT_RASTER_MAP, maxPower: 100 }, 1, 'bi');
    expect(rows.length).toBeGreaterThanOrEqual(2);
    // 偶数行正向（x0<x1），奇数行反向（x0>x1）。
    expect(rows[0].segments[0].x0).toBeLessThan(rows[0].segments[0].x1);
    expect(rows[1].segments[0].x0).toBeGreaterThan(rows[1].segments[0].x1);
  });
});
