import { describe, expect, it } from 'vitest';
import { generateLaserJob } from './cam';
import { AddObjectsCommand } from './commands';
import { buildMaterialTestGrid, steps } from './materialTest';
import { SceneStore } from './store';

const params = {
  mode: 'engrave' as const,
  powerMin: 20,
  powerMax: 80,
  cols: 4,
  speedMin: 600,
  speedMax: 3000,
  rows: 3,
  cellSize: 10,
  gap: 4,
  origin: { x: 10, y: 10 },
};

describe('R6 material test grid', () => {
  it('spreads values evenly between min and max', () => {
    expect(steps(20, 80, 4)).toEqual([20, 40, 60, 80]);
    expect(steps(5, 9, 1)).toEqual([5]);
  });

  it('creates rows × cols cells, each with its own power and speed', () => {
    const grid = buildMaterialTestGrid(params);
    expect(grid.cells).toHaveLength(12);
    const combos = grid.cells.map((cell) => `${cell.laser!.power}/${cell.laser!.speed}`);
    expect(new Set(combos).size).toBe(12);
    expect(grid.cells[0].laser).toMatchObject({ mode: 'engrave', power: 20, speed: 600 });
    expect(grid.cells.at(-1)!.laser).toMatchObject({ power: 80, speed: 3000 });
    expect(grid.labelSlots.filter((slot) => slot.kind === 'power').map((slot) => slot.value)).toEqual([20, 40, 60, 80]);
    expect(grid.labelSlots.filter((slot) => slot.kind === 'speed').map((slot) => slot.value)).toEqual([600, 1800, 3000]);
  });

  it('clamps power into 0–100 and inserts in one undoable step that the CAM outputs per cell', () => {
    const grid = buildMaterialTestGrid({ ...params, powerMax: 150, cols: 2 });
    expect(grid.cells.map((cell) => cell.laser!.power)).toContain(100);
    const store = new SceneStore();
    store.execute(new AddObjectsCommand(grid.cells, 'Material test'));
    expect(generateLaserJob(store.project).passes).toHaveLength(grid.cells.length);
    store.undo();
    expect(store.scene.objects.size).toBe(0);
  });
});
