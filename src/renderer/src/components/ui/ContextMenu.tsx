import { useState } from 'react';
import { cx } from './cx';
import { FloatingMenu } from './FloatingMenu';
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

/** 画布右键菜单（v6）。基于共用 FloatingMenu 基座，渲染分组列表，行为/testid 保持不变。 */
export function ContextMenu({ open, x, y, items, onClose, ...rest }: ContextMenuProps) {
  const [activeKey, setActiveKey] = useState<string | null>(null);
  const enabledKeys = items.filter((item) => !item.disabled).map((item) => item.key);

  const run = (item: ContextMenuItem) => {
    if (item.disabled) return;
    void item.run();
    onClose();
  };

  const activate = (key: string) => {
    const item = items.find((candidate) => candidate.key === key);
    if (item) run(item);
  };

  return (
    <FloatingMenu
      open={open}
      anchor={{ left: x, top: y }}
      onClose={onClose}
      enabledKeys={enabledKeys}
      activeKey={activeKey}
      setActiveKey={setActiveKey}
      onActivate={activate}
      className="ui-context-menu"
      data-testid="context-menu"
      aria-label={rest['aria-label']}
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
    </FloatingMenu>
  );
}
