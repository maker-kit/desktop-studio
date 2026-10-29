// 图像基础调节：纯 RGBA 像素运算（反色/灰度/亮度/对比度）。
// 纯数组运算、不依赖浏览器 API / OffscreenCanvas / DOM —— 天然可下沉 Worker，
// Worker 与主线程 fallback 共用此核心。输入输出均为 RGBA（Uint8ClampedArray / Uint8Array）。

export interface ImageAdjustOps {
  /** 反色（R/G/B 取反，alpha 不变）。 */
  invert?: boolean;
  /** 灰度（亮度加权，R=G=B）。 */
  grayscale?: boolean;
  /** 亮度增量，范围约 [-100, 100]，0 表示不变。 */
  brightness?: number;
  /** 对比度增量，范围约 [-100, 100]，0 表示不变。 */
  contrast?: number;
}

const clamp = (value: number): number => (value < 0 ? 0 : value > 255 ? 255 : value);

/**
 * 对 RGBA 像素就地应用调节，返回新的 Uint8Array（不改入参）。
 * 处理顺序：灰度 → 反色 → 亮度 → 对比度（固定顺序，保证结果可复现）。
 */
export function applyImageAdjust(rgba: Uint8Array | Uint8ClampedArray, ops: ImageAdjustOps): Uint8Array {
  const out = new Uint8Array(rgba.length);
  const brightness = ops.brightness ?? 0;
  // 对比度因子（标准公式）。
  const c = ops.contrast ?? 0;
  const factor = (259 * (c + 255)) / (255 * (259 - c));
  for (let i = 0; i < rgba.length; i += 4) {
    let r = rgba[i];
    let g = rgba[i + 1];
    let b = rgba[i + 2];
    const a = rgba[i + 3];

    if (ops.grayscale) {
      const gray = 0.299 * r + 0.587 * g + 0.114 * b;
      r = gray;
      g = gray;
      b = gray;
    }
    if (ops.invert) {
      r = 255 - r;
      g = 255 - g;
      b = 255 - b;
    }
    if (brightness !== 0) {
      r += brightness;
      g += brightness;
      b += brightness;
    }
    if (c !== 0) {
      r = factor * (r - 128) + 128;
      g = factor * (g - 128) + 128;
      b = factor * (b - 128) + 128;
    }

    out[i] = clamp(Math.round(r));
    out[i + 1] = clamp(Math.round(g));
    out[i + 2] = clamp(Math.round(b));
    out[i + 3] = a;
  }
  return out;
}
