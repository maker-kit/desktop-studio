import type { Geometry2D, Point, SceneFragment, SceneObject } from '../types';
import { geometryBounds, geometryFromContours, unionBounds } from '../geometry';
import { createObject } from '../commands';
import { CavoError } from '../errors';
import { corePlatform, type SvgNode } from '../platform';

/** 取节点属性，缺失返回 null（对齐原 DOM getAttribute 语义，保证分支行为逐字节一致）。 */
function attr(node: SvgNode, name: string): string | null {
  return name in node.attrs ? node.attrs[name] : null;
}

type Matrix = [number, number, number, number, number, number];
type PathPart = { points: Point[]; closed: boolean };

const IDENTITY: Matrix = [1, 0, 0, 1, 0, 0];

export function parsePathData(data: string): PathPart[] {
  const tokens = data.match(/[a-zA-Z]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?/g) ?? [];
  const parts: PathPart[] = [];
  let points: Point[] = [];
  let command = '';
  let index = 0;
  let current: Point = { x: 0, y: 0 };
  let start: Point = { x: 0, y: 0 };
  let lastCubicControl: Point | null = null;
  let lastQuadControl: Point | null = null;

  const flush = (closed: boolean) => {
    if (points.length > 1) parts.push({ points: dedupe(points), closed });
    points = [];
  };

  while (index < tokens.length) {
    if (/^[a-zA-Z]$/.test(tokens[index])) {
      command = tokens[index];
      index += 1;
    }
    if (!command) break;
    const upper = command.toUpperCase();
    const relative = command !== upper;

    if (upper === 'Z') {
      const last = points[points.length - 1];
      if (last && (Math.abs(last.x - start.x) > 1e-6 || Math.abs(last.y - start.y) > 1e-6)) points.push({ ...start });
      flush(true);
      current = { ...start };
      lastCubicControl = null;
      lastQuadControl = null;
      continue;
    }

    const count = commandArgCount(upper);
    if (count === 0 || index + count > tokens.length || /^[a-zA-Z]$/.test(tokens[index])) break;
    const args = tokens.slice(index, index + count).map(Number);
    index += count;
    const point = (x: number, y: number): Point => relative ? { x: current.x + x, y: current.y + y } : { x, y };

    if (upper === 'M') {
      flush(false);
      current = point(args[0], args[1]);
      start = { ...current };
      points.push({ ...current });
      command = relative ? 'l' : 'L';
      lastCubicControl = null;
      lastQuadControl = null;
    } else if (upper === 'L') {
      current = point(args[0], args[1]);
      points.push({ ...current });
      lastCubicControl = null;
      lastQuadControl = null;
    } else if (upper === 'H') {
      current = { x: relative ? current.x + args[0] : args[0], y: current.y };
      points.push({ ...current });
    } else if (upper === 'V') {
      current = { x: current.x, y: relative ? current.y + args[0] : args[0] };
      points.push({ ...current });
    } else if (upper === 'C') {
      const c1 = point(args[0], args[1]);
      const c2 = point(args[2], args[3]);
      const end = point(args[4], args[5]);
      pushCubic(points, current, c1, c2, end);
      current = end;
      lastCubicControl = c2;
      lastQuadControl = null;
    } else if (upper === 'S') {
      const c1 = lastCubicControl
        ? { x: current.x * 2 - lastCubicControl.x, y: current.y * 2 - lastCubicControl.y }
        : { ...current };
      const c2 = point(args[0], args[1]);
      const end = point(args[2], args[3]);
      pushCubic(points, current, c1, c2, end);
      current = end;
      lastCubicControl = c2;
      lastQuadControl = null;
    } else if (upper === 'Q') {
      const control = point(args[0], args[1]);
      const end = point(args[2], args[3]);
      pushQuadratic(points, current, control, end);
      current = end;
      lastQuadControl = control;
      lastCubicControl = null;
    } else if (upper === 'T') {
      const control = lastQuadControl
        ? { x: current.x * 2 - lastQuadControl.x, y: current.y * 2 - lastQuadControl.y }
        : { ...current };
      const end = point(args[0], args[1]);
      pushQuadratic(points, current, control, end);
      current = end;
      lastQuadControl = control;
      lastCubicControl = null;
    } else if (upper === 'A') {
      const end = point(args[5], args[6]);
      points.push(...arcPoints(current, args[0], args[1], args[2], args[3] !== 0, args[4] !== 0, end));
      current = end;
      lastCubicControl = null;
      lastQuadControl = null;
    }
  }
  flush(false);
  return parts;
}

