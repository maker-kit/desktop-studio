import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import { cx } from './cx';
import type { ContextMenuItem } from '../../lib/contextMenu';
import { CONTEXT_GROUP_ORDER } from '../../lib/contextMenu';

export interface ContextMenuProps {
  open: boolean;
  x: number;
  y: number;
  items: ContextMenuItem[];
  onClose: () => void;
  'aria-label'?: string;
}

const MARGIN = 8;

export function ContextMenu({ open, x, y, items, onClose, ...rest }: ContextMenuProps) {
  const menuRef = useRef<HTMLDivElement>(null);
  const [pos, setPos] = useState({ left: x, top: y });
  const [activeKey, setActiveKey] = useState<string | null>(null);

  const enabled = items.filter((item) => !item.disabled);

  // 打开时把焦点放到第一个可用项；重算定位做边界翻转。
  useLayoutEffect(() => {
    if (!open) return;
    const menu = menuRef.current;
    if (!menu) return;
    const rect = menu.getBoundingClientRect();
    const vw = window.innerWidth;
    const vh = window.innerHeight;
    let left = x;
    let top = y;
    if (x + rect.width + MARGIN > vw) left = Math.max(MARGIN, x - rect.width);
    if (y + rect.height + MARGIN > vh) top = Math.max(MARGIN, y - rect.height);
    setPos({ left, top });
  }, [open, x, y, items.length]);

  useEffect(() => {
    if (!open) return;
    setActiveKey(enabled[0]?.key ?? null);
    // 聚焦菜单容器以接收键盘。
    const id = window.requestAnimationFrame(() => menuRef.current?.focus());
    return () => window.cancelAnimationFrame(id);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [open]);

  // 点菜单外关闭。
  useEffect(() => {
    if (!open) return;
    const onPointerDown = (event: PointerEvent) => {
      if (menuRef.current && !menuRef.current.contains(event.target as Node)) onClose();
    };
    // 捕获阶段，确保先于其他逻辑关闭。
    window.addEventListener('pointerdown', onPointerDown, true);
    return () => window.removeEventListener('pointerdown', onPointerDown, true);
  }, [open, onClose]);

  if (!open) return null;

  const run = (item: ContextMenuItem) => {
    if (item.disabled) return;
    void item.run();
    onClose();
  };

  const moveActive = (direction: 1 | -1) => {
    if (enabled.length === 0) return;
    const index = enabled.findIndex((item) => item.key === activeKey);
    const next = (index + direction + enabled.length) % enabled.length;
    setActiveKey(enabled[next].key);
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
      const item = enabled.find((candidate) => candidate.key === activeKey);
      if (item) run(item);
    } else if (event.key === 'Tab') {
      // focus 陷阱：Tab 在菜单内循环，不逃出。
      event.preventDefault();
      moveActive(event.shiftKey ? -1 : 1);
    }
  };

  return (
    <div
      ref={menuRef}
      className="ui-context-menu"
      role="menu"
      aria-label={rest['aria-label']}
      data-testid="context-menu"
      tabIndex={-1}
      style={{ left: pos.left, top: pos.top }}
      onKeyDown={onKeyDown}
    >
      {CONTEXT_GROUP_ORDER.map((group) => {
        const groupItems = items.filter((item) => item.group === group);
        if (groupItems.length === 0) return null;
        return (
          <div key={group} className="ui-context-menu__group">
            {groupItems.map((item) => (
              <button
                key={item.key}
                type="button"
                role="menuitem"
                data-testid={`ctx-${item.key}`}
                className={cx('ui-context-menu__item', item.key === activeKey && 'is-active')}
                disabled={item.disabled}
                tabIndex={-1}
                onMouseEnter={() => !item.disabled && setActiveKey(item.key)}
                onClick={() => run(item)}
              >
                {item.label}
              </button>
            ))}
          </div>
        );
      })}
    </div>
  );
}
