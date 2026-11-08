import type { SceneFragment, SceneObject } from '../types';
import { DEFAULT_LASER } from '../types';
import { geometryBounds, geometryFromRect } from '../geometry';
import { createObject } from '../commands';
import { svgGeometries } from './svg';
import { CavoError } from '../errors';
import { corePlatform, type SvgNode } from '../platform';

/** 位图导入的物理尺寸：0.1 mm/像素（254 DPI）。超出画布时等比缩小。 */
export const BITMAP_MM_PER_PIXEL = 0.1;
const FIT_LIMIT_MM = 340;

/**
 * D2：位图导入后保留为位图对象——几何是图片外框矩形（局部 mm），像素经 sourceAssetId 回取。
 * 默认“图像雕刻”：若沿用 DEFAULT_LASER（切割），导出会把图片外框直接切出来。
 */
export async function parseBitmap(
  bytes: Uint8Array,
  mime: string,
  name = 'Bitmap',
  assetId?: string,
  canvas = { width: 400, height: 400 },
): Promise<SceneFragment> {
  const image = await corePlatform().decodeImage(bytes, mime);
  if (image.width === 0 || image.height === 0) throw new CavoError('errors.bitmapNoGeometry');
  let width = image.width * BITMAP_MM_PER_PIXEL;
  let height = image.height * BITMAP_MM_PER_PIXEL;
  const fit = Math.min(1, FIT_LIMIT_MM / Math.max(width, height));
  width *= fit;
  height *= fit;
  const object = createObject(geometryFromRect(0, 0, width, height), {
    name,
    transform: { x: (canvas.width - width) / 2, y: (canvas.height - height) / 2, scaleX: 1, scaleY: 1, rotation: 0 },
    laser: { ...DEFAULT_LASER, mode: 'raster' },
  });
  if (assetId) {
    object.sourceAssetId = assetId;
    object.bitmap = true;
  }
  return { objects: [object] };
}

/**
 * 描摹（显式动作）：位图字节 → 矢量对象，落在位图对象原位（含缩放/旋转）。
 * bytes 由调用方给（通常是已应用图像调节的像素），imageWidth 为其像素宽。
 */
export async function traceBitmapObject(
  source: SceneObject,
  bytes: Uint8Array,
  mime: string,
  imageWidth: number,
): Promise<SceneObject[]> {
  const svg = await corePlatform().traceBitmap(bytes, mime);
  const root = corePlatform().parseSvg(svg);
  pruneLightPaths(root);
  const geometries = svgGeometries(corePlatform().serializeSvg(root)).filter((entry) => {
    const bounds = geometryBounds(entry.geometry);
    return bounds.width * bounds.height > 0.01;
  });
  if (geometries.length === 0) throw new CavoError('errors.bitmapNoGeometry');
  // 描摹坐标是像素；位图对象的局部矩形从 (0,0) 开始，所以像素 × (局部宽 / 像素宽) 即局部 mm。
  const local = geometryBounds(source.geometry);
  const mmPerPixel = imageWidth > 0 ? local.width / imageWidth : BITMAP_MM_PER_PIXEL;
  return geometries.map((entry, index) => createObject(entry.geometry, {
    layerId: source.layerId,
    name: `${source.name} · ${index + 1}`,
    transform: {
      x: source.transform.x,
      y: source.transform.y,
      scaleX: source.transform.scaleX * mmPerPixel,
      scaleY: source.transform.scaleY * mmPerPixel,
      rotation: source.transform.rotation,
    },
  }));
}

/** 递归剔除浅色 path（描摹白底产生的噪声轮廓）。走平台无关 SvgNode，不碰 DOM。 */
function pruneLightPaths(node: SvgNode): void {
  node.children = node.children.filter((child) => {
    if (child.tag === 'path' && isLightColor(child.attrs.fill ?? '')) return false;
    pruneLightPaths(child);
    return true;
  });
}

function isLightColor(value: string): boolean {
  const rgb = value.match(/rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)/i);
  if (rgb) {
    const [r, g, b] = [Number(rgb[1]), Number(rgb[2]), Number(rgb[3])];
    return r > 235 && g > 235 && b > 235;
  }
  const hex = value.match(/^#([0-9a-f]{6})$/i);
  if (hex) {
    const number = Number.parseInt(hex[1], 16);
    const r = (number >> 16) & 255;
    const g = (number >> 8) & 255;
    const b = number & 255;
    return r > 235 && g > 235 && b > 235;
  }
  return value === 'white' || value === '#fff' || value === '#ffffff';
}
