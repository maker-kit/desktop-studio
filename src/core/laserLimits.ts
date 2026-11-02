// 激光参数硬约束：UI 与 CAM 共用同一处定义（R2）。
// 功率是 0–100 的百分比；超出会让 G-code 的 S 值越过 S_MAX。

export const POWER_MIN = 0;
export const POWER_MAX = 100;

/**
 * 雕刻密度 = 扫描行距 mm（D3：填充雕刻与图像雕刻共用 rasterLineInterval 一个字段）。
 * 未设置时按模式取历史默认值，保证旧工程行为不变：图像 0.1、填充 0.6、深度 1.0。
 */
export function lineInterval(laser: { mode: string; rasterLineInterval?: number }): number {
  if (laser.rasterLineInterval !== undefined && laser.rasterLineInterval > 0) return laser.rasterLineInterval;
  if (laser.mode === 'raster') return 0.1;
  return laser.mode === 'depth' ? 1.0 : 0.6;
}

export function clampPower(power: number): number {
  if (!Number.isFinite(power)) return POWER_MIN;
  return Math.min(POWER_MAX, Math.max(POWER_MIN, power));
}
