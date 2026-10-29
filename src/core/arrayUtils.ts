// 阵列：对选中对象按方形（行列）或环形（绕中心）生成副本。
// 纯函数：输入源对象 + 参数，输出副本 SceneObject[]（各自带偏移/旋转后的 transform）。
// 落库复用 AddObjectsCommand（不新增命令类）；副本生成是主线程纯逻辑，不需 Worker。

import type { Point, SceneObject } from './types';
import { makeId } from './commands';

export interface SquareArrayParams {
  rows: number;
  cols: number;
  /** 列间距（mm），相邻副本在 x 方向的位移。 */
  gapX: number;
  /** 行间距（mm），相邻副本在 y 方向的位移。 */
  gapY: number;
}

export interface RadialArrayParams {
  /** 副本总数（含原位的那一份），实际新增 count-1 份。 */
  count: number;
  /** 环形半径（mm）。 */
  radius: number;
  /** 是否让每个副本随角度旋转（朝外）。 */
  rotateToCenter?: boolean;
  /** 环心（世界坐标 mm）。不传则用源对象自身位置为环心。 */
  center?: Point;
}

function copyObject(source: SceneObject, index: number): SceneObject {
  const copy = structuredClone(source);
  copy.id = makeId('obj');
  copy.name = `${source.name} #${index}`;
  // 焊接/文字无关；阵列副本保留原 text 元数据（仍是独立对象）。
  return copy;
}

/**
 * 方形阵列：对每个源对象生成 rows×cols 栅格副本。
 * 跳过 (0,0) 原位单元（原对象留在原处），故每个源对象新增 rows*cols-1 份。
 * rows/cols < 1 视为 1。
 */
export function squareArrayCopies(sources: SceneObject[], params: SquareArrayParams): SceneObject[] {
  const rows = Math.max(1, Math.floor(params.rows));
  const cols = Math.max(1, Math.floor(params.cols));
  const copies: SceneObject[] = [];
  for (const source of sources) {
    let n = 0;
    for (let row = 0; row < rows; row += 1) {
      for (let col = 0; col < cols; col += 1) {
        if (row === 0 && col === 0) continue;
        n += 1;
        const copy = copyObject(source, n);
        copy.transform.x = source.transform.x + col * params.gapX;
        copy.transform.y = source.transform.y + row * params.gapY;
        copies.push(copy);
      }
    }
  }
  return copies;
}

/**
 * 环形阵列：对每个源对象绕 center（或自身位置）等角度生成 count-1 份副本。
 * 第 0 份为原位（跳过），新增第 1..count-1 份。count < 2 时无副本。
 */
export function radialArrayCopies(sources: SceneObject[], params: RadialArrayParams): SceneObject[] {
  const count = Math.max(1, Math.floor(params.count));
  if (count < 2) return [];
  const copies: SceneObject[] = [];
  for (const source of sources) {
    const center = params.center ?? { x: source.transform.x, y: source.transform.y };
    // 原位角度基于源对象相对环心的方向；半径由参数决定。
    const baseAngle = Math.atan2(source.transform.y - center.y, source.transform.x - center.x);
    const step = (Math.PI * 2) / count;
    for (let i = 1; i < count; i += 1) {
      const angle = baseAngle + step * i;
      const copy = copyObject(source, i);
      copy.transform.x = center.x + Math.cos(angle) * params.radius;
      copy.transform.y = center.y + Math.sin(angle) * params.radius;
      if (params.rotateToCenter) {
        copy.transform.rotation = source.transform.rotation + (step * i * 180) / Math.PI;
      }
      copies.push(copy);
    }
  }
  return copies;
}

/** 测距：两点欧氏距离（mm）。纯只读工具，不涉及 SceneState。 */
export function measureDistance(a: Point, b: Point): number {
  return Math.hypot(b.x - a.x, b.y - a.y);
}
