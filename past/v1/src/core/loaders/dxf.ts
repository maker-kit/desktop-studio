import type { Point, SceneFragment } from '../types';
import { geometryFromCircle, geometryFromContours } from '../geometry';
import { fitGeometriesToCanvas } from './common';

interface DxfPair {
  code: number;
  value: string;
}

interface DxfEntity {
  type: string;
  pairs: DxfPair[];
}

export function parseDxf(text: string, sourceName = 'DXF'): SceneFragment {
  const pairs = parsePairs(text);
  const entities: DxfEntity[] = [];
  let inEntities = false;
  let current: DxfEntity | null = null;

  for (const pair of pairs) {
    if (pair.code === 0 && pair.value === 'SECTION') continue;
    if (pair.code === 2 && pair.value === 'ENTITIES') {
      inEntities = true;
      continue;
    }
    if (pair.code === 0 && pair.value === 'ENDSEC' && inEntities) {
      if (current) entities.push(current);
      current = null;
      inEntities = false;
      continue;
    }
    if (!inEntities) continue;
    if (pair.code === 0) {
      if (current) entities.push(current);
      current = { type: pair.value, pairs: [] };
    } else if (current) {
      current.pairs.push(pair);
    }
  }

  const geometries: Array<{ geometry: ReturnType<typeof geometryFromContours>; name?: string }> = [];
  for (let index = 0; index < entities.length; index += 1) {
    const entity = entities[index];
    if (entity.type === 'LINE') {
      const points = [
        { x: numberValue(entity, 10), y: -numberValue(entity, 20) },
        { x: numberValue(entity, 11), y: -numberValue(entity, 21) },
      ];
      geometries.push({ geometry: geometryFromContours([], [points]), name: entityName(entity) });
    } else if (entity.type === 'CIRCLE' || entity.type === 'ARC') {
      const cx = numberValue(entity, 10);
      const cy = -numberValue(entity, 20);
      const radius = numberValue(entity, 40);
      if (entity.type === 'CIRCLE') {
        geometries.push({ geometry: geometryFromCircle(cx, cy, radius), name: entityName(entity) });
      } else {
        let start = numberValue(entity, 50);
        let end = numberValue(entity, 51);
        if (end < start) end += 360;
        const points: Point[] = [];
        const steps = Math.max(8, Math.ceil((end - start) / 4));
        for (let step = 0; step <= steps; step += 1) {
          const angle = ((start + (end - start) * (step / steps)) * Math.PI) / 180;
          points.push({ x: cx + Math.cos(angle) * radius, y: cy - Math.sin(angle) * radius });
        }
        geometries.push({ geometry: geometryFromContours([], [points]), name: entityName(entity) });
      }
    } else if (entity.type === 'LWPOLYLINE') {
      const xs = values(entity, 10);
      const ys = values(entity, 20);
      const points = xs.map((x, pointIndex) => ({ x, y: -(ys[pointIndex] ?? 0) }));
      const closed = (numberValue(entity, 70) & 1) === 1;
      geometries.push({ geometry: geometryFromContours(closed ? [points] : [], closed ? [] : [points]), name: entityName(entity) });
    } else if (entity.type === 'POLYLINE') {
      const points: Point[] = [];
      let cursor = index + 1;
      while (cursor < entities.length && entities[cursor].type === 'VERTEX') {
        points.push({ x: numberValue(entities[cursor], 10), y: -numberValue(entities[cursor], 20) });
        cursor += 1;
      }
      const closed = (numberValue(entity, 70) & 1) === 1;
      if (points.length > 1) {
        geometries.push({ geometry: geometryFromContours(closed ? [points] : [], closed ? [] : [points]), name: entityName(entity) });
      }
      index = Math.max(index, cursor - 1);
    }
  }

  return fitGeometriesToCanvas(geometries as any, sourceName);
}

function parsePairs(text: string): DxfPair[] {
  const lines = text.replace(/\r/g, '').split('\n');
  const pairs: DxfPair[] = [];
  for (let index = 0; index + 1 < lines.length; index += 2) {
    const code = Number.parseInt(lines[index].trim(), 10);
    if (!Number.isNaN(code)) pairs.push({ code, value: lines[index + 1].trim() });
  }
  return pairs;
}

function numberValue(entity: DxfEntity, code: number): number {
  return values(entity, code)[0] ?? 0;
}

function values(entity: DxfEntity, code: number): number[] {
  return entity.pairs.filter((pair) => pair.code === code).map((pair) => Number.parseFloat(pair.value)).filter((value) => !Number.isNaN(value));
}

function entityName(entity: DxfEntity): string {
  return entity.pairs.find((pair) => pair.code === 8)?.value || entity.type;
}
