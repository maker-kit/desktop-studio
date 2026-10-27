import * as opentypeImport from 'opentype.js';
import type { Geometry2D, SceneFragment } from '../types';
import { geometryBounds, geometryFromContours } from '../geometry';
import { parsePathData } from './svg';
import { fitGeometriesToCanvas } from './common';
import { CavoError } from '../errors';

const opentype: any = opentypeImport;
const fontCache = new Map<string, any>();
let lastFontPath = '';

export async function availableFontPaths(): Promise<string[]> {
  if (!window.cavoNative?.fontPaths) return [];
  return [...new Set(await window.cavoNative.fontPaths())];
}

export async function loadFont(path?: string): Promise<{ font: any; path: string }> {
  const candidate = path ?? lastFontPath ?? (await availableFontPaths())[0];
  if (!candidate) throw new CavoError('errors.noFont');
  const cached = fontCache.get(candidate);
  if (cached) {
    lastFontPath = candidate;
    return { font: cached, path: candidate };
  }
  if (!window.cavoNative?.readFile) throw new CavoError('errors.needsDesktopShell');
  const file = await window.cavoNative.readFile(candidate);
  const buffer = file.data.buffer.slice(file.data.byteOffset, file.data.byteOffset + file.data.byteLength);
  const font = opentype.parse(buffer);
  fontCache.set(candidate, font);
  lastFontPath = candidate;
  return { font, path: candidate };
}

export async function textToFragment(text: string, size = 32, fontPath?: string): Promise<SceneFragment> {
  const { font } = await loadFontForText(text, fontPath);
  const path = font.getPath(text, 0, 0, size);
  const data: string = path.toPathData(2);
  const parts = parsePathData(data);
  const closed = parts
    .filter((part) => part.closed)
    .map((part) => part.points.map((point) => ({ x: point.x, y: point.y })));
  const open = parts
    .filter((part) => !part.closed)
    .map((part) => part.points.map((point) => ({ x: point.x, y: point.y })));
  const geometry = geometryFromContours(closed, open);
  const bounds = geometryBounds(geometry);
  if (bounds.width === 0 && bounds.height === 0) throw new CavoError('errors.emptyText');
  return fitGeometriesToCanvas([{ geometry, name: text.trim() || 'Text' }], 'Text');
}

export async function textGeometry(text: string, size = 32, fontPath?: string): Promise<Geometry2D> {
  const fragment = await textToFragment(text, size, fontPath);
  return fragment.objects[0]?.geometry ?? geometryFromContours([]);
}

async function loadFontForText(text: string, explicitPath?: string): Promise<{ font: any; path: string }> {
  if (explicitPath) return loadFont(explicitPath);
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
