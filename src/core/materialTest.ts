import type { LaserMode, Point, SceneObject } from './types';
import { DEFAULT_LASER } from './types';
import { createObject } from './commands';
import { geometryFromRect } from './geometry';
import { clampPower } from './laserLimits';

// 材料测试网格（R6）：功率 × 速度矩阵，每格一个方块带各自的加工参数。
// 纯函数：只产出几何与参数；标签文字（需要字体 IO）由调用方按 labelSlots 生成。

export interface MaterialTestParams {
  mode: LaserMode;
  powerMin: number;
  powerMax: number;
  /** 列数（功率档位）。 */
  cols: number;
  /** mm/min（存储单位）。 */
  speedMin: number;
  speedMax: number;
  /** 行数（速度档位）。 */
  rows: number;
  /** 单格边长 mm。 */
  cellSize: number;
  /** 格间距 mm。 */
  gap: number;
  /** 网格左上角（世界坐标）。 */
  origin: Point;
  layerId?: string;
}

export interface MaterialTestLabelSlot {
  kind: 'power' | 'speed';
  /** power：%；speed：mm/min。 */
  value: number;
  /** 标签左上角（世界坐标）与字高。 */
  x: number;
  y: number;
  height: number;
}

export interface MaterialTestGrid {
  cells: SceneObject[];
  labelSlots: MaterialTestLabelSlot[];
  bounds: { x: number; y: number; width: number; height: number };
}

/** 在 [min, max] 上均分 count 档（count=1 时取 min）。 */
export function steps(min: number, max: number, count: number): number[] {
  const n = Math.max(1, Math.floor(count));
  if (n === 1) return [min];
  return Array.from({ length: n }, (_value, index) => min + ((max - min) * index) / (n - 1));
}

const round = (value: number, digits = 1) => Math.round(value * 10 ** digits) / 10 ** digits;

export function buildMaterialTestGrid(params: MaterialTestParams): MaterialTestGrid {
  const cell = Math.max(1, params.cellSize);
  const gap = Math.max(0, params.gap);
  const pitch = cell + gap;
  const labelHeight = Math.max(2, cell * 0.4);
  const labelGutter = labelHeight * 4;
  const powers = steps(clampPower(params.powerMin), clampPower(params.powerMax), params.cols).map((value) => round(value));
  const speeds = steps(Math.max(1, params.speedMin), Math.max(1, params.speedMax), params.rows).map((value) => Math.round(value));
  const gridX = params.origin.x + labelGutter;
  const gridY = params.origin.y + labelHeight * 2;

  const cells: SceneObject[] = [];
  speeds.forEach((speed, row) => {
    powers.forEach((power, col) => {
      const object = createObject(geometryFromRect(0, 0, cell, cell), {
        layerId: params.layerId,
        name: `Test P${power} S${speed}`,
        transform: { x: gridX + col * pitch, y: gridY + row * pitch, scaleX: 1, scaleY: 1, rotation: 0 },
        laser: { ...DEFAULT_LASER, mode: params.mode, power, speed },
      });
      cells.push(object);
    });
  });

  const labelSlots: MaterialTestLabelSlot[] = [
    ...powers.map((value, col) => ({ kind: 'power' as const, value, x: gridX + col * pitch, y: params.origin.y, height: labelHeight })),
    ...speeds.map((value, row) => ({ kind: 'speed' as const, value, x: params.origin.x, y: gridY + row * pitch + (cell - labelHeight) / 2, height: labelHeight })),
  ];

  return {
    cells,
    labelSlots,
    bounds: {
      x: params.origin.x,
      y: params.origin.y,
      width: labelGutter + powers.length * pitch - gap,
      height: labelHeight * 2 + speeds.length * pitch - gap,
    },
  };
}
