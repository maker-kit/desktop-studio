import { useCallback, useRef, useState } from 'react';
import type { Geometry2D, Point, SceneState } from '../../../core/types';
import { cloneGeometry, transformPoint } from '../../../core/geometry';
import {
  alignNodes,
  breakNode,
  contourFor,
  cutAtNode,
  deleteNode,
  insertNode,
  moveNode,
  simplify as simplifyGeometry,
  type AlignMode,
  type NodeLocator,
} from '../../../core/nodeOps';
import { ReplaceGeometryCommand } from '../../../core/commands';
import type { SceneStore } from '../../../core/store';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { t } from '../../../shell/i18n';
import { inverseTransformPoint, sameLocator } from '../lib/format';
import { selectedObjects } from '../lib/scene';
import type { NodeEditState, ToastKind } from '../ui-types';

interface NodeEditArgs {
  store: SceneStore;
  renderer: PixiRenderer;
  scene: SceneState;
  selection: string[];
  show: (text: string, kind: ToastKind) => void;
}

export interface NodeEditApi {
  active: boolean;
  tolerance: number;
  setTolerance: (value: number) => void;
  toggle: () => void;
  exit: () => void;
  syncFromScene: () => void;
  pointerDown: (event: PointerEvent, host: HTMLElement) => boolean;
  pointerMove: (event: PointerEvent) => boolean;
  pointerUp: () => boolean;
  action: (action: string) => void;
  /** 当前选中节点的世界坐标（mm）；未选节点为 null（R8）。 */
  selectedPoint: Point | null;
  /** 把当前选中节点移到世界坐标（一次撤销）。 */
  moveSelectedTo: (world: Point) => void;
}

