import { useEffect, useRef, type MutableRefObject, type RefObject } from 'react';
import type { Point, Rect, Transform } from '../../../core/types';
import { TransformObjectsCommand, TranslateObjectsCommand } from '../../../core/commands';
import type { SceneStore } from '../../../core/store';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { computeResize, type HandleCorner } from '../lib/resizeMath';
import type { NodeEditApi } from './useNodeEdit';
import type { MeasureApi } from './useMeasure';
import type { LineToolApi } from './useLineTool';

interface DragState {
  ids: string[];
  start: Point;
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
  lineTool: LineToolApi;
  /** 双击对象（文字对象据此进入原地编辑）。 */
  onDoubleClickObject?: (id: string) => void;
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
      if (current.lineTool.pointerDown(event, host)) return;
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
      drag = { ids, start: point, moved: false };
      host.setPointerCapture(event.pointerId);
    };

    const onPointerMove = (event: PointerEvent) => {
      const current = argsRef.current;
      if (current.lineTool.pointerMove(event)) return;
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
        current.renderer.previewTransform(resize.id, { ...resize.transform, ...next });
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
      current.renderer.previewTranslate(drag.ids, dx, dy);
    };

    const onPointerUp = (event: PointerEvent) => {
      const current = argsRef.current;
      if (current.lineTool.pointerUp()) return;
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
          // 先落库再结束预览：结束预览时读到的已是新坐标，不会先弹回原位。
          current.store.execute(new TransformObjectsCommand([finished.id], next));
          current.renderer.clearPreview();
        } else {
          current.renderer.clearPreview();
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
      // 先落库再结束预览：结束预览时读到的已是新坐标，不会先弹回原位再闪过去。
      if (finished.moved && (Math.abs(dx) > 0.01 || Math.abs(dy) > 0.01)) {
        current.store.execute(new TranslateObjectsCommand(finished.ids, dx, dy));
      }
      current.renderer.clearPreview();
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
    const onDoubleClick = (event: MouseEvent) => {
      const current = argsRef.current;
      if (current.node.active) return;
      const hit = current.renderer.hitTest(current.renderer.clientToWorld(event.clientX, event.clientY));
      if (hit) current.onDoubleClickObject?.(hit.id);
    };
    host.addEventListener('dblclick', onDoubleClick);
    return () => {
      host.removeEventListener('pointerdown', onPointerDown);
      host.removeEventListener('pointermove', onPointerMove);
      host.removeEventListener('pointerup', onPointerUp);
      host.removeEventListener('pointercancel', onPointerUp);
      host.removeEventListener('wheel', onWheel);
      host.removeEventListener('dblclick', onDoubleClick);
    };
  }, [hostRef]);
}
