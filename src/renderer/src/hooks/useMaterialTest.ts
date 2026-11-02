import { useCallback } from 'react';
import { AddObjectsCommand } from '../../../core/commands';
import { worldBounds } from '../../../core/boxTransform';
import { buildMaterialTestGrid, type MaterialTestParams } from '../../../core/materialTest';
import { textToFragment } from '../../../core/loaders';
import type { SceneObject } from '../../../core/types';
import type { SceneStore } from '../../../core/store';
import { t } from '../../../shell/i18n';
import { formatNumber } from '../lib/format';
import { speedToDisplay } from '../lib/units';
import type { ToastKind } from '../ui-types';

interface MaterialTestArgs {
  store: SceneStore;
  setSelection: (ids: string[]) => void;
  show: (text: string, kind: ToastKind) => void;
}

// 生成网格 + 参数标签，一次 AddObjectsCommand（一步撤销）。标签需字体，失败则只插方块。
export function useMaterialTest({ store, setSelection, show }: MaterialTestArgs) {
  return useCallback(async (params: MaterialTestParams) => {
    const grid = buildMaterialTestGrid(params);
    const labels: SceneObject[] = [];
    try {
      for (const slot of grid.labelSlots) {
        const text = slot.kind === 'power' ? `${formatNumber(slot.value)}%` : `${formatNumber(speedToDisplay(slot.value))}`;
        const fragment = await textToFragment(text, slot.height);
        for (const object of fragment.objects) {
          const bounds = worldBounds(object);
          object.transform = { ...object.transform, x: object.transform.x + slot.x - bounds.x, y: object.transform.y + slot.y - bounds.y };
          // 标签只是参考：默认不参与加工（R4）。
          object.output = false;
          object.name = `Label ${text}`;
          labels.push(object);
        }
      }
    } catch {
      labels.length = 0;
      show(t('materialTest.noLabels'), 'error');
    }
    store.execute(new AddObjectsCommand([...grid.cells, ...labels], 'Material test grid'));
    setSelection(grid.cells.map((cell) => cell.id));
    const { width, height } = store.scene.canvas;
    const outside = grid.bounds.x + grid.bounds.width > width || grid.bounds.y + grid.bounds.height > height;
    show(outside ? t('materialTest.outside') : t('materialTest.inserted', { count: grid.cells.length }), outside ? 'error' : 'ok');
  }, [setSelection, show, store]);
}
