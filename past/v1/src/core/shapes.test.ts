import { beforeAll, describe, expect, it } from 'vitest';
import { generateLaserJob } from './cam';
import { createObject } from './commands';
import { initGeometryOps } from './geometryOps';
import { loadClipperBinary } from '../clipperBinary';
import { line, regularPolygon, star } from './shapes';
import { createInitialProject } from './store';
import { DEFAULT_LASER } from './types';

beforeAll(async () => {
  await initGeometryOps(loadClipperBinary());
});

describe('R13 basic shapes', () => {
  it('builds a closed pentagon, a closed 5-point star and an open line', () => {
    expect(regularPolygon(5, 20).closed[0].contour).toHaveLength(5);
    expect(star(5, 20, 8).closed[0].contour).toHaveLength(10);
    const segment = line({ x: 0, y: 0 }, { x: 30, y: 40 });
    expect(segment.closed).toHaveLength(0);
    expect(segment.open).toEqual([[{ x: 0, y: 0 }, { x: 30, y: 40 }]]);
  });

  it('produces geometry the CAM can cut', () => {
    const project = createInitialProject();
    for (const geometry of [regularPolygon(6, 15), star(5, 15, 6), line({ x: 0, y: 0 }, { x: 20, y: 0 })]) {
      const object = createObject(geometry, {
        transform: { x: 100, y: 100, scaleX: 1, scaleY: 1, rotation: 0 },
        laser: { ...DEFAULT_LASER, mode: 'cut' },
      });
      project.scene.objects.set(object.id, object);
    }
    const passes = generateLaserJob(project).passes;
    expect(passes).toHaveLength(3);
    expect(passes.every((pass) => pass.paths.length > 0)).toBe(true);
  });
});
