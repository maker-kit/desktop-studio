import type {
  AssetRef,
  Command,
  ContourNode,
  Geometry2D,
  LaserAttr,
  Layer,
  Point,
  ProjectState,
  SceneObject,
  Transform,
} from './types';
import { DEFAULT_LASER, DEFAULT_TRANSFORM } from './types';
import { cloneGeometry, flattenClosed } from './geometry';
import { booleanGeometry, offsetGeometry } from './geometryOps';
import { cloneProject, replaceProject } from './store';

export function makeId(prefix: string): string {
  const random = globalThis.crypto?.randomUUID?.().replaceAll('-', '').slice(0, 10)
    ?? Math.random().toString(36).slice(2, 12);
  return `${prefix}_${random}`;
}

export function createObject(
  geometry: Geometry2D,
  options: Partial<Omit<SceneObject, 'geometry'>> = {},
): SceneObject {
  return {
    id: options.id ?? makeId('obj'),
    layerId: options.layerId ?? 'layer_1',
    name: options.name ?? 'Shape',
    transform: options.transform ?? { ...DEFAULT_TRANSFORM },
    geometry,
    laser: options.laser,
  };
}

export class MutateCommand implements Command {
  private before?: ProjectState;

  constructor(public label: string, private mutate: (project: ProjectState) => void) {}

  apply(project: ProjectState): void {
    this.before = cloneProject(project);
    this.mutate(project);
  }

  invert(): Command {
    if (!this.before) throw new Error(`Cannot invert ${this.label} before apply`);
    return new RestoreCommand(this.label, this.before);
  }
}

class RestoreCommand implements Command {
  private before?: ProjectState;

  constructor(public label: string, private snapshot: ProjectState) {}

  apply(project: ProjectState): void {
    this.before = cloneProject(project);
    replaceProject(project, this.snapshot);
  }

  invert(): Command {
    if (!this.before) throw new Error(`Cannot redo ${this.label} before apply`);
    return new RestoreCommand(this.label, this.before);
  }
}

export class AddObjectsCommand implements Command {
  private inner: Command;

