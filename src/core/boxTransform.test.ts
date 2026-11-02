import { describe, expect, it } from 'vitest';
import { createObject } from './commands';
import { contourArea, geometryFromContours, geometryFromRect } from './geometry';
import { fitTransformToBox, mirrorGeometry, worldBounds } from './boxTransform';

const base = { x: 5, y: 7, scaleX: 1, scaleY: 1, rotation: 0 };

describe('R7 box editing', () => {
  it('sets width and height in mm while keeping the top-left corner', () => {
    const object = createObject(geometryFromRect(10, 10, 20, 10), { transform: { ...base } });
    const before = worldBounds(object);
    const next = fitTransformToBox(object, { width: 40, height: 5 });
    const after = worldBounds({ ...object, transform: next });
    expect(after.width).toBeCloseTo(40);
    expect(after.height).toBeCloseTo(5);
    expect(after.x).toBeCloseTo(before.x);
    expect(after.y).toBeCloseTo(before.y);
  });

  it('moves the box to an absolute position without changing size', () => {
    const object = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...base, scaleX: 2 } });
    const next = fitTransformToBox(object, { x: 100, y: 50 });
    const after = worldBounds({ ...object, transform: next });
    expect([after.x, after.y, after.width, after.height]).toEqual([100, 50, 20, 10]);
  });

  it('ignores non-positive sizes and never collapses the scale', () => {
    const object = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...base } });
    expect(fitTransformToBox(object, { width: 0 }).scaleX).toBe(1);
    expect(fitTransformToBox(object, { width: 0.0001 }).scaleX).toBeGreaterThanOrEqual(0.05);
  });
});

describe('R7 flip', () => {
  const triangle = [{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 0, y: 4 }];

  it('mirrors in place, keeps the winding and restores after two flips', () => {
    const geometry = geometryFromContours([triangle]);
    const flipped = mirrorGeometry(geometry, 'horizontal');
    expect(flipped.closed[0].contour.map((p) => p.x).sort((a, b) => a - b)).toEqual([0, 10, 10]);
    expect(Math.sign(contourArea(flipped.closed[0].contour))).toBe(Math.sign(contourArea(triangle)));
    const twice = mirrorGeometry(flipped, 'horizontal');
    expect(new Set(twice.closed[0].contour.map((p) => `${p.x},${p.y}`))).toEqual(new Set(triangle.map((p) => `${p.x},${p.y}`)));
    const vertical = mirrorGeometry(geometry, 'vertical');
    expect(vertical.closed[0].contour.map((p) => p.y).sort((a, b) => a - b)).toEqual([0, 4, 4]);
  });
});
