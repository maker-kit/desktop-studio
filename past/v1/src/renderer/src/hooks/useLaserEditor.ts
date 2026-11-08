import { useCallback } from 'react';
import type { LaserAttr, SceneState } from '../../../core/types';
import { DEFAULT_LASER } from '../../../core/types';
import { SetLaserAttrCommand, resolvedLaser } from '../../../core/commands';
import { materialById } from '../../../core/material';
import { canvasMaterialId, SetCanvasMaterialCommand, SetObjectOutputCommand } from '../../../core/jobCommands';
import type { SceneStore } from '../../../core/store';
import { t } from '../../../shell/i18n';
import { selectedObjects } from '../lib/scene';
import type { LaserScope, ToastKind } from '../ui-types';

interface LaserEditorArgs {
  store: SceneStore;
  scene: SceneState;
  selection: string[];
  layerTargetId: string;
  show: (text: string, kind: ToastKind) => void;
}

export interface LaserEditorApi {
  layer: SceneState['layers'][number] | null;
  layerLaser: LaserAttr;
  objectLaser: LaserAttr;
  applyLaser: (scope: LaserScope, attr: LaserAttr) => void;
  materialId: string;
  thickness: number | undefined;
  chooseMaterial: (id: string) => void;
  setThickness: (value: number | undefined) => void;
  setOutput: (ids: string[], output: boolean) => void;
}

export function useLaserEditor(args: LaserEditorArgs): LaserEditorApi {
  const { store, scene, selection, layerTargetId, show } = args;
  const objects = selectedObjects(scene, selection);
  const layer = scene.layers.find((item) => item.id === layerTargetId) ?? scene.layers[0] ?? null;
  const layerLaser: LaserAttr = { ...DEFAULT_LASER, ...(layer?.laser ?? {}) };
  const objectLaser = objects[0] ? resolvedLaser(store.project, objects[0]) : { ...DEFAULT_LASER };

  const targetsFor = useCallback((scope: LaserScope) => {
    if (scope === 'layer') return layer ? [{ kind: 'layer' as const, id: layer.id }] : [];
    return objects.map((object) => ({ kind: 'object' as const, id: object.id }));
  }, [layer, objects]);

  const applyLaser = useCallback((scope: LaserScope, attr: LaserAttr) => {
    const targets = targetsFor(scope);
    if (targets.length === 0) return;
    store.execute(new SetLaserAttrCommand(targets, attr));
    show(t('toast.laserApplied'), 'ok');
  }, [show, store, targetsFor]);

  const materialId = canvasMaterialId(store.project);
  const thickness = scene.canvas.material?.thickness;

  // 工程级材料（R5）：写入工程，未显式设参的对象按材料推荐值填充（一次撤销）。
  const chooseMaterial = useCallback((id: string) => {
    if (id === canvasMaterialId(store.project)) return;
    store.execute(new SetCanvasMaterialCommand({ id, thickness: materialById(id)?.thickness }));
  }, [store]);

  const setThickness = useCallback((value: number | undefined) => {
    const current = store.project.scene.canvas.material ?? { id: canvasMaterialId(store.project) };
    store.execute(new SetCanvasMaterialCommand({ id: current.id, thickness: value }));
  }, [store]);

  const setOutput = useCallback((ids: string[], output: boolean) => {
    if (ids.length === 0) return;
    store.execute(new SetObjectOutputCommand(ids, output));
  }, [store]);

  return { layer, layerLaser, objectLaser, applyLaser, materialId, thickness, chooseMaterial, setThickness, setOutput };
}

