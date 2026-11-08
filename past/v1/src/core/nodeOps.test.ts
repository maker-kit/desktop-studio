import { describe, expect, it } from 'vitest';
import {
  alignNodes,
  breakNode,
  contourFor,
  cutAtNode,
  deleteNode,
  insertNode,
  moveNode,
  simplify,
  type NodeLocator,
} from './nodeOps';
import { geometryFromContours } from './geometry';
import { ReplaceGeometryCommand, createObject } from './commands';
import { createInitialProject } from './store';
import { DEFAULT_TRANSFORM, type Geometry2D } from './types';

const square = (): Geometry2D => geometryFromContours([[
  { x: 0, y: 0 },
  { x: 10, y: 0 },
  { x: 10, y: 10 },
  { x: 0, y: 10 },
]]);

const at = (index: number, path = 0, kind: 'closed' | 'open' = 'closed'): NodeLocator => ({ kind, path, index });

function contour(geometry: Geometry2D): { x: number; y: number }[] {
  return contourFor(geometry, at(0))!.map((point) => ({ x: point.x, y: point.y }));
}

describe('node operations', () => {
  it('inserts a node after the located one', () => {
    const next = insertNode(square(), at(0), { x: 5, y: 0 });
    expect(contour(next)).toEqual([
      { x: 0, y: 0 }, { x: 5, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 10 }, { x: 0, y: 10 },
    ]);
  });

  it('deletes a node but keeps a closed contour valid', () => {
    const next = deleteNode(square(), at(0));
    expect(contour(next)).toEqual([{ x: 10, y: 0 }, { x: 10, y: 10 }, { x: 0, y: 10 }]);
    const triangle = geometryFromContours([[{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 5, y: 8 }]]);
    expect(contour(deleteNode(triangle, at(0)))).toHaveLength(3);
  });

  it('moves a node without touching the others', () => {
    const next = moveNode(square(), at(2), { x: 12, y: 12 });
    expect(contour(next)[2]).toEqual({ x: 12, y: 12 });
    expect(contour(next)[1]).toEqual({ x: 10, y: 0 });
  });

  it('breaks a closed contour into an open path starting at the node', () => {
    const next = breakNode(square(), at(1));
    expect(next.closed).toHaveLength(0);
    expect(next.open).toHaveLength(1);
    expect(next.open[0][0]).toEqual({ x: 10, y: 0 });
    expect(next.open[0][next.open[0].length - 1]).toEqual({ x: 10, y: 0 });
    expect(next.open[0]).toHaveLength(5);
  });

  it('simplifies collinear points with RDP', () => {
    const noisy = geometryFromContours([[
      { x: 0, y: 0 }, { x: 5, y: 0 }, { x: 10, y: 0 },
      { x: 10, y: 5 }, { x: 10, y: 10 },
      { x: 5, y: 10 }, { x: 0, y: 10 },
      { x: 0, y: 5 },
    ]]);
    const next = simplify(noisy, 0.5);
    expect(contour(next)).toEqual([
      { x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 10 }, { x: 0, y: 10 },
    ]);
  });

  it('ignores invalid locators instead of corrupting geometry', () => {
    const next = deleteNode(square(), at(99));
    expect(contour(next)).toHaveLength(4);
  });
});

describe('cutAtNode', () => {
  it('cuts a closed contour into one open path starting at the node', () => {
    const next = cutAtNode(square(), at(1));
    expect(next.closed).toHaveLength(0);
    expect(next.open).toHaveLength(1);
    expect(next.open[0][0]).toEqual({ x: 10, y: 0 });
    expect(next.open[0][next.open[0].length - 1]).toEqual({ x: 10, y: 0 });
    expect(next.open[0]).toHaveLength(5);
  });

  it('cuts an open path into two at the node, sharing the node', () => {
    const line = geometryFromContours([], [[
      { x: 0, y: 0 }, { x: 5, y: 0 }, { x: 10, y: 0 }, { x: 15, y: 0 },
    ]]);
    const next = cutAtNode(line, at(1, 0, 'open'));
    expect(next.open).toHaveLength(2);
    expect(next.open[0]).toEqual([{ x: 0, y: 0 }, { x: 5, y: 0 }]);
    expect(next.open[1]).toEqual([{ x: 5, y: 0 }, { x: 10, y: 0 }, { x: 15, y: 0 }]);
  });

  it('refuses to cut an open path at an endpoint', () => {
    const line = geometryFromContours([], [[{ x: 0, y: 0 }, { x: 5, y: 0 }, { x: 10, y: 0 }]]);
    expect(cutAtNode(line, at(0, 0, 'open')).open).toHaveLength(1);
    expect(cutAtNode(line, at(2, 0, 'open')).open).toHaveLength(1);
  });

  it('ignores invalid locators', () => {
    expect(cutAtNode(square(), at(99)).closed).toHaveLength(1);
  });
});