function commandArgCount(command: string): number {
  return ({ M: 2, L: 2, H: 1, V: 1, C: 6, S: 4, Q: 4, T: 2, A: 7 } as Record<string, number>)[command] ?? 0;
}

function dedupe(points: Point[]): Point[] {
  const result: Point[] = [];
  for (const point of points) {
    const last = result[result.length - 1];
    if (!last || Math.hypot(point.x - last.x, point.y - last.y) > 1e-5) result.push(point);
  }
  return result;
}

function pushCubic(out: Point[], start: Point, c1: Point, c2: Point, end: Point): void {
  const steps = curveSteps(start, c1, c2, end);
  for (let index = 1; index <= steps; index += 1) {
    const t = index / steps;
    const mt = 1 - t;
    out.push({
      x: mt ** 3 * start.x + 3 * mt ** 2 * t * c1.x + 3 * mt * t ** 2 * c2.x + t ** 3 * end.x,
      y: mt ** 3 * start.y + 3 * mt ** 2 * t * c1.y + 3 * mt * t ** 2 * c2.y + t ** 3 * end.y,
    });
  }
}

function pushQuadratic(out: Point[], start: Point, control: Point, end: Point): void {
  const steps = curveSteps(start, control, end, end);
  for (let index = 1; index <= steps; index += 1) {
    const t = index / steps;
    const mt = 1 - t;
    out.push({
      x: mt ** 2 * start.x + 2 * mt * t * control.x + t ** 2 * end.x,
      y: mt ** 2 * start.y + 2 * mt * t * control.y + t ** 2 * end.y,
    });
  }
}

function curveSteps(a: Point, b: Point, c: Point, d: Point): number {
  const length = Math.hypot(b.x - a.x, b.y - a.y) + Math.hypot(c.x - b.x, c.y - b.y) + Math.hypot(d.x - c.x, d.y - c.y);
  return Math.max(8, Math.min(64, Math.ceil(length / 2)));
}

function arcPoints(start: Point, rx: number, ry: number, rotation: number, largeArc: boolean, sweep: boolean, end: Point): Point[] {
  rx = Math.abs(rx);
  ry = Math.abs(ry);
  if (rx === 0 || ry === 0) return [{ ...end }];
  const phi = (rotation * Math.PI) / 180;
  const cosPhi = Math.cos(phi);
  const sinPhi = Math.sin(phi);
  const dx = (start.x - end.x) / 2;
  const dy = (start.y - end.y) / 2;
  const x1p = cosPhi * dx + sinPhi * dy;
  const y1p = -sinPhi * dx + cosPhi * dy;
  const lambda = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry);
  if (lambda > 1) {
    const scale = Math.sqrt(lambda);
    rx *= scale;
    ry *= scale;
  }
  const numerator = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p;
  const denominator = rx * rx * y1p * y1p + ry * ry * x1p * x1p;
  const coefficient = (largeArc === sweep ? -1 : 1) * Math.sqrt(Math.max(0, numerator / (denominator || 1)));
  const cxp = coefficient * (rx * y1p / ry);
  const cyp = coefficient * (-ry * x1p / rx);
  const cx = cosPhi * cxp - sinPhi * cyp + (start.x + end.x) / 2;
  const cy = sinPhi * cxp + cosPhi * cyp + (start.y + end.y) / 2;
  const angle = (ux: number, uy: number, vx: number, vy: number) => {
    const dot = ux * vx + uy * vy;
    const length = Math.hypot(ux, uy) * Math.hypot(vx, vy) || 1;
    const sign = ux * vy - uy * vx < 0 ? -1 : 1;
    return sign * Math.acos(Math.min(1, Math.max(-1, dot / length)));
  };
  const theta1 = angle(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry);
  let delta = angle((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry);
  if (!sweep && delta > 0) delta -= Math.PI * 2;
  if (sweep && delta < 0) delta += Math.PI * 2;
  const steps = Math.max(8, Math.min(96, Math.ceil(Math.abs(delta) * Math.max(rx, ry) / 2)));
  const result: Point[] = [];
  for (let index = 1; index <= steps; index += 1) {
    const theta = theta1 + (delta * index) / steps;
    result.push({
      x: cosPhi * rx * Math.cos(theta) - sinPhi * ry * Math.sin(theta) + cx,
      y: sinPhi * rx * Math.cos(theta) + cosPhi * ry * Math.sin(theta) + cy,
    });
  }
  return result;
}

