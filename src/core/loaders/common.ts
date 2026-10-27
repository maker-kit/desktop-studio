import type { Geometry2D, SceneFragment, SceneObject } from '../types';
import { geometryBounds, unionBounds } from '../geometry';
import { createObject } from '../commands';

export function fitGeometriesToCanvas(
  geometries: Array<{ geometry: Geometry2D; name?: string }>,
  sourceName: string,
  canvasSize = 400,
): SceneFragment {
  if (geometries.length === 0) return { objects: [] };
  const allBounds = unionBounds(geometries.map((entry) => geometryBounds(entry.geometry)));
  const maxDimension = Math.max(allBounds.width, allBounds.height, 1);
  const scale = Math.min(1, (canvasSize - 60) / maxDimension);
  const offsetX = (canvasSize - allBounds.width * scale) / 2 - allBounds.x * scale;
  const offsetY = (canvasSize - allBounds.height * scale) / 2 - allBounds.y * scale;
  const objects: SceneObject[] = geometries.map((entry, index) => createObject(entry.geometry, {
    name: entry.name || `${sourceName} ${index + 1}`,
    transform: { x: offsetX, y: offsetY, scaleX: scale, scaleY: scale, rotation: 0 },
  }));
  return { objects };
}

export function formatFromName(name: string): 'svg' | 'dxf' | 'bitmap' | 'cavo' | 'unknown' {
  const extension = name.toLowerCase().split('.').pop();
  if (extension === 'svg') return 'svg';
  if (extension === 'dxf') return 'dxf';
  if (['png', 'jpg', 'jpeg', 'webp', 'bmp'].includes(extension ?? '')) return 'bitmap';
  if (extension === 'cavo') return 'cavo';
  return 'unknown';
}
