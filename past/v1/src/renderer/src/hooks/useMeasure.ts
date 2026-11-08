import { useCallback, useRef, useState } from 'react';
import type { Point } from '../../../core/types';
import { measureDistance } from '../../../core/arrayUtils';
import type { PixiRenderer } from '../../../render/pixiRenderer';

interface MeasureArgs {
  renderer: PixiRenderer;
}

export interface MeasureApi {
  active: boolean;
  distance: number | null;
  toggle: () => void;
  exit: () => void;
  /** 捕获画布点击：第 1 点落 from，第 2 点落 to 并出距离；第 3 点重开新段。返回是否消费了事件。 */
  pointerDown: (event: PointerEvent) => boolean;
}

/**
 * 测距：纯只读 UI 工具态。点两点量 mm，不发 Command、不改 SceneState。
 * 连线/端点走 renderer 辅助层（setMeasure）。
 */
export function useMeasure({ renderer }: MeasureArgs): MeasureApi {
  const [active, setActive] = useState(false);
  const [distance, setDistance] = useState<number | null>(null);
  const fromRef = useRef<Point | null>(null);
  const toRef = useRef<Point | null>(null);

  const reset = useCallback(() => {
    fromRef.current = null;
    toRef.current = null;
    setDistance(null);
    renderer.setMeasure(null);
  }, [renderer]);

  const exit = useCallback(() => {
    setActive(false);
    reset();
  }, [reset]);

  const toggle = useCallback(() => {
    setActive((current) => {
      const next = !current;
      if (!next) reset();
      return next;
    });
  }, [reset]);

  const pointerDown = useCallback((event: PointerEvent) => {
    if (!active) return false;
    const world = renderer.clientToWorld(event.clientX, event.clientY);
    if (!fromRef.current || toRef.current) {
      // 开新段。
      fromRef.current = world;
      toRef.current = null;
      setDistance(null);
      renderer.setMeasure(null);
      return true;
    }
    toRef.current = world;
    setDistance(measureDistance(fromRef.current, world));
    renderer.setMeasure({ from: fromRef.current, to: world });
    return true;
  }, [active, renderer]);

  return { active, distance, toggle, exit, pointerDown };
}
