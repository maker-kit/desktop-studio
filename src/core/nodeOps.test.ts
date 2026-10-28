import { describe, expect, it } from 'vitest';
import {
  breakNode,
  contourFor,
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
