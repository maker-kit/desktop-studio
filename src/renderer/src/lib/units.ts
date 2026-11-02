// 速度单位（D1）：界面按 mm/s 显示（与 xTool 一致），存储与 G-code F 值仍为 mm/min。
// 只在 UI 边界换算；core / cam / .cavo 不变。

export function speedToDisplay(mmPerMin: number): number {
  return Math.round((mmPerMin / 60) * 10) / 10;
}

export function speedFromDisplay(mmPerSecond: number): number {
  return Math.round(mmPerSecond * 60);
}
