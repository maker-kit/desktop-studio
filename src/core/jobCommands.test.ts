import { describe, expect, it } from 'vitest';
import { createObject } from './commands';
import { generateLaserJob } from './cam';
import { geometryFromRect } from './geometry';
import { canvasMaterialId, SetCanvasMaterialCommand, SetObjectOutputCommand } from './jobCommands';
import { loadCavo, saveCavo } from './project';
import { preflight } from './preflight';
import { SceneStore, createInitialProject } from './store';
import { DEFAULT_LASER } from './types';

const transform = { x: 0, y: 0, scaleX: 1, scaleY: 1, rotation: 0 };

function storeWith(...lasers: Array<boolean>) {
  const project = createInitialProject();
  const ids = lasers.map((explicit, index) => {
    const object = createObject(geometryFromRect(10 + index * 20, 10, 10, 10), {
      transform,
      laser: explicit ? { ...DEFAULT_LASER, mode: 'engrave', power: 33 } : undefined,
    });
    project.scene.objects.set(object.id, object);
    return object.id;
  });
  return { store: new SceneStore(project), ids };
}

describe('R4 output switch', () => {
  it('keeps a disabled object on the canvas but out of the job, the preflight and undoable', () => {
    const { store, ids } = storeWith(true, true);
    store.execute(new SetObjectOutputCommand([ids[0]], false));
    expect(store.scene.objects.has(ids[0])).toBe(true);
    const sources = generateLaserJob(store.project).passes.flatMap((pass) => pass.sourceObjectIds);
    expect(sources).toEqual([ids[1]]);
    expect(preflight(store.project).groups.flatMap((group) => group.objectIds)).toEqual([ids[1]]);

    store.undo();
    expect(generateLaserJob(store.project).passes).toHaveLength(2);
    store.redo();
    store.execute(new SetObjectOutputCommand([ids[0]], true));
    expect(store.scene.objects.get(ids[0])!.output).toBeUndefined();
  });

  it('survives save and load; old projects without the field output everything', () => {
    const { store, ids } = storeWith(true);
    store.execute(new SetObjectOutputCommand(ids, false));
    const loaded = loadCavo(saveCavo(store.project)).project;
    expect(loaded.scene.objects.get(ids[0])!.output).toBe(false);
  });
});

describe('R5 project material', () => {
  it('fills implicit objects from the preset in one undo step and leaves explicit ones alone', () => {
    const { store, ids } = storeWith(false, true);
    store.execute(new SetCanvasMaterialCommand({ id: 'plywood-3', thickness: 3 }));
    expect(canvasMaterialId(store.project)).toBe('plywood-3');
    expect(store.scene.canvas.material).toEqual({ id: 'plywood-3', thickness: 3 });
    expect(store.scene.objects.get(ids[0])!.laser).toMatchObject({ mode: 'cut', power: 60, speed: 600 });
    expect(store.scene.objects.get(ids[1])!.laser!.power).toBe(33);
    expect(preflight(store.project).issues).toEqual([]);

    store.undo();
    expect(store.scene.objects.get(ids[0])!.laser).toBeUndefined();
    expect(canvasMaterialId(store.project)).toBe('unknown');
  });

  it('records unknown material without touching parameters, and persists in the project file', () => {
    const { store, ids } = storeWith(false);
    store.execute(new SetCanvasMaterialCommand({ id: 'unknown', thickness: 4 }));
    expect(store.scene.objects.get(ids[0])!.laser).toBeUndefined();
    expect(store.scene.canvas.material).toEqual({ id: 'unknown', thickness: 4 });
    store.execute(new SetCanvasMaterialCommand({ id: 'acrylic-3', thickness: 3 }));
    const loaded = loadCavo(saveCavo(store.project)).project;
    expect(loaded.scene.canvas.material).toEqual({ id: 'acrylic-3', thickness: 3 });
  });
});
