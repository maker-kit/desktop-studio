import { beforeAll, describe, expect, it } from 'vitest';
import { squareArrayCopies } from './arrayUtils';
import { AddObjectsCommand, createObject } from './commands';
import { generateLaserJob } from './cam';
import { initGeometryOps } from './geometryOps';
import { loadClipperBinary } from '../clipperBinary';
import { geometryFromRect } from './geometry';
import { createInitialProject } from './store';
import { DEFAULT_LASER, DEFAULT_TRANSFORM, type SceneObject } from './types';

function cutRect(x = 100, y = 100): SceneObject {
  return createObject(geometryFromRect(0, 0, 20, 20), {
    name: 'Rect',
    transform: { ...DEFAULT_TRANSFORM, x, y },
    laser: { ...DEFAULT_LASER, mode: 'cut' },
  });
}

describe('batch processing via square array', () => {
  beforeAll(async () => {
    await initGeometryOps(loadClipperBinary());
  });

  it('produces N passes for N objects after a batch array', () => {
    const project = createInitialProject();
    const source = cutRect();
    project.scene.objects.set(source.id, source);

    // 单对象时一份 pass。
    expect(generateLaserJob(project).passes).toHaveLength(1);

    // 批量：2x3 阵列 → 新增 5 份副本（原件留存），共 6 份对象。
    const copies = squareArrayCopies([source], { rows: 2, cols: 3, gapX: 60, gapY: 60 });
    new AddObjectsCommand(copies, 'Batch array').apply(project);
    expect(project.scene.objects.size).toBe(6);

    const job = generateLaserJob(project);
    expect(job.passes).toHaveLength(6);
    // 每份 pass 指向不同源对象。
    const sourceIds = new Set(job.passes.flatMap((pass) => pass.sourceObjectIds));
    expect(sourceIds.size).toBe(6);
  });

  it('batch array is undoable in one step', () => {
    const project = createInitialProject();
    const source = cutRect();
    project.scene.objects.set(source.id, source);
    const copies = squareArrayCopies([source], { rows: 1, cols: 4, gapX: 40, gapY: 0 });
    const command = new AddObjectsCommand(copies, 'Batch array');
    command.apply(project);
    expect(generateLaserJob(project).passes).toHaveLength(4);
    command.invert().apply(project);
    expect(generateLaserJob(project).passes).toHaveLength(1);
  });
});
