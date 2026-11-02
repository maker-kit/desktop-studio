import { describe, expect, it } from 'vitest';
import { createObject } from './commands';
import { geometryFromRect } from './geometry';
import { preflight } from './preflight';
import { createInitialProject } from './store';
import { DEFAULT_LASER, type LaserAttr, type ProjectState } from './types';

const transform = { x: 0, y: 0, scaleX: 1, scaleY: 1, rotation: 0 };

function rect(x: number, y: number, size: number, laser?: Partial<LaserAttr>) {
  return createObject(geometryFromRect(x, y, size, size), {
    transform,
    laser: laser ? { ...DEFAULT_LASER, ...laser } : undefined,
  });
}

function project(...objects: ReturnType<typeof rect>[]): ProjectState {
  const state = createInitialProject();
  for (const object of objects) state.scene.objects.set(object.id, object);
  return state;
}

const kinds = (state: ProjectState) => preflight(state).issues.map((issue) => issue.kind);

describe('preflight (R1 + C1)', () => {
  it('flags objects that silently fall back to the default parameters', () => {
    const bare = rect(10, 10, 10);
    const report = preflight(project(bare));
    expect(report.issues).toEqual([
      { kind: 'implicit-params', objectIds: [bare.id], groupKey: report.groups[0].key },
    ]);
    expect(report.groups[0].implicit).toBe(true);
    expect(report.groups[0].mode).toBe(DEFAULT_LASER.mode);
  });

  it('reports nothing when every object has explicit parameters inside the canvas', () => {
    expect(kinds(project(rect(10, 10, 10, { mode: 'cut', power: 60 })))).toEqual([]);
  });

  it('treats a layer-level laser as explicit', () => {
    const state = project(rect(10, 10, 10));
    state.scene.layers[0].laser = { ...DEFAULT_LASER, mode: 'engrave' };
    expect(kinds(state)).toEqual([]);
  });

  it('groups objects with identical process parameters together', () => {
    const a = rect(10, 10, 10, { mode: 'cut', power: 60, speed: 600 });
    const b = rect(40, 10, 10, { mode: 'cut', power: 60, speed: 600 });
    const c = rect(70, 10, 10, { mode: 'engrave', power: 30 });
    const { groups } = preflight(project(a, b, c));
    expect(groups.map((group) => group.objectIds)).toEqual([[a.id, b.id], [c.id]]);
  });

  it('detects objects fully inside, partly outside and fully outside the canvas', () => {
    const inside = rect(10, 10, 10, { mode: 'cut' });
    const partial = rect(395, 10, 10, { mode: 'cut' });
    const outside = rect(-50, -50, 10, { mode: 'cut' });
    const report = preflight(project(inside, partial, outside));
    expect(report.issues).toEqual([{ kind: 'out-of-bounds', objectIds: [partial.id, outside.id] }]);
  });

  it('skips hidden layers and reports when nothing will be output', () => {
    const state = project(rect(10, 10, 10));
    state.scene.layers[0].visible = false;
    expect(kinds(state)).toEqual(['nothing-to-output']);
  });

  it('reports out-of-range stored power and groups by the clamped value', () => {
    const hot = rect(10, 10, 10, { mode: 'cut', power: 150 });
    const report = preflight(project(hot));
    expect(report.groups[0].power).toBe(100);
    expect(report.issues).toEqual([{ kind: 'power-clamped', objectIds: [hot.id] }]);
  });
});
