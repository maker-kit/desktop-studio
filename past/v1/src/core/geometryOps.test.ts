import { beforeAll, describe, expect, it } from 'vitest';
import { booleanGeometry, initGeometryOps, offsetGeometry } from './geometryOps';
import { loadClipperBinary } from '../clipperBinary';
import { createObject } from './commands';
import { contourArea, geometryBounds, geometryFromCircle, geometryFromRect } from './geometry';
import type { Geometry2D } from './types';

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

describe('clipper2-wasm geometry ops', () => {
  beforeAll(async () => {
    await initGeometryOps(loadClipperBinary());
  });

  it('unions overlapping rectangles', () => {
    const a = createObject(geometryFromRect(0, 0, 10, 10), { transform });
    const b = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...transform, x: 5 } });
    const union = booleanGeometry([a, b], 'union');
    expect(areaOf(union)).toBeCloseTo(150, 1);
    expect(geometryBounds(union)).toEqual({ x: 0, y: 0, width: 15, height: 10 });
  });

  it('subtracts the second shape from the first', () => {
    const a = createObject(geometryFromRect(0, 0, 10, 10), { transform });
    const b = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...transform, x: 5 } });
    const difference = booleanGeometry([a, b], 'difference');
    expect(areaOf(difference)).toBeCloseTo(50, 1);
    expect(geometryBounds(difference)).toEqual({ x: 0, y: 0, width: 5, height: 10 });
  });

  it('intersects overlapping rectangles', () => {
    const a = createObject(geometryFromRect(0, 0, 10, 10), { transform });
    const b = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...transform, x: 5 } });
    const intersection = booleanGeometry([a, b], 'intersect');
    expect(areaOf(intersection)).toBeCloseTo(50, 1);
  });

  it('keeps holes when subtracting a smaller circle', () => {
    const outer = createObject(geometryFromCircle(0, 0, 5), { transform });
    const inner = createObject(geometryFromCircle(0, 0, 3), { transform });
    const holed = booleanGeometry([outer, inner], 'difference');
    expect(areaOf(holed)).toBeCloseTo(Math.PI * (25 - 9), 0);
    expect(holed.closed[0].holes).toHaveLength(1);
  });

  it('offsets a rectangle outward', () => {
    const offset = offsetGeometry(geometryFromRect(0, 0, 10, 10), 2);
    expect(geometryBounds(offset)).toEqual({ x: -2, y: -2, width: 14, height: 14 });
  });

  it('offsets a rectangle inward', () => {
    const offset = offsetGeometry(geometryFromRect(0, 0, 10, 10), -2);
    expect(geometryBounds(offset)).toEqual({ x: 2, y: 2, width: 6, height: 6 });
  });
});
