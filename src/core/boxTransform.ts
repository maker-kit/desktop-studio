import type { Geometry2D, Rect, SceneObject, Transform } from './types';
import { geometryBounds, transformGeometry } from './geometry';

// 对象上下文栏（R7）的尺寸/位置数值编辑：以世界包围盒（mm）为准。
// W/H 换算成 scale，再平移使包围盒左上角落在目标位置（默认保持不动）。
// 旋转对象按 AABB 近似（与 v8 手柄缩放同口径）。

export const MIN_BOX_SCALE = 0.05;

export function worldBounds(object: SceneObject): Rect {
  return geometryBounds(transformGeometry(object.geometry, object.transform));
}

export interface BoxTarget {
  x?: number;
  y?: number;
  width?: number;
  height?: number;
}

export function fitTransformToBox(object: SceneObject, target: BoxTarget): Transform {
  const before = worldBounds(object);
  const ratio = (next: number | undefined, current: number) =>
    next === undefined || current <= 0 || !Number.isFinite(next) || next <= 0 ? 1 : next / current;
  const sign = (value: number) => (value < 0 ? -1 : 1);
  const clampScale = (value: number) => sign(value) * Math.max(MIN_BOX_SCALE, Math.abs(value));
  const scaled: Transform = {
    ...object.transform,
    scaleX: clampScale(object.transform.scaleX * ratio(target.width, before.width)),
    scaleY: clampScale(object.transform.scaleY * ratio(target.height, before.height)),
  };
  const after = geometryBounds(transformGeometry(object.geometry, scaled));
  return {
    ...scaled,
    x: scaled.x + (target.x ?? before.x) - after.x,
    y: scaled.y + (target.y ?? before.y) - after.y,
  };
}

/**
 * 以几何自身包围盒中心为轴镜像（局部坐标），轮廓点序反转以保持绕向。
 * 用镜像几何而不是负 scale：v8 手柄缩放有“防负”下限，负 scale 会让命中与缩放数学失效。
 */
export function mirrorGeometry(geometry: Geometry2D, axis: 'horizontal' | 'vertical'): Geometry2D {
  const bounds = geometryBounds(geometry);
  const cx = bounds.x + bounds.width / 2;
  const cy = bounds.y + bounds.height / 2;
  const flip = (point: { x: number; y: number }) =>
    axis === 'horizontal' ? { x: 2 * cx - point.x, y: point.y } : { x: point.x, y: 2 * cy - point.y };
  const node = (entry: Geometry2D['closed'][number]): Geometry2D['closed'][number] => ({
    contour: entry.contour.map(flip).reverse(),
    holes: entry.holes.map(node),
  });
  return {
    ...geometry,
    closed: geometry.closed.map(node),
    open: geometry.open.map((path) => path.map(flip)),
  };
}
