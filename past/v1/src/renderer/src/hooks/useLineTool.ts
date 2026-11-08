import { useCallback, useRef } from 'react';
import { AddObjectsCommand, createObject } from '../../../core/commands';
import { line } from '../../../core/shapes';
import type { Point } from '../../../core/types';
import type { SceneStore } from '../../../core/store';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { t } from '../../../shell/i18n';

interface LineToolArgs {
  active: boolean;
  store: SceneStore;
  renderer: PixiRenderer;
  setSelection: (ids: string[]) => void;
  onDone: () => void;
}

export interface LineToolApi {
  pointerDown: (event: PointerEvent, host: HTMLElement) => boolean;
  pointerMove: (event: PointerEvent) => boolean;
  pointerUp: () => boolean;
}

/** 线条工具（R13）：按下-拖动-松开画一条开放路径；拖动中复用测距辅助线做预览（带长度）。 */
export function useLineTool({ active, store, renderer, setSelection, onDone }: LineToolArgs): LineToolApi {
  const dragRef = useRef<{ from: Point; to: Point } | null>(null);

  const pointerDown = useCallback((event: PointerEvent, host: HTMLElement) => {
    if (!active) return false;
    const from = renderer.clientToWorld(event.clientX, event.clientY);
    dragRef.current = { from, to: from };
    host.setPointerCapture(event.pointerId);
    return true;
  }, [active, renderer]);

  const pointerMove = useCallback((event: PointerEvent) => {
    const drag = dragRef.current;
    if (!drag) return false;
    drag.to = renderer.clientToWorld(event.clientX, event.clientY);
    renderer.setMeasure({ from: drag.from, to: drag.to });
    return true;
  }, [renderer]);

  const pointerUp = useCallback(() => {
    const drag = dragRef.current;
    if (!drag) return false;
    dragRef.current = null;
    renderer.setMeasure(null);
    const dx = drag.to.x - drag.from.x;
    const dy = drag.to.y - drag.from.y;
    // 太短视为误点，不建对象。
    if (Math.hypot(dx, dy) >= 0.5) {
      const object = createObject(line({ x: 0, y: 0 }, { x: dx, y: dy }), {
        name: t('names.line'),
        transform: { x: drag.from.x, y: drag.from.y, scaleX: 1, scaleY: 1, rotation: 0 },
      });
      store.execute(new AddObjectsCommand([object], 'Add line'));
      setSelection([object.id]);
    }
    onDone();
    return true;
  }, [onDone, renderer, setSelection, store]);

  return { pointerDown, pointerMove, pointerUp };
}
