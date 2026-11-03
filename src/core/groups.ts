import type { Command, Id, ProjectState, Rect, SceneState } from './types';
import { MutateCommand, makeId } from './commands';
import { geometryBounds, transformGeometry } from './geometry';

// 组合：同 groupId 的对象作为一个整体被选中/移动。只是选择语义，不改几何与加工。

/** 把选中集合扩展到所在组合的全部成员（保持原顺序，去重）。 */
export function expandGroups(scene: SceneState, ids: Id[]): Id[] {
  const groups = new Set(ids.map((id) => scene.objects.get(id)?.groupId).filter((value): value is Id => Boolean(value)));
  if (groups.size === 0) return [...new Set(ids)];
  const members = [...scene.objects.values()].filter((object) => object.groupId && groups.has(object.groupId)).map((object) => object.id);
  return [...new Set([...ids, ...members])];
}

/** 选区里有组合（可取消组合）。 */
export function hasGroup(scene: SceneState, ids: Id[]): boolean {
  return ids.some((id) => Boolean(scene.objects.get(id)?.groupId));
}

/** 框选：世界包围盒与框相交的对象（隐藏/锁定图层除外），再扩展到组合。 */
export function objectsInRect(scene: SceneState, rect: Rect): Id[] {
  const x1 = rect.x + rect.width;
  const y1 = rect.y + rect.height;
  const hits: Id[] = [];
  for (const object of scene.objects.values()) {
    const layer = scene.layers.find((item) => item.id === object.layerId);
    if (!layer?.visible || layer.locked) continue;
    const b = geometryBounds(transformGeometry(object.geometry, object.transform));
    if (b.x <= x1 && b.x + b.width >= rect.x && b.y <= y1 && b.y + b.height >= rect.y) hits.push(object.id);
  }
  return expandGroups(scene, hits);
}

/** 组合：选中对象（含已有组合的成员）归入一个新组合。 */
export class GroupCommand implements Command {
  private inner: Command;
  readonly groupId = makeId('grp');

  constructor(ids: Id[]) {
    this.inner = new MutateCommand('Group', (project) => {
      for (const id of expandGroups(project.scene, ids)) {
        const object = project.scene.objects.get(id);
        if (object) object.groupId = this.groupId;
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

/** 取消组合：选区涉及的组合全部解散。 */
export class UngroupCommand implements Command {
  private inner: Command;

  constructor(ids: Id[]) {
    this.inner = new MutateCommand('Ungroup', (project) => {
      for (const id of expandGroups(project.scene, ids)) {
        const object = project.scene.objects.get(id);
        if (object) delete object.groupId;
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
