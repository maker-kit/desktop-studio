import type { Point, SceneObject } from '../../../core/types';
import type { NodeLocator } from '../../../core/nodeOps';

export function formatNumber(value: number): string {
  return Number.isInteger(value) ? String(value) : value.toFixed(2).replace(/0+$/, '').replace(/\.$/, '');
}

export function fontFileName(path: string): string {
  return path.split(/[\\/]/).pop() ?? path;
}

export function sameLocator(a: NodeLocator, b: NodeLocator): boolean {
  return a.kind === b.kind && a.path === b.path && a.index === b.index;
}

export function inverseTransformPoint(point: Point, transform: SceneObject['transform']): Point {
  const dx = point.x - transform.x;
  const dy = point.y - transform.y;
  const angle = (-transform.rotation * Math.PI) / 180;
  const cos = Math.cos(angle);
  const sin = Math.sin(angle);
  const rx = dx * cos - dy * sin;
  const ry = dx * sin + dy * cos;
  return { x: rx / (transform.scaleX || 1), y: ry / (transform.scaleY || 1) };
}

export function canvasSizeLabel(canvas: { width: number; height: number }): string {
  return `${canvas.width} × ${canvas.height} mm`;
}
