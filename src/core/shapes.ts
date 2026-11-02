import type { Geometry2D, Point } from './types';
import { geometryFromContours } from './geometry';

// 基础图形（R13）：线条 / 正多边形 / 星形。纯函数，局部坐标以原点为中心（线条为两端点）。

export function regularPolygon(sides: number, radius: number): Geometry2D {
  const count = Math.max(3, Math.floor(sides));
  const points: Point[] = Array.from({ length: count }, (_value, index) => {
    const angle = -Math.PI / 2 + (2 * Math.PI * index) / count;
    return { x: radius * Math.cos(angle), y: radius * Math.sin(angle) };
  });
  return geometryFromContours([points]);
}

export function star(points: number, outerRadius: number, innerRadius: number): Geometry2D {
  const count = Math.max(3, Math.floor(points));
  const contour: Point[] = Array.from({ length: count * 2 }, (_value, index) => {
    const radius = index % 2 === 0 ? outerRadius : innerRadius;
    const angle = -Math.PI / 2 + (Math.PI * index) / count;
    return { x: radius * Math.cos(angle), y: radius * Math.sin(angle) };
  });
  return geometryFromContours([contour]);
}

export function line(from: Point, to: Point): Geometry2D {
  return geometryFromContours([], [[{ ...from }, { ...to }]]);
}
