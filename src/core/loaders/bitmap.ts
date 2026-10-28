import type { SceneFragment, SceneObject } from '../types';
import { geometryBounds } from '../geometry';
import { parseSvg } from './svg';
import { CavoError } from '../errors';

export async function parseBitmap(bytes: Uint8Array, mime: string, name = 'Bitmap'): Promise<SceneFragment> {
  const svg = await traceToSvg(bytes, mime);
  const filtered = removeLightPaths(svg);
  const fragment = parseSvg(filtered, name);
  const objects = fragment.objects.filter((object) => isMeaningfulObject(object));
  if (objects.length === 0) throw new CavoError('errors.bitmapNoGeometry');
  return { objects };
}

/**
 * 描摹：位图字节 → SVG 字符串。
 * 首选 VTracer（主进程 wasm，质量更好、计算不占 UI 线程，经 cavoNative 桥）；
 * 无 native 桥时（纯浏览器 / 单测 / E2E 无 preload）回退 imagetracerjs。
 */
async function traceToSvg(bytes: Uint8Array, mime: string): Promise<string> {
  const native = typeof window !== 'undefined' ? window.cavoNative?.traceBitmap : undefined;
  if (native) {
    return native(bytes);
  }
  // Fallback：imagetracerjs（依赖 DOM，仅主线程/浏览器可用）。
  const imageData = await imageDataFromBytes(bytes, mime);
  const module = await import('imagetracerjs');
  const ImageTracer: any = (module as any).default ?? module;
  return ImageTracer.imagedataToSVG(imageData, {
    numberofcolors: 2,
    colorsampling: 0,
    colorquantcycles: 1,
    ltres: 1,
    qtres: 1,
    pathomit: 8,
    rightangleenhance: false,
    linefilter: false,
    strokewidth: 0,
    scale: 1,
  });
}

async function imageDataFromBytes(bytes: Uint8Array, mime: string): Promise<ImageData> {
  const blob = new Blob([bytes.slice().buffer], { type: mime || 'image/png' });
  const bitmap = await createImageBitmap(blob);
  const canvas = document.createElement('canvas');
  canvas.width = bitmap.width;
  canvas.height = bitmap.height;
  const context = canvas.getContext('2d');
  if (!context) throw new CavoError('errors.canvasUnavailable');
  context.drawImage(bitmap, 0, 0);
  return context.getImageData(0, 0, canvas.width, canvas.height);
}

function removeLightPaths(svg: string): string {
  const document = new DOMParser().parseFromString(svg, 'image/svg+xml');
  for (const element of Array.from(document.querySelectorAll('path'))) {
    const fill = element.getAttribute('fill') ?? '';
    if (isLightColor(fill)) element.remove();
  }
  return new XMLSerializer().serializeToString(document);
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
