import { useState } from 'react';
import { cx } from './cx';
import { FloatingMenu } from './FloatingMenu';
import { Icon } from '../../lib/icons';
import { t } from '../../../../shell/i18n';
import type { ToolItem } from '../../lib/toolbarConfig';

export interface ToolFlyoutProps {
  open: boolean;
  /** 一级图标在视口中的位置（右侧锚定用）。 */
  anchorRect: { top: number; right: number; left: number; width: number };
  items: ToolItem[];
  /** 当前激活项 key（勾选/高亮）。 */
  activeKey?: string;
  onSelect: (item: ToolItem) => void;
  onClose: () => void;
  /** 打开该浮层的一级按钮，点外关闭时忽略它（让按钮自己 toggle）。 */
  ignoreTarget?: HTMLElement | null;
  'aria-label'?: string;
}

const GAP = 6;
const MAX_HEIGHT = 360;

/** 工具栏二级浮层（v7）。基于共用 FloatingMenu：右侧锚定、从上到下、可滚动、快捷键标注、勾选当前。 */
export function ToolFlyout({ open, anchorRect, items, activeKey, onSelect, onClose, ignoreTarget, ...rest }: ToolFlyoutProps) {
  const [navKey, setNavKey] = useState<string | null>(null);
  const enabledKeys = items.filter((item) => !item.disabled).map((item) => item.key);

  const run = (item: ToolItem) => {
    if (item.disabled) return;
    onSelect(item);
    onClose();
  };

  const activate = (key: string) => {
    const item = items.find((candidate) => candidate.key === key);
    if (item) run(item);
  };

  return (
    <FloatingMenu
      open={open}
      anchor={{
        left: anchorRect.right + GAP,
        top: anchorRect.top,
        flipRightFrom: { x: anchorRect.left - GAP, width: anchorRect.width },
      }}
      onClose={onClose}
      enabledKeys={enabledKeys}
      activeKey={navKey}
      setActiveKey={setNavKey}
      onActivate={activate}
      className="ui-tool-flyout"
      closeOnWheel
      ignoreTarget={ignoreTarget}
      maxHeight={MAX_HEIGHT}
      data-testid="tool-flyout"
      aria-label={rest['aria-label']}
    >
      {items.map((item) => (
        <button
          key={item.key}
          type="button"
          role="menuitem"
          data-testid={`tool-${item.key}`}
          className={cx(
            'ui-tool-flyout__item',
            item.key === navKey && 'is-active',
            item.key === activeKey && 'is-current',
          )}
          disabled={item.disabled}
          tabIndex={-1}
          aria-checked={item.key === activeKey}
          onMouseEnter={() => !item.disabled && setNavKey(item.key)}
          onClick={() => run(item)}
        >
          <span className="ui-tool-flyout__check">
            {item.key === activeKey ? <Icon name="check" /> : null}
          </span>
          <span className="ui-tool-flyout__label">{t(item.label)}</span>
          {item.shortcut ? <span className="ui-tool-flyout__shortcut">{item.shortcut}</span> : null}
        </button>
      ))}
    </FloatingMenu>
  );
}
