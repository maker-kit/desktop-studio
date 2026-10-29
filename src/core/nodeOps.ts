import type { ContourNode, Geometry2D, Point } from './types';
import { cloneGeometry, clonePoint } from './geometry';

export interface NodeLocator {
  kind: 'closed' | 'open';
  /** Index into geometry.closed or geometry.open. */
  path: number;
  /** Index of the node inside that contour/path. */
  index: number;
}

export function isValidLocator(geometry: Geometry2D, locator: NodeLocator): boolean {
  const points = contourFor(geometry, locator);
  return Boolean(points && locator.index >= 0 && locator.index < points.length);
}

export function nodeAt(geometry: Geometry2D, locator: NodeLocator): Point | null {
  const points = contourFor(geometry, locator);
  const point = points?.[locator.index];
  return point ? { ...point } : null;
}

export function contourFor(geometry: Geometry2D, locator: NodeLocator): Point[] | null {
  if (locator.kind === 'open') return geometry.open[locator.path] ?? null;
  return geometry.closed[locator.path]?.contour ?? null;
}

export function insertNode(geometry: Geometry2D, locator: NodeLocator, point: Point): Geometry2D {
  if (!isValidLocator(geometry, locator)) return cloneGeometry(geometry);
  const next = cloneGeometry(geometry);
  const points = contourFor(next, locator);
  if (!points) return next;
  points.splice(locator.index + 1, 0, clonePoint(point));
  return next;
}

export function deleteNode(geometry: Geometry2D, locator: NodeLocator): Geometry2D {
  if (!isValidLocator(geometry, locator)) return cloneGeometry(geometry);
  const next = cloneGeometry(geometry);
  const points = contourFor(next, locator);
  if (!points) return next;
  const minimum = locator.kind === 'closed' ? 3 : 2;
  if (points.length <= minimum) return next;
  points.splice(locator.index, 1);
  return next;
}

export function moveNode(geometry: Geometry2D, locator: NodeLocator, point: Point): Geometry2D {
  if (!isValidLocator(geometry, locator)) return cloneGeometry(geometry);
  const next = cloneGeometry(geometry);
  const points = contourFor(next, locator);
  if (!points) return next;
  points[locator.index] = clonePoint(point);
  return next;
}

/**
 * 在指定节点处把路径切断为两段。
 * - 闭合 contour：以该节点为切口断开成一条开放路径（首尾都落在该节点处），
 *   与 breakNode 不同的是切口在节点"之后"断开为两段开放路径。
 * - 开放路径：在该节点处切成前后两条开放路径（节点同时属于两段的端点）。
 * locator 无效时返回原几何克隆。
 */
export function cutAtNode(geometry: Geometry2D, locator: NodeLocator): Geometry2D {
  if (!isValidLocator(geometry, locator)) return cloneGeometry(geometry);
  const next = cloneGeometry(geometry);
  if (locator.kind === 'closed') {
    const node = next.closed[locator.path];
    if (!node) return next;
    const points = node.contour;
    // 从切点起旋转，首尾闭合 → 一条首尾同点的开放路径（在该节点断开）。
    const rotated = [...points.slice(locator.index), ...points.slice(0, locator.index)];
    const opened = [...rotated.map(clonePoint), clonePoint(rotated[0])];
    next.closed.splice(locator.path, 1);
    next.open.push(opened);
    return next;
  }
  const path = next.open[locator.path];
  if (!path) return next;
  // 端点处无法再切（会产出退化段），返回原样。
  if (locator.index <= 0 || locator.index >= path.length - 1) return next;
  const head = path.slice(0, locator.index + 1).map(clonePoint);
  const tail = path.slice(locator.index).map(clonePoint);
  next.open.splice(locator.path, 1, head, tail);
  return next;
}

export type AlignMode = 'left' | 'center-x' | 'right' | 'top' | 'center-y' | 'bottom';

/**
 * 多节点对齐：把选中的若干节点在 x 或 y 方向对齐到共同基准。
 * - left/center-x/right 改 x 坐标，top/center-y/bottom 改 y 坐标。
 * - 基准由选中节点的包围盒（min/center/max）决定。
 * 少于 2 个有效节点时不改动。重复 locator 去重后处理。
 */
