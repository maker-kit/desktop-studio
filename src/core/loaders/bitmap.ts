import type { SceneFragment, SceneObject } from '../types';
import { geometryBounds } from '../geometry';
import { parseSvg } from './svg';
import { CavoError } from '../errors';
import { corePlatform, type SvgNode } from '../platform';

export async function parseBitmap(bytes: Uint8Array, mime: string, name = 'Bitmap'): Promise<SceneFragment> {
  // 描摹链（vtracer 主选 + imagetracerjs 回退）收敛在平台实现，核只要 bytes→SVG。
  const svg = await corePlatform().traceBitmap(bytes, mime);
  const filtered = removeLightPaths(svg);
  const fragment = parseSvg(filtered, name);
  const objects = fragment.objects.filter((object) => isMeaningfulObject(object));
  if (objects.length === 0) throw new CavoError('errors.bitmapNoGeometry');
  return { objects };
}

/** 删掉浅色（接近白）填充的 path——描摹白底产生的噪声轮廓。走平台无关 SvgNode，不碰 DOM。 */
function removeLightPaths(svg: string): string {
  const root = corePlatform().parseSvg(svg);
  pruneLightPaths(root);
  return corePlatform().serializeSvg(root);
}

/** 递归剔除浅色 path 子节点（就地改 children）。 */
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

function isMeaningfulObject(object: SceneObject): boolean {
  const bounds = geometryBounds(object.geometry);
  return bounds.width * bounds.height > 0.01;
}
