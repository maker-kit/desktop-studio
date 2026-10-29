import { describe, expect, it } from 'vitest';
import { anchorFor, computeResize, MIN_SCALE, type HandleCorner } from './resizeMath';
import type { Rect, Transform } from '../../../core/types';

// 基准：局部几何 bounds 0..10，transform 平移到 (100,100)、scale 1 → 世界 bounds {100,100,10,10}。
const baseTransform: Transform = { x: 100, y: 100, scaleX: 1, scaleY: 1, rotation: 0 };
const baseBounds: Rect = { x: 100, y: 100, width: 10, height: 10 };

/** 由 transform + 世界 bounds 还原某角缩放后的世界坐标，验证锚点不变。 */
function worldAnchorAfter(corner: HandleCorner, result: { scaleX: number; scaleY: number; x: number; y: number }) {
  const anchor = anchorFor(corner, baseBounds);
  const localX = (anchor.x - baseTransform.x) / baseTransform.scaleX;
  const localY = (anchor.y - baseTransform.y) / baseTransform.scaleY;
  return { x: localX * result.scaleX + result.x, y: localY * result.scaleY + result.y };
}

describe('anchorFor', () => {
  it('returns the opposite corner', () => {
    expect(anchorFor('br', baseBounds)).toEqual({ x: 100, y: 100 });
    expect(anchorFor('tl', baseBounds)).toEqual({ x: 110, y: 110 });
    expect(anchorFor('tr', baseBounds)).toEqual({ x: 100, y: 110 });
    expect(anchorFor('bl', baseBounds)).toEqual({ x: 110, y: 100 });
  });
});

describe('computeResize — corner scaling', () => {
  it('br: dragging to double size doubles scale, top-left anchor stays put', () => {
    const r = computeResize({ corner: 'br', pointer: { x: 120, y: 120 }, transform: baseTransform, worldBounds: baseBounds, shift: false });
    expect(r.scaleX).toBeCloseTo(2, 6);
    expect(r.scaleY).toBeCloseTo(2, 6);
    expect(worldAnchorAfter('br', r)).toEqual({ x: 100, y: 100 });
  });

  it('tl: dragging keeps the bottom-right anchor fixed', () => {
    const r = computeResize({ corner: 'tl', pointer: { x: 90, y: 90 }, transform: baseTransform, worldBounds: baseBounds, shift: false });
    // 新宽 = |90 - 110| = 20 → scale 2。
    expect(r.scaleX).toBeCloseTo(2, 6);
    const anchor = worldAnchorAfter('tl', r);
    expect(anchor.x).toBeCloseTo(110, 6);
    expect(anchor.y).toBeCloseTo(110, 6);
  });

  it('tr / bl anchors stay fixed too', () => {
    const tr = computeResize({ corner: 'tr', pointer: { x: 115, y: 95 }, transform: baseTransform, worldBounds: baseBounds, shift: false });
    const trAnchor = worldAnchorAfter('tr', tr);
    expect(trAnchor.x).toBeCloseTo(100, 6);
    expect(trAnchor.y).toBeCloseTo(110, 6);

    const bl = computeResize({ corner: 'bl', pointer: { x: 95, y: 115 }, transform: baseTransform, worldBounds: baseBounds, shift: false });
    const blAnchor = worldAnchorAfter('bl', bl);
    expect(blAnchor.x).toBeCloseTo(110, 6);
    expect(blAnchor.y).toBeCloseTo(100, 6);
  });

  it('respects a non-unit starting scale (ratio multiplies existing scale)', () => {
    const t: Transform = { ...baseTransform, scaleX: 3, scaleY: 3 };
    // 世界 bounds 仍 10 宽（测试给定），拖到双倍 → scale 3*2=6。
    const r = computeResize({ corner: 'br', pointer: { x: 120, y: 120 }, transform: t, worldBounds: baseBounds, shift: false });
    expect(r.scaleX).toBeCloseTo(6, 6);
    expect(r.scaleY).toBeCloseTo(6, 6);
  });
});

describe('computeResize — Shift equal ratio', () => {
  it('locks aspect ratio to the larger ratio', () => {
    // 宽拉到 2x（120），高拉到 1.5x（115）→ 等比取 2x。
    const r = computeResize({ corner: 'br', pointer: { x: 120, y: 115 }, transform: baseTransform, worldBounds: baseBounds, shift: true });
    expect(r.scaleX).toBeCloseTo(2, 6);
    expect(r.scaleY).toBeCloseTo(2, 6);
    // 锚点 tl 仍不动。
    expect(worldAnchorAfter('br', r)).toEqual({ x: 100, y: 100 });
  });
});

describe('computeResize — lower bound protection', () => {
  it('does not shrink below MIN_SCALE', () => {
    // 指针几乎贴在锚点 → 极小宽高。
    const r = computeResize({ corner: 'br', pointer: { x: 100.0001, y: 100.0001 }, transform: baseTransform, worldBounds: baseBounds, shift: false });
    expect(r.scaleX).toBeGreaterThanOrEqual(MIN_SCALE);
    expect(r.scaleY).toBeGreaterThanOrEqual(MIN_SCALE);
  });

  it('keeps original scale sign', () => {
    const t: Transform = { ...baseTransform, scaleX: -1 };
    const r = computeResize({ corner: 'br', pointer: { x: 100.0001, y: 120 }, transform: t, worldBounds: baseBounds, shift: false });
    expect(r.scaleX).toBeLessThan(0);
    expect(Math.abs(r.scaleX)).toBeGreaterThanOrEqual(MIN_SCALE);
  });
});

describe('computeResize — degenerate bounds', () => {
  it('leaves a zero-width axis scale unchanged', () => {
    const lineBounds: Rect = { x: 100, y: 100, width: 0, height: 10 };
    const r = computeResize({ corner: 'br', pointer: { x: 120, y: 120 }, transform: baseTransform, worldBounds: lineBounds, shift: false });
    expect(r.scaleX).toBeCloseTo(1, 6); // 宽为 0，x 方向不缩放
    expect(r.scaleY).toBeCloseTo(2, 6);
  });
});
