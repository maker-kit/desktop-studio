// 激光参数硬约束：UI 与 CAM 共用同一处定义（R2）。
// 功率是 0–100 的百分比；超出会让 G-code 的 S 值越过 S_MAX。

export const POWER_MIN = 0;
export const POWER_MAX = 100;

export function clampPower(power: number): number {
  if (!Number.isFinite(power)) return POWER_MIN;
  return Math.min(POWER_MAX, Math.max(POWER_MIN, power));
}
