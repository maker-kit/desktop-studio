// 图像调节：纯 RGBA 像素运算。纯数组运算、不依赖浏览器 API / DOM —— Worker 与主线程共用。
// 输入输出均为 RGBA（Uint8ClampedArray / Uint8Array）。参数缺省 = 不改。

export interface ImageAdjustOps {
  /** 反色（R/G/B 取反，alpha 不变）。 */
  invert?: boolean;
  /** 灰度（亮度加权，R=G=B）。 */
  grayscale?: boolean;
  /** 亮度增量，约 [-100, 100]。 */
  brightness?: number;
  /** 对比度增量，约 [-100, 100]。 */
  contrast?: number;
  /** 饱和度，[-100, 100]；-100 = 完全去色。 */
  saturation?: number;
  /** 色温，[-100, 100]；正 = 偏暖（加红减蓝）。 */
  temperature?: number;
  /** 色调，[-100, 100]；正 = 偏品红（减绿）。 */
  tint?: number;
  /** 清晰度，[-100, 100]；正 = 锐化，负 = 模糊（3×3）。需要传宽度。 */
  sharpness?: number;
  /** 不透明度 0–100，默认 100。 */
  opacity?: number;
}

const clamp = (value: number): number => (value < 0 ? 0 : value > 255 ? 255 : value);

/** 调节参数是否全部为缺省值（缺省 = 原图，可跳过运算）。 */
export function isIdentityAdjust(ops: ImageAdjustOps | undefined): boolean {
  if (!ops) return true;
  return !ops.invert
    && !ops.grayscale
    && !ops.brightness
    && !ops.contrast
    && !ops.saturation
    && !ops.temperature
    && !ops.tint
    && !ops.sharpness
    && (ops.opacity === undefined || ops.opacity >= 100);
}

/**
 * 返回新的 RGBA（不改入参）。固定顺序保证可复现：
 * 灰度 → 反色 → 亮度 → 对比度 → 饱和度 → 色温 → 色调 → 清晰度（邻域）→ 不透明度。
 * width 只有清晰度需要；不传则跳过清晰度。
 */
export function applyImageAdjust(rgba: Uint8Array | Uint8ClampedArray, ops: ImageAdjustOps, width?: number): Uint8Array {
  const out = new Uint8Array(rgba.length);
  const brightness = ops.brightness ?? 0;
  const c = ops.contrast ?? 0;
  const factor = (259 * (c + 255)) / (255 * (259 - c));
  const saturation = 1 + (ops.saturation ?? 0) / 100;
  const warm = ((ops.temperature ?? 0) / 100) * 40;
  const tint = ((ops.tint ?? 0) / 100) * 40;
  for (let i = 0; i < rgba.length; i += 4) {
    let r = rgba[i];
    let g = rgba[i + 1];
    let b = rgba[i + 2];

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
    if (saturation !== 1) {
      const gray = 0.299 * r + 0.587 * g + 0.114 * b;
      r = gray + (r - gray) * saturation;
      g = gray + (g - gray) * saturation;
      b = gray + (b - gray) * saturation;
    }
    if (warm !== 0) {
      r += warm;
      b -= warm;
    }
    if (tint !== 0) {
      g -= tint;
    }

    out[i] = clamp(Math.round(r));
    out[i + 1] = clamp(Math.round(g));
    out[i + 2] = clamp(Math.round(b));
    out[i + 3] = rgba[i + 3];
  }
  const sharpened = ops.sharpness && width ? sharpen(out, width, ops.sharpness) : out;
  const opacity = ops.opacity ?? 100;
  if (opacity < 100) {
    const k = Math.max(0, opacity) / 100;
    for (let i = 3; i < sharpened.length; i += 4) sharpened[i] = Math.round(sharpened[i] * k);
  }
  return sharpened;
}

/** 反锐化掩模：out = p + k·(p − 3×3 均值)。k<0 趋向模糊（k=−1 即 3×3 均值）。 */
function sharpen(rgba: Uint8Array, width: number, amount: number): Uint8Array {
  const height = Math.floor(rgba.length / 4 / width);
  const k = Math.max(-100, Math.min(100, amount)) / 100;
  const out = new Uint8Array(rgba);
  for (let y = 0; y < height; y += 1) {
    for (let x = 0; x < width; x += 1) {
      for (let channel = 0; channel < 3; channel += 1) {
        let sum = 0;
        let count = 0;
        for (let dy = -1; dy <= 1; dy += 1) {
          const yy = y + dy;
          if (yy < 0 || yy >= height) continue;
          for (let dx = -1; dx <= 1; dx += 1) {
            const xx = x + dx;
            if (xx < 0 || xx >= width) continue;
            sum += rgba[(yy * width + xx) * 4 + channel];
            count += 1;
          }
        }
        const index = (y * width + x) * 4 + channel;
        out[index] = clamp(Math.round(rgba[index] + k * (rgba[index] - sum / count)));
      }
    }
  }
  return out;
}
