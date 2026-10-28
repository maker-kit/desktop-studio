import { useCallback, type Dispatch, type SetStateAction } from 'react';
import type { LaserAttr, SceneState } from '../../../core/types';
import { DEFAULT_LASER } from '../../../core/types';
import { SetLaserAttrCommand, resolvedLaser } from '../../../core/commands';
import { applyMaterial, materialById, UNKNOWN_MATERIAL_ID } from '../../../core/material';
import type { SceneStore } from '../../../core/store';
import { t } from '../../../shell/i18n';
import { selectedObjects } from '../lib/scene';
import type { LaserScope, MaterialChoice, ToastKind } from '../ui-types';

interface LaserEditorArgs {
  store: SceneStore;
  scene: SceneState;
  selection: string[];
  layerTargetId: string;
  materialChoice: MaterialChoice;
  setMaterialChoice: Dispatch<SetStateAction<MaterialChoice>>;
  show: (text: string, kind: ToastKind) => void;
}

export interface LaserEditorApi {
  layer: SceneState['layers'][number] | null;
  layerLaser: LaserAttr;
  objectLaser: LaserAttr;
  applyLaser: (scope: LaserScope, attr: LaserAttr) => void;
  chooseMaterial: (scope: LaserScope, id: string) => void;
}

export function useLaserEditor(args: LaserEditorArgs): LaserEditorApi {
  const { store, scene, selection, layerTargetId, materialChoice, setMaterialChoice, show } = args;
  const objects = selectedObjects(scene, selection);
  const layer = scene.layers.find((item) => item.id === layerTargetId) ?? scene.layers[0] ?? null;
  const layerLaser: LaserAttr = { ...DEFAULT_LASER, ...(layer?.laser ?? {}) };
  const objectLaser = objects[0] ? resolvedLaser(store.project, objects[0]) : { ...DEFAULT_LASER };

  const targetsFor = useCallback((scope: LaserScope) => {
    if (scope === 'layer') return layer ? [{ kind: 'layer' as const, id: layer.id }] : [];
    return objects.map((object) => ({ kind: 'object' as const, id: object.id }));
  }, [layer, objects]);

  const baseFor = useCallback((scope: LaserScope): LaserAttr => {
    if (scope === 'layer') return { ...DEFAULT_LASER, ...(layer?.laser ?? {}) };
    const object = objects[0];
    return object ? resolvedLaser(store.project, object) : { ...DEFAULT_LASER };
  }, [layer, objects, store]);

  const applyLaser = useCallback((scope: LaserScope, attr: LaserAttr) => {
    const targets = targetsFor(scope);
    if (targets.length === 0) return;
    store.execute(new SetLaserAttrCommand(targets, attr));
    show(t('toast.laserApplied'), 'ok');
  }, [show, store, targetsFor]);

  const chooseMaterial = useCallback((scope: LaserScope, id: string) => {
    setMaterialChoice((current) => (current[scope] === id ? current : { ...current, [scope]: id }));
    const preset = materialById(id);
    if (!preset || preset.id === UNKNOWN_MATERIAL_ID) return;
    const targets = targetsFor(scope);
    if (targets.length === 0) return;
    const base = baseFor(scope);
    store.execute(new SetLaserAttrCommand(targets, applyMaterial(base, preset, base.mode)));
  }, [baseFor, setMaterialChoice, store, targetsFor]);

  return { layer, layerLaser, objectLaser, applyLaser, chooseMaterial };
}

