// 选中框四角手柄缩放的纯数学：对角锚定 + Shift 等比 + 下限保护。
// 抽成纯函数便于单测、避免交互 hook 膨胀（不碰 core/命令）。
//
// 坐标约定：本期仅处理无旋转对象的轴对齐缩放（spec 不做旋转手柄）。
// 世界点（无旋转）= 局部点 * scale + translate，故世界包围盒随 scale 线性伸缩，
// 由"原世界包围盒 + 原 transform"可还原几何局部包围盒，进而反推新 scale 与新 translate。

import type { Rect, Transform } from '../../../core/types';

export type HandleCorner = 'tl' | 'tr' | 'bl' | 'br';

export interface ResizeInput {
  corner: HandleCorner;
  /** 指针世界坐标。 */
  pointer: { x: number; y: number };
  /** 缩放前的 transform。 */
  transform: Transform;
  /** 缩放前的对象世界包围盒。 */
  worldBounds: Rect;
  /** Shift：等比缩放（锁宽高比）。 */
  shift: boolean;
}

export interface ResizeResult {
  scaleX: number;
  scaleY: number;
  x: number;
  y: number;
}

/** scale 下限，防缩到 0 / 负值导致几何塌缩或翻转。 */
export const MIN_SCALE = 0.05;

/** 对角锚点（与拖拽角相对的角）的世界坐标。 */
export function anchorFor(corner: HandleCorner, bounds: Rect): { x: number; y: number } {
  const left = bounds.x;
  const right = bounds.x + bounds.width;
  const top = bounds.y;
  const bottom = bounds.y + bounds.height;
  switch (corner) {
    case 'br': return { x: left, y: top };
    case 'bl': return { x: right, y: top };
    case 'tr': return { x: left, y: bottom };
    case 'tl': return { x: right, y: bottom };
  }
}

/**
 * 由拖拽角、指针、原 transform、原世界包围盒算出新的 {scaleX,scaleY,x,y}。
 * - 对角锚定：与拖拽角相对的角在缩放前后世界坐标不变。
 * - Shift：按较大比例等比缩放。
 * - 下限保护：缩放比不低于 MIN_SCALE/原尺寸对应的比例，且 scale 不低于 MIN_SCALE。
 */
export function computeResize(input: ResizeInput): ResizeResult {
  const { corner, pointer, transform, worldBounds, shift } = input;
  const anchor = anchorFor(corner, worldBounds);

  const oldWidth = worldBounds.width;
  const oldHeight = worldBounds.height;
  // 退化包围盒（线/点）不参与该方向缩放，保持原值。
  const safeW = Math.abs(oldWidth) < 1e-6 ? 0 : oldWidth;
  const safeH = Math.abs(oldHeight) < 1e-6 ? 0 : oldHeight;

  const newWidth = Math.abs(pointer.x - anchor.x);
  const newHeight = Math.abs(pointer.y - anchor.y);

  let ratioX = safeW === 0 ? 1 : newWidth / safeW;
  let ratioY = safeH === 0 ? 1 : newHeight / safeH;

  if (shift) {
    // 等比：取两方向中较大的比例，锁宽高比（仅对有效方向生效）。
    const ratio = Math.max(safeW === 0 ? 0 : ratioX, safeH === 0 ? 0 : ratioY) || 1;
    if (safeW !== 0) ratioX = ratio;
    if (safeH !== 0) ratioY = ratio;
  }

  let scaleX = transform.scaleX * ratioX;
  let scaleY = transform.scaleY * ratioY;

  // 下限保护：保持符号，绝对值不低于 MIN_SCALE。
  scaleX = clampScale(scaleX, transform.scaleX);
  scaleY = clampScale(scaleY, transform.scaleY);

  // 还原几何局部包围盒的左上角（无旋转）：localLeft = (worldLeft - tx) / scaleX。
  // 新 translate 使锚点角世界坐标不变。
  const { x, y } = translateForAnchor(corner, anchor, transform, worldBounds, scaleX, scaleY);
  return { scaleX, scaleY, x, y };
}

function clampScale(next: number, original: number): number {
  const sign = (original < 0 ? -1 : 1);
  const magnitude = Math.max(MIN_SCALE, Math.abs(next));
  return sign * magnitude;
}

/**
 * 计算新 transform.x/y，使对角锚点的世界坐标在缩放前后保持不变。
 * 无旋转下：worldX = localX * scaleX + tx。
 * 几何局部坐标由原 transform 还原：localX = (worldX_old - tx_old) / scaleX_old。
 */
function translateForAnchor(
  corner: HandleCorner,
  anchor: { x: number; y: number },
  transform: Transform,
  worldBounds: Rect,
  newScaleX: number,
  newScaleY: number,
): { x: number; y: number } {
  // 锚点角对应的几何局部坐标（用原 transform 还原）。
  // 原 scale 为 0 时无法还原局部坐标，退回锚点自身（不位移），避免 NaN/误放。
  const safeSx = Math.abs(transform.scaleX) < 1e-9 ? 1 : transform.scaleX;
  const safeSy = Math.abs(transform.scaleY) < 1e-9 ? 1 : transform.scaleY;
  const localAnchorX = (anchor.x - transform.x) / safeSx;
  const localAnchorY = (anchor.y - transform.y) / safeSy;
  // 新 translate 使该局部点仍映射到同一世界坐标。
  return {
    x: anchor.x - localAnchorX * newScaleX,
    y: anchor.y - localAnchorY * newScaleY,
  };
}
