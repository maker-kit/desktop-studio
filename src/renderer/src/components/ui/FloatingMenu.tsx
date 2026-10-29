import { useEffect, useLayoutEffect, useRef, useState, type ReactNode } from 'react';
import { cx } from './cx';

export interface FloatingAnchor {
  /** 期望左上角位置（视口坐标）。 */
  left: number;
  top: number;
  /** 右侧锚定：优先把菜单放在 flipRightFrom 右边，超出则翻到锚点左侧。 */
  flipRightFrom?: { x: number; width: number };
}

export interface FloatingMenuProps {
  open: boolean;
  anchor: FloatingAnchor;
  onClose: () => void;
  /** 可键盘导航的项（有序，排除 disabled）。 */
  enabledKeys: string[];
  activeKey: string | null;
  setActiveKey: (key: string | null) => void;
  /** Enter / 当前项激活回调。 */
  onActivate: (key: string) => void;
  /** 容器类名（v6=ui-context-menu / v7=ui-tool-flyout）。 */
  className: string;
  /** 滚轮是否关闭浮层。v7 ToolFlyout 需要（spec R2），v6 ContextMenu 保持原行为（false）。 */
  closeOnWheel?: boolean;
  /**
   * 点外关闭时忽略的锚点元素（如打开浮层的工具栏按钮）。
   * 避免「点锚点按钮」被当成外部点击：否则 pointerdown 先关、紧接的 click 又重开，toggle 失效。
   */
  ignoreTarget?: HTMLElement | null;
  maxHeight?: number;
  children: ReactNode;
  'aria-label'?: string;
  'data-testid'?: string;
}

const MARGIN = 8;

/**
 * 浮层基座：定位(边界翻转) + 键盘(方向跳过 disabled / Enter / Esc / Tab focus 陷阱) +
 * 点外/Esc/wheel 关闭 + 自动聚焦。v6 ContextMenu 与 v7 ToolFlyout 共用，防两套/防巨石。
 * 渲染什么项由各封装经 children 决定，这里只管通用浮层行为。
 */
export function FloatingMenu(props: FloatingMenuProps) {
  const { open, anchor, onClose, enabledKeys, activeKey, setActiveKey, onActivate, className, closeOnWheel = false, ignoreTarget, maxHeight, children } = props;
  const ref = useRef<HTMLDivElement>(null);
  const [pos, setPos] = useState({ left: anchor.left, top: anchor.top });

  // 打开/尺寸变化后重算定位：右侧锚定优先，超出视口则翻转收进可视区。
  useLayoutEffect(() => {
    if (!open) return;
    const el = ref.current;
    if (!el) return;
    const rect = el.getBoundingClientRect();
    const vw = window.innerWidth;
    const vh = window.innerHeight;
    let left = anchor.left;
    let top = anchor.top;
    if (anchor.flipRightFrom && left + rect.width + MARGIN > vw) {
      left = Math.max(MARGIN, anchor.flipRightFrom.x - rect.width);
    } else if (left + rect.width + MARGIN > vw) {
      left = Math.max(MARGIN, vw - rect.width - MARGIN);
    }
    if (top + rect.height + MARGIN > vh) top = Math.max(MARGIN, vh - rect.height - MARGIN);
    setPos({ left, top });
  }, [open, anchor.left, anchor.top, anchor.flipRightFrom, children]);

  // 打开时聚焦容器 + 默认选中首个可用项。
  // 依赖项集（enabledKey）：浮层不卸载而切换内容（如换大类）时，重置键盘高亮到新集首项。
  const enabledKey = enabledKeys.join('|');
  useEffect(() => {
    if (!open) return;
    setActiveKey(enabledKeys[0] ?? null);
    const id = window.requestAnimationFrame(() => ref.current?.focus());
    return () => window.cancelAnimationFrame(id);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [open, enabledKey]);

  // 点菜单外关闭（捕获阶段，先于其他逻辑）。
  useEffect(() => {
    if (!open) return;
    const onPointerDown = (event: PointerEvent) => {
      const target = event.target as Node;
      if (ref.current?.contains(target)) return;
      // 锚点按钮上的点击交给它自己的 onClick（toggle），不在此处关闭。
      if (ignoreTarget?.contains(target)) return;
      onClose();
    };
    window.addEventListener('pointerdown', onPointerDown, true);
    return () => window.removeEventListener('pointerdown', onPointerDown, true);
  }, [open, onClose, ignoreTarget]);

  // 滚轮关闭（仅在 closeOnWheel 开启时；v6 ContextMenu 默认关闭以保持原行为）。
  useEffect(() => {
    if (!open || !closeOnWheel) return;
    const onWheel = () => onClose();
    window.addEventListener('wheel', onWheel, { passive: true });
    return () => window.removeEventListener('wheel', onWheel);
  }, [open, closeOnWheel, onClose]);

  if (!open) return null;

  const moveActive = (direction: 1 | -1) => {
    if (enabledKeys.length === 0) return;
    const index = enabledKeys.findIndex((key) => key === activeKey);
    const next = (index + direction + enabledKeys.length) % enabledKeys.length;
    setActiveKey(enabledKeys[next]);
  };

  const onKeyDown = (event: React.KeyboardEvent<HTMLDivElement>) => {
    if (event.key === 'Escape') {
      event.preventDefault();
      onClose();
    } else if (event.key === 'ArrowDown') {
      event.preventDefault();
      moveActive(1);
    } else if (event.key === 'ArrowUp') {
      event.preventDefault();
      moveActive(-1);
    } else if (event.key === 'Enter') {
      event.preventDefault();
      if (activeKey) onActivate(activeKey);
    } else if (event.key === 'Tab') {
      // focus 陷阱：Tab 在菜单内循环。
      event.preventDefault();
      moveActive(event.shiftKey ? -1 : 1);
    }
  };

  return (
    <div
      ref={ref}
      className={cx('ui-floating-menu', className)}
      role="menu"
      aria-label={props['aria-label']}
      data-testid={props['data-testid']}
      tabIndex={-1}
      style={{ left: pos.left, top: pos.top, maxHeight }}
      onKeyDown={onKeyDown}
    >
      {children}
    </div>
  );
}