describe('alignNodes', () => {
  it('aligns selected nodes to the left (min x)', () => {
    const next = alignNodes(square(), [at(0), at(3)], 'left');
    // 节点 0 (0,0) 与 节点 3 (0,10) x 已为 0；换选 1,2（x=10）对齐左。
    const aligned = alignNodes(square(), [at(1), at(2), at(0)], 'left');
    expect(contour(aligned)[0].x).toBe(0);
    expect(contour(aligned)[1].x).toBe(0);
    expect(contour(aligned)[2].x).toBe(0);
    expect(contour(aligned)[3]).toEqual({ x: 0, y: 10 });
    // 保证不动 y。
    expect(contour(next)[0].y).toBe(0);
  });

  it('aligns selected nodes to center-y', () => {
    const next = alignNodes(square(), [at(0), at(2)], 'center-y');
    // 0 (y=0) 与 2 (y=10) 的中线 y=5。
    expect(contour(next)[0].y).toBe(5);
    expect(contour(next)[2].y).toBe(5);
    expect(contour(next)[1]).toEqual({ x: 10, y: 0 });
  });

  it('aligns to bottom (max y)', () => {
    const next = alignNodes(square(), [at(0), at(2)], 'bottom');
    expect(contour(next)[0].y).toBe(10);
    expect(contour(next)[2].y).toBe(10);
  });

  it('is a no-op with fewer than two valid nodes', () => {
    expect(contour(alignNodes(square(), [at(0)], 'left'))).toEqual(contour(square()));
    expect(contour(alignNodes(square(), [], 'left'))).toEqual(contour(square()));
  });

  it('dedupes repeated locators', () => {
    const next = alignNodes(square(), [at(1), at(1)], 'left');
    // 去重后只剩 1 个有效节点 → no-op。
    expect(contour(next)).toEqual(contour(square()));
  });
});

describe('node cut / align through ReplaceGeometryCommand', () => {
  it('cut applies and inverts back', () => {
    const project = createInitialProject();
    const object = createObject(square(), { transform: { ...DEFAULT_TRANSFORM } });
    project.scene.objects.set(object.id, object);
    const next = cutAtNode(object.geometry, at(1));
    const command = new ReplaceGeometryCommand([object.id], new Map([[object.id, next]]), 'Node cut');
    command.apply(project);
    expect(project.scene.objects.get(object.id)!.geometry.open).toHaveLength(1);
    command.invert().apply(project);
    expect(contour(project.scene.objects.get(object.id)!.geometry)).toEqual(contour(square()));
  });

  it('align applies and inverts back', () => {
    const project = createInitialProject();
    const object = createObject(square(), { transform: { ...DEFAULT_TRANSFORM } });
    project.scene.objects.set(object.id, object);
    const next = alignNodes(object.geometry, [at(0), at(2)], 'center-y');
    const command = new ReplaceGeometryCommand([object.id], new Map([[object.id, next]]), 'Align nodes');
    command.apply(project);
    expect(contour(project.scene.objects.get(object.id)!.geometry)[0].y).toBe(5);
    command.invert().apply(project);
    expect(contour(project.scene.objects.get(object.id)!.geometry)).toEqual(contour(square()));
  });
});

describe('node edits through ReplaceGeometryCommand', () => {
  it('applies and inverts back to the original geometry', () => {
    const project = createInitialProject();
    const object = createObject(square(), { transform: { ...DEFAULT_TRANSFORM } });
    project.scene.objects.set(object.id, object);
    const original = contour(project.scene.objects.get(object.id)!.geometry);
    const next = insertNode(object.geometry, at(0), { x: 5, y: 5 });

    const command = new ReplaceGeometryCommand([object.id], new Map([[object.id, next]]), 'Edit nodes');
    command.apply(project);
    expect(contour(project.scene.objects.get(object.id)!.geometry)).toHaveLength(5);

    command.invert().apply(project);
    expect(contour(project.scene.objects.get(object.id)!.geometry)).toEqual(original);
  });
});
