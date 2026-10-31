import { beforeAll, describe, expect, it } from 'vitest';
import { booleanGeometries, booleanGeometry, initGeometryOps, offsetGeometry } from '../core/geometryOps';
import { loadClipperBinary } from '../clipperBinary';
import { createObject } from '../core/commands';
import { contourArea, geometryBounds, geometryFromRect, transformGeometry } from '../core/geometry';
import type { Geometry2D } from '../core/types';
import { computeClient, runBoolean, runOffset } from './workerClient';

function areaOf(geometry: Geometry2D): number {
  let total = 0;
  const visit = (node: Geometry2D['closed'][number], sign: number) => {
    total += sign * Math.abs(contourArea(node.contour));
    for (const hole of node.holes) visit(hole, -sign);
  };
  for (const node of geometry.closed) visit(node, 1);
  return total;
}

const transform = { x: 0, y: 0, scaleX: 1, scaleY: 1, rotation: 0 };

describe('compute worker client', () => {
  beforeAll(async () => {
    await initGeometryOps(loadClipperBinary());
  });

  it('falls back to main thread when Worker is unavailable (jsdom/node)', async () => {
    // 单测环境没有可用的模块 Worker：首个 run 触发 fallback，client 标记 degraded。
    const rect = geometryFromRect(0, 0, 10, 10);
    await runOffset(rect, 1);
    expect(computeClient.isDegraded).toBe(true);
  });

  it('offset via client equals direct offsetGeometry', async () => {
    const rect = geometryFromRect(0, 0, 10, 10);
    const viaClient = await runOffset(rect, 2);
    const direct = offsetGeometry(rect, 2);
    expect(geometryBounds(viaClient)).toEqual(geometryBounds(direct));
    expect(geometryBounds(viaClient)).toEqual({ x: -2, y: -2, width: 14, height: 14 });
  });

  it('boolean union via client equals direct booleanGeometry', async () => {
    const a = createObject(geometryFromRect(0, 0, 10, 10), { transform });
    const b = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...transform, x: 5 } });
    const worldGeometries = [a, b].map((o) => transformGeometry(o.geometry, o.transform));

    const viaClient = await runBoolean(worldGeometries, 'union');
    const direct = booleanGeometry([a, b], 'union');

    expect(areaOf(viaClient)).toBeCloseTo(areaOf(direct), 1);
    expect(areaOf(viaClient)).toBeCloseTo(150, 1);
    expect(geometryBounds(viaClient)).toEqual({ x: 0, y: 0, width: 15, height: 10 });
  });

  it('boolean difference via client keeps correct area', async () => {
    const a = createObject(geometryFromRect(0, 0, 10, 10), { transform });
    const b = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...transform, x: 5 } });
    const worldGeometries = [a, b].map((o) => transformGeometry(o.geometry, o.transform));
    const viaClient = await runBoolean(worldGeometries, 'difference');
    expect(areaOf(viaClient)).toBeCloseTo(50, 1);
  });
});

describe('cam via client equals direct generateLaserJob', () => {
  beforeAll(async () => {
    await initGeometryOps(loadClipperBinary());
  });

  it('same passes as generateLaserJob (fallback path)', async () => {
    const { createInitialProject } = await import('../core/store');
    const { AddObjectsCommand } = await import('../core/commands');
    const { extractCamUnits, generateLaserJob } = await import('../core/cam');
    const { runCam } = await import('./workerClient');

    const project = createInitialProject();
    const rect = createObject(geometryFromRect(0, 0, 20, 10), { transform });
    new AddObjectsCommand([rect]).apply(project);

    const viaClient = await runCam(extractCamUnits(project));
    const direct = generateLaserJob(project);

    expect(viaClient.passes.length).toBe(direct.passes.length);
    expect(viaClient.passes[0]?.mode).toBe(direct.passes[0]?.mode);
    expect(viaClient.passes[0]?.paths.length).toBe(direct.passes[0]?.paths.length);
  });
});

describe('booleanGeometries pure-data entry equals object entry', () => {
  beforeAll(async () => {
    await initGeometryOps(loadClipperBinary());
  });

  it('same result as booleanGeometry (object入口) for union', () => {
    const a = createObject(geometryFromRect(0, 0, 10, 10), { transform });
    const b = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...transform, x: 5 } });
    const viaData = booleanGeometries([a, b].map((o) => transformGeometry(o.geometry, o.transform)), 'union');
    const viaObjects = booleanGeometry([a, b], 'union');
    expect(areaOf(viaData)).toBeCloseTo(areaOf(viaObjects), 3);
  });
});
