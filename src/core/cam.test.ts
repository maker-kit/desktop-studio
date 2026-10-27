import { describe, expect, it } from 'vitest';
import { generateLaserJob, laserJobToGcode } from './cam';
import { createObject, resolvedLaser } from './commands';
import { geometryFromRect } from './geometry';
import { createInitialProject } from './store';
import { DEFAULT_LASER, type LaserAttr, type ProjectState, type SceneObject } from './types';

const transform = { x: 0, y: 0, scaleX: 1, scaleY: 1, rotation: 0 };

function projectWith(object: SceneObject, layerLaser?: Partial<LaserAttr>): ProjectState {
  const project = createInitialProject();
  if (layerLaser) project.scene.layers[0].laser = { ...DEFAULT_LASER, ...layerLaser };
  project.scene.objects.set(object.id, object);
  return project;
}

function square(laser?: Partial<LaserAttr>): SceneObject {
  return createObject(geometryFromRect(0, 0, 10, 10), { transform, laser: laser ? { ...DEFAULT_LASER, ...laser } : undefined });
}

describe('laser attribute inheritance', () => {
  it('falls back to defaults when neither object nor layer override', () => {
    const project = projectWith(square());
    expect(resolvedLaser(project, project.scene.objects.get([...project.scene.objects.keys()][0])!)).toEqual(DEFAULT_LASER);
  });

  it('layer overrides defaults', () => {
    const project = projectWith(square(), { power: 40, speed: 900 });
    const object = project.scene.objects.get([...project.scene.objects.keys()][0])!;
    const resolved = resolvedLaser(project, object);
    expect(resolved.power).toBe(40);
    expect(resolved.speed).toBe(900);
  });

  it('object overrides layer', () => {
    const project = projectWith(square({ power: 80 }), { power: 40 });
    const object = project.scene.objects.get([...project.scene.objects.keys()][0])!;
    expect(resolvedLaser(project, object).power).toBe(80);
  });
});

describe('LaserJob generation', () => {
  it('creates a cut pass from closed geometry', () => {
    const project = projectWith(square({ mode: 'cut', power: 65, speed: 1200 }));
    const job = generateLaserJob(project);
    expect(job.passes).toHaveLength(1);
    expect(job.passes[0].mode).toBe('cut');
    expect(job.passes[0].paths.length).toBeGreaterThan(0);
    expect(job.passes[0].sourceObjectIds).toHaveLength(1);
  });

  it('creates a hatched engrave pass', () => {
    const project = projectWith(square({ mode: 'engrave', power: 50 }));
    const job = generateLaserJob(project);
    expect(job.passes[0].mode).toBe('engrave');
    expect(job.passes[0].paths.length).toBeGreaterThan(1);
  });

  it('maps 2.5D depth to repeat passes and scales power by grayscale', () => {
    const project = projectWith(square({ mode: 'depth', power: 80, speed: 900, depth: 0.5, grayscale: 50 }));
    const job = generateLaserJob(project);
    expect(job.passes[0].repeat).toBe(5);
    expect(job.passes[0].power).toBe(40);
    expect(job.passes[0].depth).toBe(0.5);
  });

  it('skips hidden layers', () => {
    const project = projectWith(square());
    project.scene.layers[0].visible = false;
    expect(generateLaserJob(project).passes).toHaveLength(0);
  });
});

describe('G-code output', () => {
  it('emits a standard header, pass comment and motion commands', () => {
    const job = generateLaserJob(projectWith(square({ mode: 'cut', power: 65, speed: 1200 })));
    const gcode = laserJobToGcode(job);
    expect(gcode).toContain('; Cavo laser job');
    expect(gcode).toContain('G21 ; millimeters');
    expect(gcode).toContain('G90 ; absolute positioning');
    expect(gcode).toContain('; pass 1 cut power=65 speed=1200 repeat=1');
    expect(gcode).toContain('M3 S650');
    expect(gcode).toContain('G1 X');
    expect(gcode).toContain('M5');
    expect(gcode.trimEnd().endsWith('; end')).toBe(true);
  });

  it('repeats depth passes in the output', () => {
    const job = generateLaserJob(projectWith(square({ mode: 'depth', power: 80, speed: 900, depth: 0.3, grayscale: 100 })));
    const gcode = laserJobToGcode(job);
    const starts = gcode.split('\n').filter((line) => line.startsWith('M3 S')).length;
    expect(job.passes[0].repeat).toBe(3);
    expect(starts).toBeGreaterThanOrEqual(3);
  });
});
