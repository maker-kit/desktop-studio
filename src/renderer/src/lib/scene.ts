import type { SceneObject, SceneState } from '../../../core/types';

export function selectedObjects(scene: SceneState, ids: string[]): SceneObject[] {
  return ids
    .map((id) => scene.objects.get(id))
    .filter((object): object is SceneObject => Boolean(object));
}
