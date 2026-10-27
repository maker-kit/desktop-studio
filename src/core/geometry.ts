import type { ContourNode, Geometry2D, Point, Rect, Transform } from './types';

export function emptyGeometry(): Geometry2D {
  return { closed: [], open: [], unit: 'mm', origin: { x: 0, y: 0 } };
}

export function clonePoint(point: Point): Point {
  return { x: point.x, y: point.y };
}

export function cloneContourNode(node: ContourNode): ContourNode {
  return {
    contour: node.contour.map(clonePoint),
    holes: node.holes.map(cloneContourNode),
  };
}

export function cloneGeometry(geometry: Geometry2D): Geometry2D {
  return {
    closed: geometry.closed.map(cloneContourNode),
    open: geometry.open.map((path) => path.map(clonePoint)),
    unit: 'mm',
    origin: clonePoint(geometry.origin),
  };
}

export function transformPoint(point: Point, transform: Transform): Point {
  const radians = (transform.rotation * Math.PI) / 180;
  const cos = Math.cos(radians);
  const sin = Math.sin(radians);
  const sx = point.x * transform.scaleX;
  const sy = point.y * transform.scaleY;
  return {
    x: transform.x + sx * cos - sy * sin,
    y: transform.y + sx * sin + sy * cos,
  };
}

export function transformGeometry(geometry: Geometry2D, transform: Transform): Geometry2D {
  const mapNode = (node: ContourNode): ContourNode => ({
    contour: node.contour.map((point) => transformPoint(point, transform)),
    holes: node.holes.map(mapNode),
  });
  return {
    closed: geometry.closed.map(mapNode),
    open: geometry.open.map((path) => path.map((point) => transformPoint(point, transform))),
    unit: 'mm',
    origin: transformPoint(geometry.origin, transform),
  };
}

export function contourArea(contour: Point[]): number {
  let area = 0;
  for (let index = 0; index < contour.length; index += 1) {
    const current = contour[index];
    const next = contour[(index + 1) % contour.length];
    area += current.x * next.y - next.x * current.y;
  }
  return area / 2;
}

export function pointInPolygon(point: Point, polygon: Point[]): boolean {
  let inside = false;
  for (let index = 0, prev = polygon.length - 1; index < polygon.length; prev = index, index += 1) {
    const a = polygon[index];
    const b = polygon[prev];
    const intersects = a.y > point.y !== b.y > point.y
      && point.x < ((b.x - a.x) * (point.y - a.y)) / (b.y - a.y || Number.EPSILON) + a.x;
    if (intersects) inside = !inside;
  }
  return inside;
}

export function geometryFromContours(contours: Point[][], open: Point[][] = []): Geometry2D {
  const valid = contours
    .filter((contour) => contour.length >= 3)
    .map((contour) => ({ contour, area: Math.abs(contourArea(contour)) }))
    .sort((a, b) => b.area - a.area);
  const roots: ContourNode[] = [];

  for (const entry of valid) {
    const point = entry.contour[0];
    let parent: ContourNode | undefined;
    let parentArea = Number.POSITIVE_INFINITY;

    const visit = (node: ContourNode): void => {
      const area = Math.abs(contourArea(node.contour));
      if (area > entry.area && area < parentArea && pointInPolygon(point, node.contour)) {
        parent = node;
        parentArea = area;
      }
      node.holes.forEach(visit);
    };
    roots.forEach(visit);

    const node: ContourNode = { contour: entry.contour, holes: [] };
    if (parent) parent.holes.push(node);
    else roots.push(node);
  }

  return { closed: roots, open, unit: 'mm', origin: { x: 0, y: 0 } };
}

export function geometryFromRect(x: number, y: number, width: number, height: number): Geometry2D {
  return geometryFromContours([[
    { x, y },
    { x: x + width, y },
    { x: x + width, y: y + height },
    { x, y: y + height },
  ]]);
}

export function geometryFromCircle(cx: number, cy: number, radius: number, segments = 64): Geometry2D {
  const points: Point[] = [];
  for (let index = 0; index < segments; index += 1) {
    const angle = (index / segments) * Math.PI * 2;
    points.push({ x: cx + Math.cos(angle) * radius, y: cy + Math.sin(angle) * radius });
  }
  return geometryFromContours([points]);
}

export function geometryBounds(geometry: Geometry2D): Rect {
  const points: Point[] = [];
  const visit = (node: ContourNode): void => {
    points.push(...node.contour);
    node.holes.forEach(visit);
  };
  geometry.closed.forEach(visit);
  geometry.open.forEach((path) => points.push(...path));
  if (points.length === 0) return { x: 0, y: 0, width: 0, height: 0 };
  const xs = points.map((point) => point.x);
  const ys = points.map((point) => point.y);
  const minX = Math.min(...xs);
  const maxX = Math.max(...xs);
  const minY = Math.min(...ys);
  const maxY = Math.max(...ys);
  return { x: minX, y: minY, width: maxX - minX, height: maxY - minY };
}

export function unionBounds(bounds: Rect[]): Rect {
  if (bounds.length === 0) return { x: 0, y: 0, width: 0, height: 0 };
  const minX = Math.min(...bounds.map((rect) => rect.x));
  const minY = Math.min(...bounds.map((rect) => rect.y));
  const maxX = Math.max(...bounds.map((rect) => rect.x + rect.width));
  const maxY = Math.max(...bounds.map((rect) => rect.y + rect.height));
  return { x: minX, y: minY, width: maxX - minX, height: maxY - minY };
}

export function boundsContainPoint(bounds: Rect, point: Point): boolean {
  return point.x >= bounds.x && point.x <= bounds.x + bounds.width
    && point.y >= bounds.y && point.y <= bounds.y + bounds.height;
}

export function flattenClosed(geometry: Geometry2D): Point[][] {
  const contours: Point[][] = [];
  const visit = (node: ContourNode): void => {
    contours.push(node.contour);
    node.holes.forEach(visit);
  };
  geometry.closed.forEach(visit);
  return contours;
}