export function useNodeEdit(args: NodeEditArgs): NodeEditApi {
  const { store, renderer, scene, selection, show } = args;
  const nodeRef = useRef<NodeEditState | null>(null);
  const [active, setActive] = useState(false);
  const [tolerance, setTolerance] = useState(0.5);
  const [selectedPoint, setSelectedPoint] = useState<Point | null>(null);
  const sceneRef = useRef(scene);
  sceneRef.current = scene;
  const selectionRef = useRef(selection);
  selectionRef.current = selection;

  const entriesFor = useCallback((state: NodeEditState): Array<{ locator: NodeLocator; point: Point }> => {
    const object = sceneRef.current.objects.get(state.objectId);
    if (!object) return [];
    const entries: Array<{ locator: NodeLocator; point: Point }> = [];
    state.geometry.closed.forEach((node, path) => {
      node.contour.forEach((point, index) => {
        entries.push({ locator: { kind: 'closed', path, index }, point });
      });
    });
    state.geometry.open.forEach((pathPoints, pathIndex) => {
      pathPoints.forEach((point, index) => {
        entries.push({ locator: { kind: 'open', path: pathIndex, index }, point });
      });
    });
    return entries;
  }, []);

  const sync = useCallback(() => {
    const state = nodeRef.current;
    if (!state) {
      renderer.setNodeEdit(null);
      setSelectedPoint(null);
      return;
    }
    const object = sceneRef.current.objects.get(state.objectId);
    if (!object) {
      renderer.setNodeEdit(null);
      setSelectedPoint(null);
      return;
    }
    const entries = entriesFor(state);
    const selected = state.locator
      ? entries.findIndex((entry) => sameLocator(entry.locator, state.locator as NodeLocator))
      : -1;
    const marked = state.marked
      .map((locator) => entries.findIndex((entry) => sameLocator(entry.locator, locator)))
      .filter((index) => index >= 0);
    const points = entries.map((entry) => transformPoint(entry.point, object.transform));
    renderer.setNodeEdit({ points, selected, marked });
    const point = selected >= 0 ? points[selected] : null;
    setSelectedPoint((current) =>
      current && point && current.x === point.x && current.y === point.y ? current : point,
    );
  }, [entriesFor, renderer]);

  const exit = useCallback(() => {
    nodeRef.current = null;
    setActive(false);
    setSelectedPoint(null);
    renderer.setNodeEdit(null);
  }, [renderer]);

  const toggle = useCallback(() => {
    if (nodeRef.current) {
      exit();
      return;
    }
    const objects = selectedObjects(sceneRef.current, selectionRef.current);
    if (objects.length !== 1) {
      show(t('toast.nodeNeedsSelection'), 'error');
      return;
    }
    nodeRef.current = {
      objectId: objects[0].id,
      geometry: cloneGeometry(objects[0].geometry),
      locator: null,
      marked: [],
      drag: null,
    };
    setActive(true);
    sync();
    show(t('toast.nodeModeOn'), 'ok');
  }, [exit, show, sync]);

  const syncFromScene = useCallback(() => {
    const state = nodeRef.current;
    if (!state) return;
    const object = sceneRef.current.objects.get(state.objectId);
    if (!object) {
      exit();
      return;
    }
    state.geometry = cloneGeometry(object.geometry);
    sync();
  }, [exit, sync]);

  const commitGeometry = useCallback((next: Geometry2D, label: string) => {
    const state = nodeRef.current;
    if (!state) return;
    state.geometry = next;
    store.execute(new ReplaceGeometryCommand(
      [state.objectId],
      new Map([[state.objectId, next]]),
      label,
    ));
    sync();
  }, [store, sync]);

  const pointerDown = useCallback((event: PointerEvent, host: HTMLElement) => {
    const state = nodeRef.current;
    if (!state) return false;
    const rect = host.getBoundingClientRect();
    const screenX = event.clientX - rect.left;
    const screenY = event.clientY - rect.top;
    let best: NodeLocator | null = null;
    let bestDistance = 12;
    const object = sceneRef.current.objects.get(state.objectId);
    for (const entry of entriesFor(state)) {
      const screen = renderer.worldToScreen(object ? transformPoint(entry.point, object.transform) : entry.point);
      const distance = Math.hypot(screen.x - screenX, screen.y - screenY);
      if (distance <= bestDistance) {
        bestDistance = distance;
        best = entry.locator;
      }
    }
    if (best) {
      if (event.shiftKey) {
        // Shift 点选：累积/移除多节点对齐集合，不进入拖拽。
        const exists = state.marked.some((locator) => sameLocator(locator, best as NodeLocator));
        state.marked = exists
          ? state.marked.filter((locator) => !sameLocator(locator, best as NodeLocator))
          : [...state.marked, best];
        state.locator = best;
      } else {
        state.locator = best;
        state.marked = [];
        state.drag = { locator: best, original: cloneGeometry(state.geometry) };
        host.setPointerCapture(event.pointerId);
      }
    } else {
      state.locator = null;
      state.marked = [];
    }
    sync();
    return true;
  }, [entriesFor, renderer, sync]);

  const pointerMove = useCallback((event: PointerEvent) => {
    const state = nodeRef.current;
    if (!state?.drag) return false;
    const object = sceneRef.current.objects.get(state.objectId);
    if (!object) return true;
    const world = renderer.clientToWorld(event.clientX, event.clientY);
    const local = inverseTransformPoint(world, object.transform);
    const next = moveNode(state.drag.original, state.drag.locator, local);
    state.geometry = next;
    const preview: SceneState = { ...sceneRef.current, objects: new Map(sceneRef.current.objects) };
    preview.objects.set(object.id, { ...object, geometry: next });
    renderer.setScene(preview);
    sync();
    return true;
  }, [renderer, sync]);

  const pointerUp = useCallback(() => {
    const state = nodeRef.current;
    if (!state?.drag) return false;
    const drag = state.drag;
    state.drag = null;
    const geometry = state.geometry;
    state.geometry = drag.original;
    renderer.setScene(sceneRef.current);
    commitGeometry(geometry, 'Move node');
    return true;
  }, [commitGeometry, renderer]);

  const action = useCallback((name: string) => {
    const state = nodeRef.current;
    if (!state) return;
    if (name === 'node-exit') {
      exit();
      return;
    }
    if (name === 'node-simplify') {
      commitGeometry(simplifyGeometry(state.geometry, Number.isFinite(tolerance) ? tolerance : 0.5), 'Simplify nodes');
      state.locator = null;
      sync();
      return;
    }
    if (name.startsWith('node-align-')) {
      const mode = name.slice('node-align-'.length) as AlignMode;
      // 对齐集合：shift 标记的节点 + 当前主选节点（去重在 core 内做）。
      const locators = [...state.marked, ...(state.locator ? [state.locator] : [])];
      if (locators.length < 2) {
        show(t('toast.nodeNeedsTwo'), 'error');
        return;
      }
      commitGeometry(alignNodes(state.geometry, locators, mode), 'Align nodes');
      state.marked = [];
      state.locator = null;
      sync();
      return;
    }
    if (!state.locator) {
      show(t('toast.nodeNeedsNode'), 'error');
      return;
    }
    const locator = state.locator;
    if (name === 'node-cut') {
      commitGeometry(cutAtNode(state.geometry, locator), 'Node cut');
      state.locator = null;
      state.marked = [];
      sync();
      return;
    }
    if (name === 'node-delete') {
      commitGeometry(deleteNode(state.geometry, locator), 'Delete node');
      state.locator = null;
    } else if (name === 'node-break') {
      commitGeometry(breakNode(state.geometry, locator), 'Break node');
      state.locator = null;
    } else if (name === 'node-insert') {
      const points = contourFor(state.geometry, locator);
      if (!points) return;
      const nextIndex = locator.kind === 'closed' ? (locator.index + 1) % points.length : locator.index + 1;
      const next = points[nextIndex];
      if (!next) return;
      const current = points[locator.index];
      commitGeometry(
        insertNode(state.geometry, locator, { x: (current.x + next.x) / 2, y: (current.y + next.y) / 2 }),
        'Insert node',
      );
    }
    sync();
  }, [commitGeometry, exit, show, sync, tolerance]);

  const moveSelectedTo = useCallback((world: Point) => {
    const state = nodeRef.current;
    if (!state?.locator) return;
    const object = sceneRef.current.objects.get(state.objectId);
    if (!object) return;
    commitGeometry(moveNode(state.geometry, state.locator, inverseTransformPoint(world, object.transform)), 'Move node');
  }, [commitGeometry]);

  return {
    selectedPoint,
    moveSelectedTo,
    active,
    tolerance,
    setTolerance,
    toggle,
    exit,
    syncFromScene,
    pointerDown,
    pointerMove,
    pointerUp,
    action,
  };
}
