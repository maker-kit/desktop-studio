import { beforeAll, describe, expect, it } from 'vitest';
import { generateLaserJob, laserJobToGcode } from './cam';
import { initGeometryOps } from './geometryOps';
import { loadClipperBinary } from '../clipperBinary';
import { createObject, resolvedLaser } from './commands';
import { geometryFromRect } from './geometry';
import { createInitialProject } from './store';
import { DEFAULT_LASER, type LaserAttr, type ProjectState, type SceneObject } from './types';

const transform = { x: 0, y: 0, scaleX: 1, scaleY: 1, rotation: 0 };

beforeAll(async () => {
  await initGeometryOps(loadClipperBinary());
});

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

describe('v2 CAM modes and process parameters', () => {
  it('traces the outline for engrave-line instead of hatching', () => {
    const project = projectWith(square({ mode: 'engrave-line', power: 30 }));
    const pass = generateLaserJob(project).passes[0];
    expect(pass.mode).toBe('engrave-line');
    expect(pass.paths).toHaveLength(1);
    expect(pass.paths[0]).toHaveLength(5);
    expect(pass.power).toBe(30);
  });

  it('keeps every scan line in the same direction for uni scan mode', () => {
    const project = projectWith(square({ mode: 'engrave', scanMode: 'uni' }));
    const paths = generateLaserJob(project).passes[0].paths;
    expect(paths.length).toBeGreaterThan(1);
    for (const path of paths) expect(path[1].x).toBeGreaterThan(path[0].x);
  });

  it('allows alternating scan lines for bi scan mode', () => {
    const project = projectWith(square({ mode: 'engrave', scanMode: 'bi' }));
    const paths = generateLaserJob(project).passes[0].paths;
    const reversing = paths.filter((path) => path[1].x < path[0].x);
    expect(reversing.length).toBeGreaterThan(0);
  });

  it('grows the cut outline by the kerf compensation', () => {
    const project = projectWith(square({ mode: 'cut', kerf: 1 }));
    const pass = generateLaserJob(project).passes[0];
    const points = pass.paths.flat();
    const width = Math.max(...points.map((point) => point.x)) - Math.min(...points.map((point) => point.x));
    expect(width).toBeGreaterThan(10.5);
    expect(pass.kerf).toBe(1);
  });

  it('extends the cut path past its start by the overcut', () => {
    const project = projectWith(square({ mode: 'cut', overcut: 0.5 }));
    const path = generateLaserJob(project).passes[0].paths[0];
    const first = path[0];
    const last = path[path.length - 1];
    expect(Math.hypot(last.x - first.x, last.y - first.y)).toBeCloseTo(0.5, 5);
    expect(path.length).toBe(6);
  });

  it('carries air assist, z-offset and resume flags into the G-code', () => {
    const project = projectWith(square({ mode: 'cut', airAssist: true, zOffset: 0.4, resumeFromBreak: true }));
    const pass = generateLaserJob(project).passes[0];
    expect(pass).toMatchObject({ zOffset: 0.4, airAssist: true, resumeFromBreak: true });

    const gcode = laserJobToGcode({ passes: [pass], createdAt: '2026-10-27T00:00:00.000Z' });
    expect(gcode).toContain('M8 ; air assist on');
    expect(gcode).toContain('M9 ; air assist off');
    expect(gcode).toContain('G0 Z0.4');
    expect(gcode).toContain('G0 Z0');
    expect(gcode).toContain('; resume-from-break');
  });

  it('omits the air pump commands when air assist is off', () => {
    const project = projectWith(square({ mode: 'cut', airAssist: false }));
    const gcode = laserJobToGcode(generateLaserJob(project));
    expect(gcode).not.toContain('M8');
    expect(gcode).not.toContain('M9');
  });
});