export function alignNodes(geometry: Geometry2D, locators: NodeLocator[], mode: AlignMode): Geometry2D {
  const next = cloneGeometry(geometry);
  const valid = dedupeLocators(locators.filter((locator) => isValidLocator(next, locator)));
  if (valid.length < 2) return next;
  const points = valid.map((locator) => contourFor(next, locator)![locator.index]);
  const horizontal = mode === 'left' || mode === 'center-x' || mode === 'right';
  const values = points.map((point) => (horizontal ? point.x : point.y));
  const min = Math.min(...values);
  const max = Math.max(...values);
  let target: number;
  if (mode === 'left' || mode === 'top') target = min;
  else if (mode === 'right' || mode === 'bottom') target = max;
  else target = (min + max) / 2;
  for (const point of points) {
    if (horizontal) point.x = target;
    else point.y = target;
  }
  return next;
}

function dedupeLocators(locators: NodeLocator[]): NodeLocator[] {
  const seen = new Set<string>();
  const result: NodeLocator[] = [];
  for (const locator of locators) {
    const key = `${locator.kind}:${locator.path}:${locator.index}`;
    if (seen.has(key)) continue;
    seen.add(key);
    result.push(locator);
  }
  return result;
}

/** Opens a closed contour at the given node; open paths are returned unchanged. */
export function breakNode(geometry: Geometry2D, locator: NodeLocator): Geometry2D {
  if (locator.kind !== 'closed' || !isValidLocator(geometry, locator)) return cloneGeometry(geometry);
  const next = cloneGeometry(geometry);
  const node = next.closed[locator.path];
  if (!node) return next;
  const points = node.contour;
  const rotated = [...points.slice(locator.index), ...points.slice(0, locator.index)];
  const opened = [...rotated.map(clonePoint), clonePoint(rotated[0])];
  next.closed.splice(locator.path, 1);
  next.open.push(opened);
  return next;
}

/** Ramer–Douglas–Peucker simplification per contour / open path. */
export function simplify(geometry: Geometry2D, tolerance: number): Geometry2D {
  const epsilon = Math.max(0, tolerance);
  const next = cloneGeometry(geometry);
  if (epsilon === 0) return next;
  next.closed = next.closed
    .map((node): ContourNode => ({
      contour: simplifyRing(node.contour, epsilon),
      holes: node.holes.map((hole) => ({ contour: simplifyRing(hole.contour, epsilon), holes: [] })),
    }))
    .filter((node) => node.contour.length >= 3);
  next.open = next.open
    .map((path) => simplifyLine(path, epsilon))
    .filter((path) => path.length >= 2);
  return next;
}

function simplifyRing(points: Point[], epsilon: number): Point[] {
  if (points.length <= 3) return points.map(clonePoint);
  const ring = [...points, points[0]];
  const reduced = simplifyLine(ring, epsilon);
  if (reduced.length > 1 && samePoint(reduced[0], reduced[reduced.length - 1])) reduced.pop();
  if (reduced.length < 3) return points.map(clonePoint);
  return reduced;
}

function simplifyLine(points: Point[], epsilon: number): Point[] {
  if (points.length <= 2) return points.map(clonePoint);
  const keep = new Array<boolean>(points.length).fill(false);
  keep[0] = true;
  keep[points.length - 1] = true;
  const stack: Array<[number, number]> = [[0, points.length - 1]];
  while (stack.length > 0) {
    const [start, end] = stack.pop()!;
    let farthestIndex = -1;
    let farthestDistance = epsilon;
    for (let index = start + 1; index < end; index += 1) {
      const distance = perpendicularDistance(points[index], points[start], points[end]);
      if (distance > farthestDistance) {
        farthestDistance = distance;
        farthestIndex = index;
      }
    }
    if (farthestIndex !== -1) {
      keep[farthestIndex] = true;
      stack.push([start, farthestIndex], [farthestIndex, end]);
    }
  }
  return points.filter((_, index) => keep[index]).map(clonePoint);
}

function perpendicularDistance(point: Point, start: Point, end: Point): number {
  const dx = end.x - start.x;
  const dy = end.y - start.y;
  const length = Math.hypot(dx, dy);
  if (length < 1e-9) return Math.hypot(point.x - start.x, point.y - start.y);
  return Math.abs(dy * point.x - dx * point.y + end.x * start.y - end.y * start.x) / length;
}

function samePoint(a: Point, b: Point): boolean {
  return Math.hypot(a.x - b.x, a.y - b.y) < 1e-9;
}
