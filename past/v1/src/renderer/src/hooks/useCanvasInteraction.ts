import { useEffect, useRef, type MutableRefObject, type RefObject } from 'react';
import type { Point, Rect, Transform } from '../../../core/types';
import { TransformObjectsCommand, TranslateObjectsCommand } from '../../../core/commands';
import { expandGroups, objectsInRect } from '../../../core/groups';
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
    /** 框选：起点（世界坐标）+ 按下时的选区（追加模式用）。 */
    let marquee: { start: Point; base: string[]; additive: boolean; moved: boolean } | null = null;
    // 多选修饰键：Ctrl（Windows/Linux 习惯）、⌘（macOS）、Shift 都可以。
    const isToggle = (event: PointerEvent) => event.shiftKey || event.ctrlKey || event.metaKey;
    const rectFrom = (a: Point, b: Point) => ({
      x: Math.min(a.x, b.x),
      y: Math.min(a.y, b.y),
      width: Math.abs(b.x - a.x),
      height: Math.abs(b.y - a.y),
    });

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
        // 空白处按下：开始框选（修饰键按住 = 追加到现有选区）。
        const additive = isToggle(event);
        if (!additive) current.setSelection([]);
        marquee = { start: point, base: additive ? [...current.selectionRef.current] : [], additive, moved: false };
        host.setPointerCapture(event.pointerId);
        return;
      }
      // 点中组合成员 = 选中整个组合。
      const unit = expandGroups(current.store.scene, [hit.id]);
      let ids: string[];
      if (isToggle(event)) {
        const next = new Set(current.selectionRef.current);
        const selected = unit.every((id) => next.has(id));
        for (const id of unit) {
          if (selected) next.delete(id);
          else next.add(id);
        }
        ids = [...next];
        current.setSelection(ids);
        // 切换选择只是点选，不进入拖拽（避免 Ctrl 点选时误移动）。
        return;
      } else if (!current.selectionRef.current.includes(hit.id)) {
        ids = unit;
      } else {
        ids = [...current.selectionRef.current];
      }
      current.setSelection(ids);
      drag = { ids, start: point, moved: false };
      host.setPointerCapture(event.pointerId);
    };

    const CURSOR = { tl: 'nwse-resize', br: 'nwse-resize', tr: 'nesw-resize', bl: 'nesw-resize' } as const;
    /** 空闲时（未拖拽）悬停到缩放手柄：手柄放大 + 光标换成斜向缩放箭头。 */
    const updateHover = (event: PointerEvent) => {
      const current = argsRef.current;
      if (drag || pan || marquee || current.node.active || current.spaceRef.current) {
        if (!resize) current.renderer.setHotHandle(null);
        host.style.cursor = current.spaceRef.current ? 'grab' : '';
        return;
      }
      const handle = current.renderer.hitTestHandle(current.renderer.clientToWorld(event.clientX, event.clientY));
      current.renderer.setHotHandle(handle);
      host.style.cursor = handle ? CURSOR[handle.corner] : '';
    };

    const onPointerMove = (event: PointerEvent) => {
      const current = argsRef.current;
      if (!resize) updateHover(event);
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
      if (marquee) {
        const point = current.renderer.clientToWorld(event.clientX, event.clientY);
        const rect = rectFrom(marquee.start, point);
        // 屏幕上拖出 3px 以上才算框选（避免点空白时闪一个小框）。
        if (!marquee.moved && Math.hypot(rect.width, rect.height) * current.renderer.getZoom() < 3) return;
        marquee.moved = true;
        current.renderer.setMarquee(rect);
        const hits = objectsInRect(current.store.scene, rect);
        current.setSelection([...new Set([...marquee.base, ...hits])]);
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
        current.renderer.setHotHandle(null);
        host.style.cursor = '';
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
      if (marquee) {
        marquee = null;
        current.renderer.setMarquee(null);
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
    const onLeave = () => {
      if (resize) return;
      argsRef.current.renderer.setHotHandle(null);
      host.style.cursor = '';
    };
    host.addEventListener('pointerleave', onLeave);
    return () => {
      host.removeEventListener('pointerdown', onPointerDown);
      host.removeEventListener('pointermove', onPointerMove);
      host.removeEventListener('pointerup', onPointerUp);
      host.removeEventListener('pointercancel', onPointerUp);
      host.removeEventListener('wheel', onWheel);
      host.removeEventListener('dblclick', onDoubleClick);
      host.removeEventListener('pointerleave', onLeave);
    };
  }, [hostRef]);
}
