import { useEffect, useRef, type MutableRefObject, type RefObject } from 'react';
import type { Point, Rect, SceneState, Transform } from '../../../core/types';
import { TransformObjectsCommand, TranslateObjectsCommand } from '../../../core/commands';
import type { SceneStore } from '../../../core/store';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { computeResize, type HandleCorner } from '../lib/resizeMath';
import type { NodeEditApi } from './useNodeEdit';
import type { MeasureApi } from './useMeasure';

interface DragState {
  ids: string[];
  start: Point;
  originals: Map<string, { x: number; y: number }>;
  moved: boolean;
}

interface ResizeState {
  id: string;
  corner: HandleCorner;
  /** 缩放起始时的 transform 与世界包围盒（对角锚定基准）。 */
  transform: Transform;
  worldBounds: Rect;
  moved: boolean;
}

interface CanvasInteractionArgs {
  store: SceneStore;
  renderer: PixiRenderer;
  selectionRef: MutableRefObject<string[]>;
  setSelection: (ids: string[]) => void;
  node: NodeEditApi;
  measure: MeasureApi;
  spaceRef: MutableRefObject<boolean>;
  onViewChange: () => void;
}

export function useCanvasInteraction(
  hostRef: RefObject<HTMLDivElement | null>,
  args: CanvasInteractionArgs,
): void {
  const argsRef = useRef(args);
  argsRef.current = args;

  useEffect(() => {
    const host = hostRef.current;
    if (!host) return;
    let drag: DragState | null = null;
    let resize: ResizeState | null = null;
    let pan: { x: number; y: number } | null = null;

    const onPointerDown = (event: PointerEvent) => {
      const current = argsRef.current;
      if (event.button === 1 || current.spaceRef.current) {
        pan = { x: event.clientX, y: event.clientY };
        host.setPointerCapture(event.pointerId);
        return;
      }
      if (event.button !== 0) return;
      if (current.measure.pointerDown(event)) return;
      if (current.node.pointerDown(event, host)) return;

      const point = current.renderer.clientToWorld(event.clientX, event.clientY);
      // 缩放优先于命中对象平移：命中选中框四角手柄（仅单选）→ 进 resize 态。
      const handle = current.renderer.hitTestHandle(point);
      if (handle) {
        const object = current.store.scene.objects.get(handle.id);
        if (object) {
          resize = {
            id: handle.id,
            corner: handle.corner,
            transform: { ...object.transform },
            worldBounds: current.renderer.objectWorldBounds(object),
            moved: false,
          };
          host.setPointerCapture(event.pointerId);
          return;
        }
      }

      const hit = current.renderer.hitTest(point);
      if (!hit) {
        if (!event.shiftKey) current.setSelection([]);
        return;
      }
      let ids: string[];
      if (event.shiftKey) {
        const next = new Set(current.selectionRef.current);
        if (next.has(hit.id)) next.delete(hit.id);
        else next.add(hit.id);
        ids = [...next];
      } else if (!current.selectionRef.current.includes(hit.id)) {
        ids = [hit.id];
      } else {
        ids = [...current.selectionRef.current];
      }
      current.setSelection(ids);
      const originals = new Map<string, { x: number; y: number }>();
      for (const id of ids) {
        const object = current.store.scene.objects.get(id);
        if (object) originals.set(id, { x: object.transform.x, y: object.transform.y });
      }
      drag = { ids, start: point, originals, moved: false };
      host.setPointerCapture(event.pointerId);
    };

    const onPointerMove = (event: PointerEvent) => {
      const current = argsRef.current;
      if (current.node.pointerMove(event)) return;
      if (resize) {
        const object = current.store.scene.objects.get(resize.id);
        if (!object) return;
        const pointer = current.renderer.clientToWorld(event.clientX, event.clientY);
        const next = computeResize({
          corner: resize.corner,
          pointer,
          transform: resize.transform,
          worldBounds: resize.worldBounds,
          shift: event.shiftKey,
        });
        resize.moved = true;
        const preview: SceneState = { ...current.store.scene, objects: new Map(current.store.scene.objects) };
        preview.objects.set(resize.id, { ...object, transform: { ...object.transform, ...next } });
        current.renderer.setScene(preview);
        return;
      }
      if (pan) {
        const dx = event.clientX - pan.x;
        const dy = event.clientY - pan.y;
        pan = { x: event.clientX, y: event.clientY };
        current.renderer.panBy(dx, dy);
        return;
      }
      if (!drag) return;
      const point = current.renderer.clientToWorld(event.clientX, event.clientY);
      const dx = point.x - drag.start.x;
      const dy = point.y - drag.start.y;
      if (Math.abs(dx) + Math.abs(dy) > 0.01) drag.moved = true;
      const preview: SceneState = { ...current.store.scene, objects: new Map(current.store.scene.objects) };
      for (const id of drag.ids) {
        const object = current.store.scene.objects.get(id);
        const original = drag.originals.get(id);
        if (object && original) {
          preview.objects.set(id, {
            ...object,
            transform: { ...object.transform, x: original.x + dx, y: original.y + dy },
          });
        }
      }
      current.renderer.setScene(preview);
    };

    const onPointerUp = (event: PointerEvent) => {
      const current = argsRef.current;
      if (current.node.pointerUp()) return;
      if (resize) {
        const finished = resize;
        resize = null;
        const object = current.store.scene.objects.get(finished.id);
        if (finished.moved && object) {
          const pointer = current.renderer.clientToWorld(event.clientX, event.clientY);
          const next = computeResize({
            corner: finished.corner,
            pointer,
            transform: finished.transform,
            worldBounds: finished.worldBounds,
            shift: event.shiftKey,
          });
          current.store.execute(new TransformObjectsCommand([finished.id], next));
        } else {
          current.renderer.setScene(current.store.scene);
        }
        return;
      }
      if (pan) {
        pan = null;
        return;
      }
      if (!drag) return;
      const point = current.renderer.clientToWorld(event.clientX, event.clientY);
      const dx = point.x - drag.start.x;
      const dy = point.y - drag.start.y;
      const finished = drag;
      drag = null;
      if (finished.moved && (Math.abs(dx) > 0.01 || Math.abs(dy) > 0.01)) {
        current.store.execute(new TranslateObjectsCommand(finished.ids, dx, dy));
      } else {
        current.renderer.setScene(current.store.scene);
      }
    };

    const onWheel = (event: WheelEvent) => {
      event.preventDefault();
      const current = argsRef.current;
      const rect = host.getBoundingClientRect();
      current.renderer.zoomBy(event.deltaY < 0 ? 1.1 : 0.9, {
        x: event.clientX - rect.left,
        y: event.clientY - rect.top,
      });
      current.onViewChange();
    };

    host.addEventListener('pointerdown', onPointerDown);
    host.addEventListener('pointermove', onPointerMove);
    host.addEventListener('pointerup', onPointerUp);
    host.addEventListener('pointercancel', onPointerUp);
    host.addEventListener('wheel', onWheel, { passive: false });
    return () => {
      host.removeEventListener('pointerdown', onPointerDown);
      host.removeEventListener('pointermove', onPointerMove);
      host.removeEventListener('pointerup', onPointerUp);
      host.removeEventListener('pointercancel', onPointerUp);
      host.removeEventListener('wheel', onWheel);
    };
  }, [hostRef]);
}
