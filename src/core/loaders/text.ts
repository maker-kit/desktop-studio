import * as opentypeImport from 'opentype.js';
import type { Geometry2D, Point, SceneFragment } from '../types';
import { geometryBounds, geometryFromContours } from '../geometry';
import { parsePathData } from './svg';
import { fitGeometriesToCanvas } from './common';
import { CavoError } from '../errors';
import { corePlatform } from '../platform';

const opentype: any = opentypeImport;
const fontCache = new Map<string, any>();
let lastFontPath = '';

export async function availableFontPaths(): Promise<string[]> {
  return [...new Set(await corePlatform().fontPaths())];
}

export async function loadFont(path?: string): Promise<{ font: any; path: string }> {
  const candidate = path ?? lastFontPath ?? (await availableFontPaths())[0];
  if (!candidate) throw new CavoError('errors.noFont');
  const cached = fontCache.get(candidate);
  if (cached) {
    lastFontPath = candidate;
    return { font: cached, path: candidate };
  }
  const data = await corePlatform().readFile(candidate);
  const buffer = data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength);
  const font = opentype.parse(buffer);
  fontCache.set(candidate, font);
  lastFontPath = candidate;
  return { font, path: candidate };
}

export const DEFAULT_LINE_HEIGHT = 1.2;

/** 字体纵向度量（em 比例），供原地编辑框对齐基线。 */
export async function fontMetrics(path: string): Promise<{ ascent: number; descent: number }> {
  const { font } = await loadFont(path);
  const upm = font.unitsPerEm || 1000;
  return { ascent: font.ascender / upm, descent: -font.descender / upm };
}

export async function textToFragment(
  text: string,
  size = 32,
  fontPath?: string,
  lineHeight = DEFAULT_LINE_HEIGHT,
): Promise<SceneFragment> {
  const { font, path: resolvedFontPath } = await loadFontForText(text, fontPath);
  const lines = text.split('\n');
  const closed: Point[][] = [];
  const open: Point[][] = [];
  const step = size * Math.max(0.5, lineHeight);
  lines.forEach((line, index) => {
    if (!line.trim()) return;
    const path = font.getPath(line, 0, index * step, size);
    const parts = parsePathData(path.toPathData(2));
    for (const part of parts) {
      const points = part.points.map((point) => ({ x: point.x, y: point.y }));
      // Glyph outlines are closed rings even when the emitted path data omits `Z`.
      if (points.length >= 3) closed.push(points);
      else if (points.length >= 2) open.push(points);
    }
  });
  const geometry = geometryFromContours(closed, open);
  const bounds = geometryBounds(geometry);
  if (bounds.width === 0 && bounds.height === 0) throw new CavoError('errors.emptyText');
  const fragment = fitGeometriesToCanvas([{ geometry, name: text.trim() || 'Text' }], 'Text');
  for (const object of fragment.objects) {
    object.text = {
      content: text,
      fontPath: resolvedFontPath,
      size,
      lineHeight,
    };
  }
  return fragment;
}

export async function textGeometry(text: string, size = 32, fontPath?: string, lineHeight = DEFAULT_LINE_HEIGHT): Promise<Geometry2D> {
  const fragment = await textToFragment(text, size, fontPath, lineHeight);
  return fragment.objects[0]?.geometry ?? geometryFromContours([]);
}

async function loadFontForText(text: string, explicitPath?: string): Promise<{ font: any; path: string }> {
  // 指定字体缺字时（例如英文字体里改成中文）自动换一个能显示的字体，而不是画出缺字。
  if (explicitPath) {
    const chosen = await loadFont(explicitPath);
    if (fontSupports(chosen.font, text)) return chosen;
    const fallback = await loadFontForText(text).catch(() => null);
    return fallback && fontSupports(fallback.font, text) ? fallback : chosen;
  }
  const paths = await availableFontPaths();
  let first: { font: any; path: string } | null = null;
  for (const candidate of paths) {
    try {
      const entry = await loadFont(candidate);
      first ??= entry;
      if (fontSupports(entry.font, text)) return entry;
    } catch {
      // TTC collections and broken font files are skipped; try the next one.
    }
  }
  if (first) return first;
  throw new CavoError('errors.noReadableFont');
}

function fontSupports(font: any, text: string): boolean {
  for (const character of Array.from(text)) {
    if (/\s/.test(character)) continue;
    const glyph = font.charToGlyph?.(character);
    if (!glyph || glyph.index === 0) return false;
  }
  return true;
}
