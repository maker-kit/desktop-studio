import { useCallback, type MutableRefObject } from 'react';
import { AddObjectsCommand } from '../../../core/commands';
import { traceBitmapObject } from '../../../core/loaders';
import { isBitmapObject } from '../../../core/types';
import type { SceneStore } from '../../../core/store';
import { t } from '../../../shell/i18n';
import type { ToastKind } from '../ui-types';
import type { BitmapLayerApi } from './useBitmapLayer';

interface TraceArgs {
  store: SceneStore;
  layer: BitmapLayerApi;
  selectionRef: MutableRefObject<string[]>;
  setSelection: (ids: string[]) => void;
  show: (text: string, kind: ToastKind) => void;
  showError: (error: unknown) => void;
}

// D2：“描摹”是显式动作——把选中位图（含图像调节后的像素）转成矢量，叠在原位，一步撤销。
export function useTraceBitmap({ store, layer, selectionRef, setSelection, show, showError }: TraceArgs) {
  return useCallback(async () => {
    const [id] = selectionRef.current;
    const object = id ? store.scene.objects.get(id) : undefined;
    if (selectionRef.current.length !== 1 || !isBitmapObject(object)) {
      show(t('image.needsBitmap'), 'error');
      return;
    }
    try {
      const png = await layer.adjustedPng(object.id);
      if (!png) {
        show(t('image.notReady'), 'error');
        return;
      }
      const traced = await traceBitmapObject(object, png.bytes, 'image/png', png.width);
      store.execute(new AddObjectsCommand(traced, 'Trace bitmap'));
      setSelection(traced.map((item) => item.id));
      show(t('image.traced', { count: traced.length }), 'ok');
    } catch (error) {
      showError(error);
    }
  }, [layer, selectionRef, setSelection, show, showError, store]);
}
