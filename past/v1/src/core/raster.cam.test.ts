import { writeFileSync, mkdirSync } from 'node:fs';
import { join } from 'node:path';
import { describe, expect, it } from 'vitest';
import {
  buildPass,
  extractCamUnitsWithRaster,
  generateLaserJobFromUnits,
  laserJobToGcode,
  type CamUnit,
} from './cam';
import { createObject } from './commands';
import { geometryFromContours, geometryFromRect } from './geometry';
import { corePlatform, setCorePlatform, type RasterImage } from './platform';
import { createInitialProject } from './store';
import { DEFAULT_LASER, type LaserAttr } from './types';
import { TestPlatform } from '../test/TestPlatform';

// 黑→白水平渐变栅格源（256×1，gray[x]=x），画布 100×1 mm。
function gradientUnit(): CamUnit {
  const width = 256;
  const gray = new Uint8Array(width);
  for (let x = 0; x < width; x += 1) gray[x] = x;
  const laser: LaserAttr = {
    ...DEFAULT_LASER,
    mode: 'raster',
    power: 100,
    speed: 600,
    repeat: 1,
    scanMode: 'uni',
    rasterLineInterval: 1,
  };
  return {
    worldGeometry: geometryFromContours([]),
    laser,
    sourceObjectId: 'obj_raster',
    raster: { width, height: 1, gray, worldRect: { x: 0, y: 0, width: 100, height: 1 } },
  };
}

describe('真 2.5D CAM — 逐像素功率 G-code', () => {
  it('buildPass raster 模式产出变功率扫描行', () => {
    const pass = buildPass(gradientUnit(), 0);
    expect(pass).not.toBeNull();
    expect(pass!.mode).toBe('raster');
    expect(pass!.rasterRows?.length).toBeGreaterThan(0);
    expect(pass!.rasterRows![0].segments.length).toBeGreaterThan(5);
  });

  it('raster 模式缺栅格源则跳过', () => {
    const unit = gradientUnit();
    delete unit.raster;
    expect(buildPass(unit, 0)).toBeNull();
  });

  it('G-code 一行内 S 随 X 单调变化（真/伪 2.5D 分水岭）', () => {
    const job = generateLaserJobFromUnits([gradientUnit()]);
    const gcode = laserJobToGcode(job);

    // 收集 (X, S) 对：每个 G0 X.. 后紧跟的 M3 S..。
    const pairs: Array<{ x: number; s: number }> = [];
    const gcodeLines = gcode.split('\n');
    for (let i = 0; i < gcodeLines.length - 1; i += 1) {
      const gx = gcodeLines[i].match(/^G0 X([\d.]+)/);
      const ms = gcodeLines[i + 1].match(/^M3 S(\d+)/);
      if (gx && ms) pairs.push({ x: Number(gx[1]), s: Number(ms[1]) });
    }
    expect(pairs.length).toBeGreaterThan(5);

    // S 随 X 单调递减（左黑高功率→右白低功率），且首尾差异显著（非单一标量）。
    const byX = [...pairs].sort((a, b) => a.x - b.x);
    for (let i = 1; i < byX.length; i += 1) {
      expect(byX[i].s).toBeLessThanOrEqual(byX[i - 1].s);
    }
    expect(byX[0].s).toBeGreaterThan(byX[byX.length - 1].s + 200); // S_MAX=1000，差异明显

    // 落样例佐证（spec 验收 6）。
    const dir = join(process.cwd(), 'docs/spec/v9-core-decouple-raster25d');
    mkdirSync(dir, { recursive: true });
    writeFileSync(join(dir, 'sample-raster.gcode'), gcode);
  });
});

class RasterTestPlatform extends TestPlatform {
  override async decodeImage(): Promise<RasterImage> {
    const width = 256;
    const rgba = new Uint8Array(width * 4);
    for (let x = 0; x < width; x += 1) {
      rgba[x * 4] = x;
      rgba[x * 4 + 1] = x;
      rgba[x * 4 + 2] = x;
      rgba[x * 4 + 3] = 255;
    }
    return { width, height: 1, rgba };
  }
}

describe('真 2.5D 位图资产链路', () => {
  it('extractCamUnitsWithRaster 从 sourceAssetId 解码灰度并生成 raster pass', async () => {
    const previous = corePlatform();
    setCorePlatform(new RasterTestPlatform());
    try {
      const project = createInitialProject();
      project.assets.set('asset_gradient', {
        id: 'asset_gradient',
        hash: 'gradient',
        name: 'gradient.png',
        mime: 'image/png',
        bytes: new Uint8Array(),
      });
      const object = createObject(geometryFromRect(0, 0, 100, 1), {
        laser: {
          ...DEFAULT_LASER,
          mode: 'raster',
          power: 100,
          speed: 600,
          rasterLineInterval: 1,
        },
      });
      object.sourceAssetId = 'asset_gradient';
      project.scene.objects.set(object.id, object);

      const units = await extractCamUnitsWithRaster(project);
      expect(units).toHaveLength(1);
      expect(units[0].raster).toMatchObject({
        width: 256,
        height: 1,
        worldRect: { x: 0, y: 0, width: 100, height: 1 },
      });
      expect(units[0].raster?.gray[0]).toBe(0);
      expect(units[0].raster?.gray[255]).toBe(255);

      const pass = buildPass(units[0], 0);
      expect(pass?.mode).toBe('raster');
      expect(pass?.rasterRows?.[0].segments.length).toBeGreaterThan(5);
    } finally {
      setCorePlatform(previous);
    }
  });
});
