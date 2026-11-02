import type { Rect, RasterRow, RasterSegment } from './types';

// 真 2.5D 的核：逐像素灰度 → 功率调制。纯函数，零平台依赖。
// 本质：每个加工点的功率由该点图像灰度决定（深色高功率/深雕，浅色低功率，白跳过），
// 不是对象整体缩一个标量——这是与伪 2.5D 的分水岭。

/** 平台无关的灰度栅格源：图像在画布 mm 坐标的位置 + 每像素 0–255 灰度。 */
export interface RasterSource {
  width: number;          // 像素宽
  height: number;         // 像素高
  gray: Uint8Array;       // 长 width*height，0=黑 255=白
  worldRect: Rect;        // 图像在画布上的世界矩形（mm）
}

/** 灰度→功率映射参数。gamma 可配：不同材料灰度→功率响应不同（裁决补充）。 */
export interface RasterMap {
  minPower: number;       // 白端功率（默认 0 = 不烧）
  maxPower: number;       // 黑端功率（默认取对象 laser.power）
  gamma: number;          // 灰度→功率曲线，1=线性
  white: number;          // ≥此灰度视为白、跳过（默认 250）
}

/**
 * RGBA → 单通道灰度（亮度加权，与 imageOps 一致），按 alpha 合成到白底：
 * 全透明 = 白（不加工），半透明按比例变浅（不透明度调节会让雕刻变浅，R9d）。
 */
export function rgbaToGray(rgba: Uint8Array | Uint8ClampedArray, width: number, height: number): Uint8Array {
  const gray = new Uint8Array(width * height);
  for (let i = 0, p = 0; p < width * height; i += 4, p += 1) {
    const a = rgba[i + 3] / 255;
    const luminance = 0.299 * rgba[i] + 0.587 * rgba[i + 1] + 0.114 * rgba[i + 2];
    gray[p] = Math.round(luminance * a + 255 * (1 - a));
  }
  return gray;
}

/**
 * Jarvis-Judice-Ninke 误差扩散（R9f）：灰度 → 只有 0/255 两级。
 * 激光只能开/关时，用点的疏密表现灰度。
 */
export function ditherJarvis(gray: Uint8Array, width: number, height: number): Uint8Array {
  const buffer = Float32Array.from(gray);
  const out = new Uint8Array(gray.length);
  const kernel: Array<[number, number, number]> = [
    [1, 0, 7], [2, 0, 5],
    [-2, 1, 3], [-1, 1, 5], [0, 1, 7], [1, 1, 5], [2, 1, 3],
    [-2, 2, 1], [-1, 2, 3], [0, 2, 5], [1, 2, 3], [2, 2, 1],
  ];
  for (let y = 0; y < height; y += 1) {
    for (let x = 0; x < width; x += 1) {
      const index = y * width + x;
      const value = buffer[index] < 128 ? 0 : 255;
      out[index] = value;
      const error = buffer[index] - value;
      for (const [dx, dy, weight] of kernel) {
        const xx = x + dx;
        const yy = y + dy;
        if (xx < 0 || xx >= width || yy >= height) continue;
        buffer[yy * width + xx] += (error * weight) / 48;
      }
    }
  }
  return out;
}

export const DEFAULT_RASTER_MAP: RasterMap = {
  minPower: 0,
  maxPower: 100,
  gamma: 1,
  white: 250,
};

/**
 * 灰度(0黑–255白) → 功率(0–100)。深色高功率。
 * white 以上视为不加工（返回 0）。gamma 弯曲灰度响应曲线。
 */
export function grayToPower(gray: number, map: RasterMap): number {
  if (gray >= map.white) return 0;
  const t = 1 - gray / 255;                 // 0(白)..1(黑)
  const shaped = Math.pow(t, map.gamma);
  return map.minPower + (map.maxPower - map.minPower) * shaped;
}

/** 功率量化步进（%）：相邻像素功率差小于此值即视为同功率，合并成段，控 G-code 体积。 */
const POWER_QUANTUM = 1;

/**
 * 栅格扫描 → 变功率行。
 * 按 lineInterval(mm) 逐行，每行映射到图像像素行，沿 x 逐像素取功率，
 * 连续同功率(量化)像素合并成段，白像素(功率0)跳过。
 * scanMode='bi' 时奇偶行方向交替（段的 x0/x1 顺序反转），减空走。
 */
export function rasterScan(
  source: RasterSource,
  map: RasterMap,
  lineInterval: number,
  scanMode: 'uni' | 'bi' = 'bi',
): RasterRow[] {
  const { width, height, gray, worldRect } = source;
  if (width <= 0 || height <= 0 || gray.length < width * height) return [];
  const step = Math.max(0.01, lineInterval);
  const rows: RasterRow[] = [];
  const pxPerMmX = width / worldRect.width;
  let rowIndex = 0;

  for (let wy = worldRect.y + step / 2; wy < worldRect.y + worldRect.height; wy += step, rowIndex += 1) {
    // 世界 y → 图像像素行（最近邻）。
    const py = Math.min(height - 1, Math.max(0, Math.floor(((wy - worldRect.y) / worldRect.height) * height)));
    const base = py * width;

    // 沿 x 逐像素量化功率，连续同功率合段。
    const segments: RasterSegment[] = [];
    let segStartPx = 0;
    let segPower = quantize(grayToPower(gray[base], map));
    for (let px = 1; px <= width; px += 1) {
      const power = px < width ? quantize(grayToPower(gray[base + px], map)) : -1;
      if (power !== segPower) {
        if (segPower > 0) {
          segments.push({
            x0: worldRect.x + (segStartPx / pxPerMmX),
            x1: worldRect.x + (px / pxPerMmX),
            power: segPower,
          });
        }
        segStartPx = px;
        segPower = power;
      }
    }

    if (segments.length === 0) continue;
    // 双向扫描：偶数行正向、奇数行反向（反转段顺序并各自翻 x0/x1），减空走。
    if (scanMode === 'bi' && rowIndex % 2 === 1) {
      segments.reverse();
      for (const seg of segments) {
        const { x0, x1 } = seg;
        seg.x0 = x1;
        seg.x1 = x0;
      }
    }
    rows.push({ y: wy, segments });
  }
  return rows;
}

function quantize(power: number): number {
  return Math.round(power / POWER_QUANTUM) * POWER_QUANTUM;
}