/** SVG 内的图形，坐标为 SVG 用户单位（已应用 viewBox 与各级 transform），不做画布适配。 */
export function svgGeometries(text: string): Array<{ geometry: Geometry2D; name: string }> {
  const root = corePlatform().parseSvg(text);
  if (!root || root.tag !== 'svg') throw new CavoError('errors.notSvg');
  const viewBox = parseViewBox(attr(root, 'viewBox'));
  const width = parseLength(attr(root, 'width'), viewBox?.width ?? 400);
  const height = parseLength(attr(root, 'height'), viewBox?.height ?? 400);
  const rootMatrix: Matrix = viewBox
    ? [width / viewBox.width, 0, 0, height / viewBox.height, -viewBox.x * width / viewBox.width, -viewBox.y * height / viewBox.height]
    : IDENTITY;
  const geometries: Array<{ geometry: Geometry2D; name: string }> = [];
  walkSvg(root, rootMatrix, geometries);
  return geometries;
}

export function parseSvg(text: string, sourceName = 'SVG'): SceneFragment {
  const geometries = svgGeometries(text);
  if (geometries.length === 0) throw new CavoError('errors.svgNoShapes');
  const allBounds = unionBounds(geometries.map((entry) => geometryBounds(entry.geometry)));
  const maxDimension = Math.max(allBounds.width, allBounds.height, 1);
  const scale = Math.min(1, 340 / maxDimension);
  const offsetX = (400 - allBounds.width * scale) / 2 - allBounds.x * scale;
  const offsetY = (400 - allBounds.height * scale) / 2 - allBounds.y * scale;
  const objects: SceneObject[] = geometries.map((entry, index) => createObject(entry.geometry, {
    name: entry.name || `${sourceName} ${index + 1}`,
    transform: { x: offsetX, y: offsetY, scaleX: scale, scaleY: scale, rotation: 0 },
  }));
  return { objects };
}

function walkSvg(element: SvgNode, inherited: Matrix, out: Array<{ geometry: Geometry2D; name: string }>): void {
  const matrix = multiply(inherited, parseTransform(attr(element, 'transform')));
  const tag = element.tag;

  if (tag === 'g' || tag === 'svg' || tag === 'defs') {
    if (tag !== 'defs') {
      for (const child of element.children) walkSvg(child, matrix, out);
    }
    return;
  }

  const name = attr(element, 'id') || attr(element, 'inkscape:label') || tag;
  let closed: Point[][] = [];
  let open: Point[][] = [];

  if (tag === 'path') {
    const parts = parsePathData(attr(element, 'd') ?? '');
    closed = parts.filter((part) => part.closed).map((part) => part.points.map((point) => applyMatrix(point, matrix)));
    open = parts.filter((part) => !part.closed).map((part) => part.points.map((point) => applyMatrix(point, matrix)));
  } else if (tag === 'rect') {
    const x = numberAttr(element, 'x');
    const y = numberAttr(element, 'y');
    const width = numberAttr(element, 'width');
    const height = numberAttr(element, 'height');
    closed = [[{ x, y }, { x: x + width, y }, { x: x + width, y: y + height }, { x, y: y + height }]
      .map((point) => applyMatrix(point, matrix))];
  } else if (tag === 'circle' || tag === 'ellipse') {
    const cx = numberAttr(element, 'cx');
    const cy = numberAttr(element, 'cy');
    const rx = tag === 'circle' ? numberAttr(element, 'r') : numberAttr(element, 'rx');
    const ry = tag === 'circle' ? numberAttr(element, 'r') : numberAttr(element, 'ry');
    const points: Point[] = [];
    for (let index = 0; index < 64; index += 1) {
      const angle = (index / 64) * Math.PI * 2;
      points.push(applyMatrix({ x: cx + Math.cos(angle) * rx, y: cy + Math.sin(angle) * ry }, matrix));
    }
    closed = [points];
  } else if (tag === 'polygon' || tag === 'polyline') {
    const points = parsePoints(attr(element, 'points') ?? '').map((point) => applyMatrix(point, matrix));
    if (tag === 'polygon') closed = [points];
    else open = [points];
  } else if (tag === 'line') {
    const points = [
      applyMatrix({ x: numberAttr(element, 'x1'), y: numberAttr(element, 'y1') }, matrix),
      applyMatrix({ x: numberAttr(element, 'x2'), y: numberAttr(element, 'y2') }, matrix),
    ];
    open = [points];
  } else {
    return;
  }

  const geometry = geometryFromContours(closed, open);
  if (geometry.closed.length > 0 || geometry.open.length > 0) out.push({ geometry, name });
}