  constructor(objects: SceneObject[], label = 'Add objects') {
    this.inner = new MutateCommand(label, (project) => {
      for (const object of objects) project.scene.objects.set(object.id, object);
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class ImportCommand implements Command {
  private inner: Command;

  constructor(objects: SceneObject[], asset?: AssetRef, label = 'Import design') {
    this.inner = new MutateCommand(label, (project) => {
      if (asset) project.assets.set(asset.id, project.assets.get(asset.id) ?? { ...asset, bytes: new Uint8Array() });
      for (const object of objects) project.scene.objects.set(object.id, object);
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class DeleteObjectsCommand implements Command {
  private inner: Command;

  constructor(ids: string[]) {
    this.inner = new MutateCommand('Delete', (project) => {
      for (const id of ids) project.scene.objects.delete(id);
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class TransformObjectsCommand implements Command {
  private inner: Command;

  constructor(ids: string[], delta: Partial<Transform>) {
    this.inner = new MutateCommand('Transform', (project) => {
      for (const id of ids) {
        const object = project.scene.objects.get(id);
        if (!object) continue;
        object.transform = { ...object.transform, ...delta };
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class TranslateObjectsCommand implements Command {
  private inner: Command;

  constructor(ids: string[], dx: number, dy: number) {
    this.inner = new MutateCommand('Move', (project) => {
      for (const id of ids) {
        const object = project.scene.objects.get(id);
        if (!object) continue;
        object.transform.x += dx;
        object.transform.y += dy;
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class SetLaserAttrCommand implements Command {
  private inner: Command;

  constructor(targets: Array<{ kind: 'object' | 'layer'; id: string }>, attr: LaserAttr) {
    this.inner = new MutateCommand('Set laser settings', (project) => {
      for (const target of targets) {
        if (target.kind === 'object') {
          const object = project.scene.objects.get(target.id);
          if (object) object.laser = { ...attr };
        } else {
          const layer = project.scene.layers.find((item) => item.id === target.id);
          if (layer) layer.laser = { ...attr };
        }
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class ReplaceGeometryCommand implements Command {
  private inner: Command;

  constructor(ids: string[], geometries: Map<string, Geometry2D>, label: string) {
    this.inner = new MutateCommand(label, (project) => {
      for (const id of ids) {
        const object = project.scene.objects.get(id);
        const geometry = geometries.get(id);
        if (object && geometry) object.geometry = cloneGeometry(geometry);
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class OffsetCommand implements Command {
  private inner: Command;

  /**
   * @param precomputed 可选：Worker 已算好的本地坐标几何（id→Geometry）。
   *   传入则直接落库（异步算+同步落库）；不传则主线程同步 offsetGeometry（fallback / 原行为）。
   */
  constructor(ids: string[], delta: number, precomputed?: Map<string, Geometry2D>) {
    this.inner = new MutateCommand('Offset', (project) => {
      for (const id of ids) {
        const object = project.scene.objects.get(id);
        if (!object) continue;
        const pre = precomputed?.get(id);
        object.geometry = pre ? cloneGeometry(pre) : offsetGeometry(object.geometry, delta);
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export class BooleanCommand implements Command {
  private inner: Command;
  resultId?: string;

  /**
   * @param precomputedGeometry 可选：Worker 已算好的世界坐标布尔结果几何。
   *   传入则直接落库；不传则主线程同步 booleanGeometry（fallback / 原行为）。
   */
  constructor(ids: string[], operation: 'union' | 'intersect' | 'difference', precomputedGeometry?: Geometry2D) {
    this.inner = new MutateCommand(`Boolean ${operation}`, (project) => {
      const objects = ids.map((id) => project.scene.objects.get(id)).filter((object): object is SceneObject => Boolean(object));
      if (objects.length < 2) return;
      const geometry = precomputedGeometry ? cloneGeometry(precomputedGeometry) : booleanGeometry(objects, operation);
      const first = objects[0];
      const result: SceneObject = createObject(geometry, {
        layerId: first.layerId,
        name: `${operation} result`,
        laser: first.laser,
      });
      this.resultId = result.id;
      for (const object of objects) project.scene.objects.delete(object.id);
      project.scene.objects.set(result.id, result);
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export type ArrangeMode =
  | 'left' | 'center-x' | 'right'
  | 'top' | 'center-y' | 'bottom'
  | 'distribute-x' | 'distribute-y' | 'duplicate';

export class ArrangeCommand implements Command {
  private inner: Command;

  constructor(ids: string[], mode: ArrangeMode) {
    this.inner = new MutateCommand(`Arrange ${mode}`, (project) => {
      const objects = ids.map((id) => project.scene.objects.get(id)).filter((object): object is SceneObject => Boolean(object));
      if (objects.length === 0) return;
      if (mode === 'duplicate') {
        for (const object of objects) {
          const copy: SceneObject = structuredClone(object);
          copy.id = makeId('obj');
          copy.transform.x += 12;
          copy.transform.y += 12;
          copy.name = `${object.name} copy`;
          project.scene.objects.set(copy.id, copy);
        }
        return;
      }
      const bounds = objects.map((object) => objectBounds(object));
      const minX = Math.min(...bounds.map((rect) => rect.x));
      const maxX = Math.max(...bounds.map((rect) => rect.x + rect.width));
      const minY = Math.min(...bounds.map((rect) => rect.y));
      const maxY = Math.max(...bounds.map((rect) => rect.y + rect.height));
      if (mode === 'left') objects.forEach((object, index) => { object.transform.x += minX - bounds[index].x; });
      if (mode === 'right') objects.forEach((object, index) => { object.transform.x += maxX - (bounds[index].x + bounds[index].width); });
      if (mode === 'top') objects.forEach((object, index) => { object.transform.y += minY - bounds[index].y; });
      if (mode === 'bottom') objects.forEach((object, index) => { object.transform.y += maxY - (bounds[index].y + bounds[index].height); });
      if (mode === 'center-x') {
        const center = (minX + maxX) / 2;
        objects.forEach((object, index) => { object.transform.x += center - (bounds[index].x + bounds[index].width / 2); });
      }
      if (mode === 'center-y') {
        const center = (minY + maxY) / 2;
        objects.forEach((object, index) => { object.transform.y += center - (bounds[index].y + bounds[index].height / 2); });
      }
      if (mode === 'distribute-x' && objects.length > 2) {
        const sorted = objects.map((object, index) => ({ object, index })).sort((a, b) => bounds[a.index].x - bounds[b.index].x);
        const totalWidth = sorted.reduce((sum, entry) => sum + bounds[entry.index].width, 0);
        const gap = (maxX - minX - totalWidth) / (sorted.length - 1);
        let cursor = minX;
        for (const entry of sorted) {
          entry.object.transform.x += cursor - bounds[entry.index].x;
          cursor += bounds[entry.index].width + gap;
        }
      }
      if (mode === 'distribute-y' && objects.length > 2) {
        const sorted = objects.map((object, index) => ({ object, index })).sort((a, b) => bounds[a.index].y - bounds[b.index].y);
        const totalHeight = sorted.reduce((sum, entry) => sum + bounds[entry.index].height, 0);
        const gap = (maxY - minY - totalHeight) / (sorted.length - 1);
        let cursor = minY;
        for (const entry of sorted) {
          entry.object.transform.y += cursor - bounds[entry.index].y;
          cursor += bounds[entry.index].height + gap;
        }
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

function objectBounds(object: SceneObject) {
  const points: Point[] = [];
  const visit = (node: ContourNode): void => {
    points.push(...node.contour);
    node.holes.forEach(visit);
  };
  object.geometry.closed.forEach(visit);
  object.geometry.open.forEach((path) => points.push(...path));
  if (points.length === 0) return { x: object.transform.x, y: object.transform.y, width: 0, height: 0 };
  const xs = points.map((point) => point.x * object.transform.scaleX + object.transform.x);
  const ys = points.map((point) => point.y * object.transform.scaleY + object.transform.y);
  return { x: Math.min(...xs), y: Math.min(...ys), width: Math.max(...xs) - Math.min(...xs), height: Math.max(...ys) - Math.min(...ys) };
}

export function selectedObjects(project: ProjectState, ids: string[]): SceneObject[] {
  return ids.map((id) => project.scene.objects.get(id)).filter((object): object is SceneObject => Boolean(object));
}

export function layerById(project: ProjectState, id: string): Layer | undefined {
  return project.scene.layers.find((layer) => layer.id === id);
}

export function resolvedLaser(project: ProjectState, object: SceneObject): LaserAttr {
  const layer = layerById(project, object.layerId);
  return { ...DEFAULT_LASER, ...(layer?.laser ?? {}), ...(object.laser ?? {}) };
}

export function geometryContours(object: SceneObject) {
  return flattenClosed(object.geometry);
}
