import { useRef, useState } from 'react';
import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import type { Tool } from '../ui-types';
import {
  TOOLBAR_FOOTER,
  TOOL_GROUPS,
  dispatchToolItem,
  groupKeyForTool,
  type ToolGroup,
  type ToolItem,
} from '../lib/toolbarConfig';
import { Button, ToolFlyout } from './ui';

interface ToolrailProps {
  activeTool: Tool;
  onTool: (tool: Tool) => void;
  onImport: () => void;
  onImageAdjust: () => void;
  onSample: () => void;
  onProcessMode: () => void;
  onApps: () => void;
  onFit: () => void;
  onComingSoon: () => void;
}

export function Toolrail(props: ToolrailProps) {
  const { activeTool, onTool, onImport, onImageAdjust, onSample, onProcessMode, onApps, onFit, onComingSoon } = props;
  const [flyout, setFlyout] = useState<{
    group: ToolGroup;
    rect: { top: number; right: number; left: number; width: number };
  } | null>(null);
  const buttonRefs = useRef<Record<string, HTMLButtonElement | null>>({});
  const activeGroup = groupKeyForTool(activeTool);

  const openFlyout = (group: ToolGroup) => {
    const el = buttonRefs.current[group.key];
    if (!el) return;
    const rect = el.getBoundingClientRect();
    setFlyout({ group, rect: { top: rect.top, right: rect.right, left: rect.left, width: rect.width } });
  };

  const handleGroupClick = (group: ToolGroup) => {
    if (group.placeholder) {
      onComingSoon();
      return;
    }
    if (!group.items || group.items.length === 0) {
      onTool(group.key as Tool);
      setFlyout(null);
      return;
    }
    // 再次点同一大类则收起。
    if (flyout?.group.key === group.key) setFlyout(null);
    else openFlyout(group);
  };

  const handleSelect = (item: ToolItem) => {
    dispatchToolItem(item, {
      onTool: (key) => onTool(key as Tool),
      onImport,
      onImageAdjust,
      onSample,
    });
  };

  const footerAction = (key: 'apps' | 'process' | 'fit') => {
    if (key === 'apps') onApps();
    else if (key === 'process') onProcessMode();
    else onFit();
  };

  return (
    <aside className="toolrail">
      <div className="rail-group">
        {TOOL_GROUPS.map((group) => (
          <Button
            key={group.key}
            ref={(el) => { buttonRefs.current[group.key] = el; }}
            variant="ghost"
            className="rail-btn"
            active={activeGroup === group.key || flyout?.group.key === group.key}
            data-testid={`rail-group-${group.key}`}
            title={t(group.label)}
            onClick={() => handleGroupClick(group)}
            icon={<Icon name={group.icon} />}
          >
            {t(group.label)}
          </Button>
        ))}
      </div>
      <div className="rail-spacer" />
      <div className="rail-divider" />
      {TOOLBAR_FOOTER.map((item) => (
        <Button
          key={item.key}
          variant="ghost"
          className="rail-btn"
          data-testid={`rail-${item.key}`}
          title={t(item.label)}
          onClick={() => footerAction(item.key)}
          icon={<Icon name={item.icon} />}
        >
          {t(item.label)}
        </Button>
      ))}
      {flyout ? (
        <ToolFlyout
          open
          anchorRect={flyout.rect}
          items={flyout.group.items ?? []}
          activeKey={activeTool}
          ignoreTarget={buttonRefs.current[flyout.group.key]}
          aria-label={t(flyout.group.label)}
          onSelect={handleSelect}
          onClose={() => setFlyout(null)}
        />
      ) : null}
    </aside>
  );
}
