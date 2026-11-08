import { afterEach, describe, expect, it } from 'vitest';
import { applyImageAdjust, isIdentityAdjust } from './imageOps';
import { ditherJarvis, rgbaToGray } from './raster';
import { parseBitmap, traceBitmapObject } from './loaders/bitmap';
import { extractCamUnitsWithRaster, generateLaserJobFromUnits } from './cam';
import { addAsset } from './assets';
import { ImportCommand, createObject } from './commands';
import { SetImageAdjustCommand } from './jobCommands';
import { geometryBounds, geometryFromRect, transformGeometry } from './geometry';
import { corePlatform, setCorePlatform, type CorePlatform, type RasterImage } from './platform';
import { SceneStore } from './store';
import { TestPlatform } from '../test/TestPlatform';

// 4×2 像素：左半黑、右半白。
const IMAGE: RasterImage = {
  width: 4,
  height: 2,
  rgba: new Uint8Array([
    0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255,
  ]),
};

class BitmapPlatform extends TestPlatform {
  override async decodeImage(): Promise<RasterImage> {
    return { ...IMAGE, rgba: IMAGE.rgba.slice() };
  }

  override async traceBitmap(): Promise<string> {
    // 像素坐标下 (0,0)-(2,2) 的黑块 + 一块应被剔除的白底。
    return '<svg xmlns="http://www.w3.org/2000/svg" width="4" height="2"><path d="M0 0H4V2H0Z" fill="#ffffff"/><path d="M0 0H2V2H0Z" fill="#000000"/></svg>';
  }
}

let previous: CorePlatform | null = null;
function usePlatform() {
  previous = corePlatform();
  setCorePlatform(new BitmapPlatform());
}
afterEach(() => {
  if (previous) setCorePlatform(previous);
  previous = null;
});

describe('R9d pixel ops', () => {
  it('saturation −100 removes color, temperature warms, tint shifts green, opacity scales alpha', () => {
    const red = new Uint8Array([200, 40, 40, 200]);
    const gray = applyImageAdjust(red, { saturation: -100 });
    expect(gray[0]).toBe(gray[1]);
    const warm = applyImageAdjust(new Uint8Array([100, 100, 100, 255]), { temperature: 50 });
    expect(warm[0]).toBeGreaterThan(100);
    expect(warm[2]).toBeLessThan(100);
    expect(applyImageAdjust(new Uint8Array([100, 100, 100, 255]), { tint: 50 })[1]).toBeLessThan(100);
    expect(applyImageAdjust(red, { opacity: 50 })[3]).toBe(100);
  });

  it('sharpness: negative blurs an edge, positive steepens it; zero values are identity', () => {
    const edge = IMAGE.rgba;
    const blurred = applyImageAdjust(edge, { sharpness: -100 }, 4);
    expect(blurred[4]).toBeGreaterThan(0);
    const sharp = applyImageAdjust(new Uint8Array([60, 60, 60, 255, 200, 200, 200, 255]), { sharpness: 100 }, 2);
    expect(sharp[0]).toBeLessThan(60);
    expect(isIdentityAdjust({ brightness: 0, opacity: 100 })).toBe(true);
    expect(isIdentityAdjust({ sharpness: -20 })).toBe(false);
  });

  it('composites alpha over white when converting to gray', () => {
    expect([...rgbaToGray(new Uint8Array([0, 0, 0, 0, 0, 0, 0, 128]), 2, 1)]).toEqual([255, 127]);
  });
});

describe('R9f Jarvis dithering', () => {
  it('outputs only black and white and keeps mid-gray density near 50%', () => {
    const size = 32;
    const out = ditherJarvis(new Uint8Array(size * size).fill(128), size, size);
    expect(new Set(out)).toEqual(new Set([0, 255]));
    const dark = out.filter((value) => value === 0).length / out.length;
    expect(dark).toBeGreaterThan(0.4);
    expect(dark).toBeLessThan(0.6);
  });
});

describe('D2 bitmap objects', () => {
  it('imports as one image-engraving object sized at 0.1 mm per pixel, linked to its asset', async () => {
    usePlatform();
    const fragment = await parseBitmap(new Uint8Array([1]), 'image/png', 'pic.png', 'asset_x');
    expect(fragment.objects).toHaveLength(1);
    const [object] = fragment.objects;
    expect(object.sourceAssetId).toBe('asset_x');
    expect(object.laser?.mode).toBe('raster');
    const bounds = geometryBounds(object.geometry);
    expect(bounds.width).toBeCloseTo(0.4);
    expect(bounds.height).toBeCloseTo(0.2);
  });

  it('traces into vectors placed over the bitmap, including its scale and rotation', async () => {
    usePlatform();
    const bitmap = createObject(geometryFromRect(0, 0, 40, 20), {
      transform: { x: 100, y: 50, scaleX: 2, scaleY: 2, rotation: 0 },
    });
    const traced = await traceBitmapObject(bitmap, new Uint8Array([1]), 'image/png', 4);
    expect(traced).toHaveLength(1);
    const world = geometryBounds(transformGeometry(traced[0].geometry, traced[0].transform));
    // 黑块 = 左半 2×2 像素 → 局部 20×20 mm → ×2 = 世界 40×40，左上角在 (100,50)。
    expect([world.x, world.y, world.width, world.height].map((value) => Math.round(value))).toEqual([100, 50, 40, 40]);
  });

  it('applies the object image adjustment before raster CAM, undoably', async () => {
    usePlatform();
    const store = new SceneStore();
    const asset = addAsset(store.project, 'pic.png', new Uint8Array([1, 2, 3]), 'image/png');
    const fragment = await parseBitmap(asset.bytes, asset.mime, asset.name, asset.id);
    const [object] = fragment.objects;
    object.geometry = geometryFromRect(0, 0, 4, 2);
    object.laser = { ...object.laser!, rasterLineInterval: 1 };
    store.execute(new ImportCommand(fragment.objects, asset));

    const firstX = async () => {
      const job = generateLaserJobFromUnits(await extractCamUnitsWithRaster(store.project));
      return job.passes[0].rasterRows![0].segments.map((segment) => Math.min(segment.x0, segment.x1));
    };
    expect(await firstX()).toEqual([object.transform.x]);
    store.execute(new SetImageAdjustCommand(object.id, { invert: true }));
    expect(await firstX()).toEqual([object.transform.x + 2]);
    store.undo();
    expect(store.scene.objects.get(object.id)!.imageAdjust).toBeUndefined();
  });
});

describe('8.4 v2 project compatibility', () => {
  it('keeps traced vectors from old projects as plain shapes even though they carry sourceAssetId', async () => {
    const { isBitmapObject } = await import('./types');
    const { loadCavo, saveCavo } = await import('./project');
    const store = new SceneStore();
    const legacy = createObject(geometryFromRect(0, 0, 5, 5));
    legacy.sourceAssetId = 'asset_old';
    store.project.scene.objects.set(legacy.id, legacy);
    const loaded = loadCavo(saveCavo(store.project)).project.scene.objects.get(legacy.id)!;
    expect(loaded.sourceAssetId).toBe('asset_old');
    expect(isBitmapObject(loaded)).toBe(false);

    usePlatform();
    const [fresh] = (await parseBitmap(new Uint8Array([1]), 'image/png', 'pic.png', 'asset_new')).objects;
    expect(isBitmapObject(fresh)).toBe(true);
    expect(isBitmapObject((await parseBitmap(new Uint8Array([1]), 'image/png', 'pic.png')).objects[0])).toBe(false);
  });
});
