import Clipper2Z from 'clipper2-wasm';
import wasmDataUrl from 'clipper2-wasm/dist/es/clipper2z.wasm?inline';
import type { ContourNode, Geometry2D, Point, SceneObject } from './types';
import { contourArea, geometryFromContours, transformGeometry } from './geometry';

const SCALE = 10000;

type ClipperModule = Awaited<ReturnType<typeof Clipper2Z>>;

let clipper: ClipperModule | null = null;
let clipperPromise: Promise<ClipperModule> | null = null;

export async function initGeometryOps(): Promise<void> {
  if (clipper) return;
  clipperPromise ??= (async () => {
    const binary = decodeWasmDataUrl(wasmDataUrl);
    return Clipper2Z({ wasmBinary: binary }) as unknown as Promise<ClipperModule>;
  })();
  clipper = await clipperPromise;
}

function engine(): ClipperModule {
  if (!clipper) throw new Error('Geometry engine is not initialized');
  return clipper;
}

type BooleanOp = 'union' | 'intersect' | 'difference';

export function booleanGeometry(objects: SceneObject[], operation: BooleanOp): Geometry2D {
  // 把对象变换到世界坐标后，委托给纯几何入口（供 Worker 复用同一算法）。
  return booleanGeometries(
    objects.map((object) => transformGeometry(object.geometry, object.transform)),
    operation,
  );
}

/**
 * 纯数据布尔入口：接受「已在世界坐标」的几何数组。
 * 与 booleanGeometry 共用同一 clipper 算法，仅入口形态不同（供 Web Worker 下沉调用）。
 */
export function booleanGeometries(geometries: Geometry2D[], operation: BooleanOp): Geometry2D {
  if (geometries.length === 0) return { closed: [], open: [], unit: 'mm', origin: { x: 0, y: 0 } };
  if (geometries.length === 1) return cloneWorldGeometry(geometries[0]);

  const C = engine();
  const sets: any[] = [];
  try {
    for (const geometry of geometries) {
      const raw = toPaths64(orientedContours(geometry));
      const normalized = C.UnionSelf64(raw, C.FillRule.NonZero);
      raw.delete();
      sets.push(normalized);
    }

    let accumulated = sets[0];
    sets[0] = null;
    for (let index = 1; index < sets.length; index += 1) {
      const next = sets[index];
      sets[index] = null;
      const fn = operation === 'union'
        ? C.Union64
        : operation === 'intersect'
          ? C.Intersect64
          : C.Difference64;
      const result = fn(accumulated, next, C.FillRule.NonZero);
      accumulated.delete();
      next.delete();
      accumulated = result;
    }
    return fromPaths64(accumulated);
  } finally {
    for (const set of sets) set?.delete();
  }
}

export function offsetGeometry(geometry: Geometry2D, delta: number): Geometry2D {
  const C = engine();
  const paths = toPaths64(orientedContours(geometry));
  if (paths.size() === 0) {
    paths.delete();
    return geometry;
  }
  const solution = C.InflatePaths64(
    paths,
    delta * SCALE,
    C.JoinType.Round,
    C.EndType.Polygon,
    2,
    0.25 * SCALE,
  );
  paths.delete();
  const result = fromPaths64(solution);
  result.open = geometry.open.map((path) => path.map((point) => ({ ...point })));
  return result;
}

function toPaths64(contours: Point[][]): any {
  const C = engine();
  const paths = new C.Paths64();
  for (const contour of contours) {
    if (contour.length < 3) continue;
    const flat = contour.flatMap((point) => [Math.round(point.x * SCALE), Math.round(point.y * SCALE)]);
    const path = C.MakePath64(flat);
    paths.push_back(path);
    path.delete();
  }
  return paths;
}

function fromPaths64(paths: any): Geometry2D {
  const contours: Point[][] = [];
  for (let index = 0; index < paths.size(); index += 1) {
    const path = paths.get(index);
    const view = path.view();
    const contour: Point[] = [];
    for (let offset = 0; offset < view.length; offset += 3) {
      contour.push({ x: Number(view[offset]) / SCALE, y: Number(view[offset + 1]) / SCALE });
    }
    if (contour.length >= 3) contours.push(contour);
    path.delete();
  }
  paths.delete();
  return geometryFromContours(contours);
}

function orientedContours(geometry: Geometry2D): Point[][] {
  const contours: Point[][] = [];
  const visit = (node: ContourNode, depth: number): void => {
    const contour = node.contour.map((point) => ({ ...point }));
    if (contour.length >= 3) {
      const positive = depth % 2 === 0;
      const area = contourArea(contour);
      if (area !== 0 && (area > 0) !== positive) contour.reverse();
      contours.push(contour);
    }
    for (const hole of node.holes) visit(hole, depth + 1);
  };
  for (const node of geometry.closed) visit(node, 0);
  return contours;
}

function cloneWorldGeometry(geometry: Geometry2D): Geometry2D {
  const cloneNode = (node: ContourNode): ContourNode => ({
    contour: node.contour.map((point) => ({ ...point })),
    holes: node.holes.map(cloneNode),
  });
  return {
    closed: geometry.closed.map(cloneNode),
    open: geometry.open.map((path) => path.map((point) => ({ ...point }))),
    unit: geometry.unit,
    origin: { ...geometry.origin },
  };
}

function decodeWasmDataUrl(dataUrl: string): Uint8Array {
  const comma = dataUrl.indexOf(',');
  if (comma < 0) throw new Error('Invalid inline WASM asset');
  const binary = atob(dataUrl.slice(comma + 1));
  const bytes = new Uint8Array(binary.length);
  for (let index = 0; index < binary.length; index += 1) bytes[index] = binary.charCodeAt(index);
  return bytes;
}
