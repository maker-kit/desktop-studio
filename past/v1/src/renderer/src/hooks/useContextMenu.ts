import type { SceneState } from '../../../core/types';
import { expandGroups } from '../../../core/groups';
import { useCallback, useEffect, useMemo, useState, type MouseEvent } from 'react';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { buildContextItems, type ContextActions, type ContextMenuItem } from '../lib/contextMenu';

interface ContextMenuArgs {
  renderer: PixiRenderer;
  selectionCount: number;
  /** 选中的是单个文字对象：菜单加“编辑文字”。 */
  canEditText?: boolean;
  hasGroup?: boolean;
  /** 当前场景（右键选中组合成员时扩展到整组）。 */
  sceneOf: () => SceneState;
  selectionRef: { current: string[] };
  setSelection: (ids: string[]) => void;
  actions: ContextActions;
}

export interface ContextMenuApi {
  open: boolean;
  x: number;
  y: number;
  items: ContextMenuItem[];
  close: () => void;
  /** 画布容器的 onContextMenu：阻止默认浏览器菜单 + 命中测试 + 开合。 */
  onContextMenu: (event: MouseEvent) => void;
}

interface MenuState {
  open: boolean;
  x: number;
  y: number;
}

export function useContextMenu(args: ContextMenuArgs): ContextMenuApi {
  const { renderer, selectionCount, canEditText = false, hasGroup = false, sceneOf, selectionRef, setSelection, actions } = args;
  const [state, setState] = useState<MenuState>({ open: false, x: 0, y: 0 });

  const close = useCallback(() => {
    setState((current) => (current.open ? { ...current, open: false } : current));
  }, []);

  const onContextMenu = useCallback((event: MouseEvent) => {
    event.preventDefault();
    // macOS 上 Ctrl+左键会被系统当成右键；这里 Ctrl+左键 用于多选，不弹菜单。
    if (event.ctrlKey && event.button === 0) return;
    const world = renderer.clientToWorld(event.clientX, event.clientY);
    const hit = renderer.hitTest(world);
    if (!hit) {
      // 命中空白：首发不弹（R4 降范围）。
      close();
      return;
    }
    // 命中未选对象 → 先选中它再弹；命中已选 → 保持选区。
    if (!selectionRef.current.includes(hit.id)) {
      setSelection(expandGroups(sceneOf(), [hit.id]));
    }
    setState({ open: true, x: event.clientX, y: event.clientY });
  }, [close, renderer, sceneOf, selectionRef, setSelection]);

  // 滚动画布关闭（wheel）。
  useEffect(() => {
    if (!state.open) return;
    const onWheel = () => close();
    window.addEventListener('wheel', onWheel, { passive: true });
    return () => window.removeEventListener('wheel', onWheel);
  }, [state.open, close]);

  // items 随选区数量实时重算（置灰感知）。
  const items = useMemo(
    () => buildContextItems(selectionCount, actions, { canEditText, hasGroup }),
    [selectionCount, actions, canEditText, hasGroup],
  );

  return { open: state.open, x: state.x, y: state.y, items, close, onContextMenu };
}
