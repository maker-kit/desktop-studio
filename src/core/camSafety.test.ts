import { beforeAll, describe, expect, it } from 'vitest';
import { generateLaserJob, laserJobToGcode, S_MAX } from './cam';
import { initGeometryOps } from './geometryOps';
import { loadClipperBinary } from '../clipperBinary';
import { createObject } from './commands';
import { geometryFromContours, geometryFromRect } from './geometry';
import { clampPower } from './laserLimits';
import { createInitialProject } from './store';
import { DEFAULT_LASER, type LaserAttr, type Point, type ProjectState } from './types';

const transform = { x: 0, y: 0, scaleX: 1, scaleY: 1, rotation: 0 };

beforeAll(async () => {
  await initGeometryOps(loadClipperBinary());
});

function rect(x: number, y: number, size: number, laser: Partial<LaserAttr>, name: string) {
  const object = createObject(geometryFromRect(x, y, size, size), {
    transform,
    laser: { ...DEFAULT_LASER, ...laser },
  });
  object.name = name;
  return object;
}

function project(...objects: ReturnType<typeof rect>[]): ProjectState {
  const state = createInitialProject();
  for (const object of objects) state.scene.objects.set(object.id, object);
  return state;
}

function sValues(gcode: string): number[] {
  return [...gcode.matchAll(/M3 S(\d+)/g)].map((match) => Number(match[1]));
}

function width(path: Point[]): number {
  const xs = path.map((point) => point.x);
  return Math.max(...xs) - Math.min(...xs);
}

describe('R2 power limits', () => {
  it('clamps to 0–100 and treats non-numbers as 0', () => {
    expect(clampPower(150)).toBe(100);
    expect(clampPower(-5)).toBe(0);
    expect(clampPower(42.5)).toBe(42.5);
    expect(clampPower(Number.NaN)).toBe(0);
  });

  it('never emits an S value above S_MAX, even for out-of-range stored power', () => {
    const state = project(
      rect(0, 0, 10, { mode: 'cut', power: 150 }, 'cut'),
      rect(20, 0, 10, { mode: 'engrave', power: 400, grayscale: 100 }, 'fill'),
    );
    const job = generateLaserJob(state);
    expect(job.passes.every((pass) => pass.power <= 100)).toBe(true);
    const values = sValues(laserJobToGcode(job));
    expect(values.length).toBeGreaterThan(0);
    expect(Math.max(...values)).toBeLessThanOrEqual(S_MAX);
  });
});

describe('C2 processing order', () => {
  it('engraves before cutting and cuts inner shapes before the outer frame', () => {
    // 插入顺序故意打乱：外框切割 → 内部雕刻 → 内孔切割。
    const state = project(
      rect(0, 0, 100, { mode: 'cut' }, 'outer'),
      rect(20, 20, 20, { mode: 'engrave' }, 'engrave'),
      rect(60, 60, 10, { mode: 'cut' }, 'hole'),
    );
    const names = generateLaserJob(state).passes.map(
      (pass) => state.scene.objects.get(pass.sourceObjectIds[0])!.name,
    );
    expect(names).toEqual(['engrave', 'hole', 'outer']);
  });

  it('orders three nested cut levels innermost first and keeps unrelated cuts in insertion order', () => {
    const state = project(
      rect(0, 0, 100, { mode: 'cut' }, 'level0'),
      rect(200, 0, 10, { mode: 'cut' }, 'apart-a'),
      rect(10, 10, 60, { mode: 'cut' }, 'level1'),
      rect(20, 20, 20, { mode: 'cut' }, 'level2'),
      rect(220, 0, 10, { mode: 'cut' }, 'apart-b'),
    );
    const names = generateLaserJob(state).passes.map(
      (pass) => state.scene.objects.get(pass.sourceObjectIds[0])!.name,
    );
    expect(names).toEqual(['level2', 'level1', 'level0', 'apart-a', 'apart-b']);
  });

  it('cuts the hole of a single object before its outline', () => {
    const square = (x: number, size: number): Point[] => [
      { x, y: x },
      { x: x + size, y: x },
      { x: x + size, y: x + size },
      { x, y: x + size },
    ];
    const framed = createObject(geometryFromContours([square(0, 100), square(40, 20)]), {
      transform,
      laser: { ...DEFAULT_LASER, mode: 'cut' },
    });
    const state = createInitialProject();
    state.scene.objects.set(framed.id, framed);
    const paths = generateLaserJob(state).passes[0].paths;
    expect(paths).toHaveLength(2);
    expect(width(paths[0])).toBeCloseTo(20);
    expect(width(paths[1])).toBeCloseTo(100);
  });
});

describe('R10 engraving density (D3)', () => {
  it('keeps the historical spacing when unset and follows rasterLineInterval when set', async () => {
    const { lineInterval } = await import('./laserLimits');
    expect(lineInterval({ mode: 'engrave' })).toBe(0.6);
    expect(lineInterval({ mode: 'depth' })).toBe(1.0);
    expect(lineInterval({ mode: 'raster' })).toBe(0.1);
    const lines = (interval?: number) =>
      generateLaserJob(project(rect(0, 0, 30, { mode: 'engrave', rasterLineInterval: interval }, 'f'))).passes[0].paths.length;
    const base = lines(undefined);
    expect(lines(0.6)).toBe(base);
    expect(lines(0.3) / base).toBeCloseTo(2, 0);
  });
});