function parseViewBox(value: string | null): { x: number; y: number; width: number; height: number } | null {
  if (!value) return null;
  const values = value.trim().split(/[\s,]+/).map(Number);
  if (values.length !== 4 || values.some(Number.isNaN) || values[2] <= 0 || values[3] <= 0) return null;
  return { x: values[0], y: values[1], width: values[2], height: values[3] };
}

function parseLength(value: string | null, fallback: number): number {
  if (!value) return fallback;
  const match = value.trim().match(/^([\d.+-]+)\s*(mm|cm|in|px)?$/i);
  if (!match) return fallback;
  const number = Number(match[1]);
  if (Number.isNaN(number)) return fallback;
  const unit = (match[2] ?? '').toLowerCase();
  if (unit === 'cm') return number * 10;
  if (unit === 'in') return number * 25.4;
  if (unit === 'px') return number * 0.264583;
  return number;
}

function numberAttr(element: SvgNode, name: string): number {
  const value = attr(element, name);
  return value ? Number.parseFloat(value) || 0 : 0;
}

function parsePoints(value: string): Point[] {
  const values = value.trim().split(/[\s,]+/).map(Number).filter((number) => !Number.isNaN(number));
  const points: Point[] = [];
  for (let index = 0; index + 1 < values.length; index += 2) points.push({ x: values[index], y: values[index + 1] });
  return points;
}

function parseTransform(value: string | null): Matrix {
  if (!value) return IDENTITY;
  let result: Matrix = IDENTITY;
  for (const match of value.matchAll(/([a-zA-Z]+)\s*\(([^)]*)\)/g)) {
    const name = match[1].toLowerCase();
    const args = match[2].split(/[\s,]+/).map(Number).filter((number) => !Number.isNaN(number));
    let next: Matrix = IDENTITY;
    if (name === 'translate') next = [1, 0, 0, 1, args[0] ?? 0, args[1] ?? 0];
    else if (name === 'scale') next = [args[0] ?? 1, 0, 0, args[1] ?? args[0] ?? 1, 0, 0];
    else if (name === 'rotate') {
      const angle = ((args[0] ?? 0) * Math.PI) / 180;
      const cos = Math.cos(angle);
      const sin = Math.sin(angle);
      next = [cos, sin, -sin, cos, 0, 0];
      if (args.length >= 3) {
        const cx = args[1];
        const cy = args[2];
        next = multiply(multiply([1, 0, 0, 1, cx, cy], next), [1, 0, 0, 1, -cx, -cy]);
      }
    } else if (name === 'matrix' && args.length >= 6) next = [args[0], args[1], args[2], args[3], args[4], args[5]];
    result = multiply(result, next);
  }
  return result;
}

function multiply(a: Matrix, b: Matrix): Matrix {
  return [
    a[0] * b[0] + a[2] * b[1],
    a[1] * b[0] + a[3] * b[1],
    a[0] * b[2] + a[2] * b[3],
    a[1] * b[2] + a[3] * b[3],
    a[0] * b[4] + a[2] * b[5] + a[4],
    a[1] * b[4] + a[3] * b[5] + a[5],
  ];
}

function applyMatrix(point: Point, matrix: Matrix): Point {
  return {
    x: matrix[0] * point.x + matrix[2] * point.y + matrix[4],
    y: matrix[1] * point.x + matrix[3] * point.y + matrix[5],
  };
}
