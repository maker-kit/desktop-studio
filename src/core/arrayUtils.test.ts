import { describe, expect, it } from 'vitest';
import { measureDistance, radialArrayCopies, squareArrayCopies } from './arrayUtils';
import { AddObjectsCommand, createObject } from './commands';
import { geometryFromRect } from './geometry';
import { createInitialProject } from './store';
import { DEFAULT_TRANSFORM, type SceneObject } from './types';

function rect(x = 100, y = 100): SceneObject {
  return createObject(geometryFromRect(0, 0, 10, 10), {
    name: 'Rect',
    transform: { ...DEFAULT_TRANSFORM, x, y },
  });
}

describe('squareArrayCopies', () => {
  it('produces rows*cols - 1 copies (original kept in place)', () => {
    const copies = squareArrayCopies([rect()], { rows: 2, cols: 3, gapX: 20, gapY: 15 });
    expect(copies).toHaveLength(5);
  });

  it('offsets copies by gap per row/col', () => {
    const copies = squareArrayCopies([rect(100, 100)], { rows: 2, cols: 2, gapX: 20, gapY: 15 });
    const positions = copies.map((c) => ({ x: c.transform.x, y: c.transform.y })).sort((a, b) => a.y - b.y || a.x - b.x);
    expect(positions).toEqual([
      { x: 120, y: 100 }, // row0 col1
      { x: 100, y: 115 }, // row1 col0
      { x: 120, y: 115 }, // row1 col1
    ]);
  });

  it('treats rows/cols < 1 as 1 (no copies for 1x1)', () => {
    expect(squareArrayCopies([rect()], { rows: 1, cols: 1, gapX: 10, gapY: 10 })).toHaveLength(0);
    expect(squareArrayCopies([rect()], { rows: 0, cols: 0, gapX: 10, gapY: 10 })).toHaveLength(0);
  });

  it('assigns fresh ids to every copy', () => {
    const src = rect();
    const copies = squareArrayCopies([src], { rows: 1, cols: 3, gapX: 10, gapY: 0 });
    const ids = new Set(copies.map((c) => c.id));
    expect(ids.size).toBe(copies.length);
    expect([...ids]).not.toContain(src.id);
  });
});

describe('radialArrayCopies', () => {
  it('produces count - 1 copies around the center', () => {
    const copies = radialArrayCopies([rect(0, 0)], { count: 6, radius: 50, center: { x: 0, y: 0 } });
    expect(copies).toHaveLength(5);
    for (const copy of copies) {
      expect(Math.hypot(copy.transform.x, copy.transform.y)).toBeCloseTo(50, 6);
    }
  });

  it('spaces copies evenly by angle', () => {
    const copies = radialArrayCopies([rect(10, 0)], { count: 4, radius: 10, center: { x: 0, y: 0 } });
    // base angle 0, step 90°, copies at 90/180/270°.
    const angles = copies.map((c) => (Math.atan2(c.transform.y, c.transform.x) * 180) / Math.PI).map((a) => (a + 360) % 360).sort((a, b) => a - b);
    expect(angles.map((a) => Math.round(a))).toEqual([90, 180, 270]);
  });

  it('is empty for count < 2', () => {
    expect(radialArrayCopies([rect()], { count: 1, radius: 10 })).toHaveLength(0);
  });

  it('rotates copies when rotateToCenter is set', () => {
    const copies = radialArrayCopies([rect(10, 0)], { count: 4, radius: 10, center: { x: 0, y: 0 }, rotateToCenter: true });
    expect(copies[0].transform.rotation).toBeCloseTo(90, 6);
  });
});

describe('array copies through AddObjectsCommand', () => {
  it('adds all copies atomically and reverts in one undo', () => {
    const project = createInitialProject();
    const src = rect();
    project.scene.objects.set(src.id, src);
    const copies = squareArrayCopies([src], { rows: 3, cols: 3, gapX: 20, gapY: 20 });
    const command = new AddObjectsCommand(copies, 'Square array');
    command.apply(project);
    expect(project.scene.objects.size).toBe(1 + copies.length);
    command.invert().apply(project);
    expect(project.scene.objects.size).toBe(1);
    expect(project.scene.objects.has(src.id)).toBe(true);
  });
});

describe('measureDistance', () => {
  it('returns euclidean distance in mm', () => {
    expect(measureDistance({ x: 0, y: 0 }, { x: 3, y: 4 })).toBe(5);
    expect(measureDistance({ x: 1, y: 1 }, { x: 1, y: 1 })).toBe(0);
  });
});
