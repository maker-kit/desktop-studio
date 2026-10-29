import { createElement } from 'react';
import { renderToString } from 'react-dom/server';
import { describe, expect, it } from 'vitest';
import { initI18n } from '../../../../shell/i18n';
import { ToolFlyout } from './ToolFlyout';
import type { ToolItem } from '../../lib/toolbarConfig';

initI18n('en');

const anchorRect = { top: 100, right: 60, left: 10, width: 50 };
const items: ToolItem[] = [
  { key: 'rect', label: 'toolbar.item.rect', shortcut: 'R', kind: 'tool' },
  { key: 'circle', label: 'toolbar.item.circle', shortcut: 'C', kind: 'tool' },
  { key: 'polygon', label: 'toolbar.item.polygon', kind: 'tool', disabled: true },
];

describe('ToolFlyout render (v7)', () => {
  it('renders nothing when closed', () => {
    const html = renderToString(createElement(ToolFlyout, {
      open: false, anchorRect, items, onSelect: () => {}, onClose: () => {},
    }));
    expect(html).toBe('');
  });

  it('renders items with testids, shortcuts and the flyout container when open', () => {
    const html = renderToString(createElement(ToolFlyout, {
      open: true, anchorRect, items, activeKey: 'rect', onSelect: () => {}, onClose: () => {},
    }));
    expect(html).toContain('data-testid="tool-flyout"');
    expect(html).toContain('ui-floating-menu');
    expect(html).toContain('data-testid="tool-rect"');
    expect(html).toContain('data-testid="tool-circle"');
    expect(html).toContain('>R<');
    expect(html).toContain('Rectangle');
  });

  it('marks the active tool as checked and placeholders as disabled', () => {
    const html = renderToString(createElement(ToolFlyout, {
      open: true, anchorRect, items, activeKey: 'rect', onSelect: () => {}, onClose: () => {},
    }));
    expect(/data-testid="tool-rect"[^>]*aria-checked="true"/.test(html)).toBe(true);
    expect(/data-testid="tool-polygon"[^>]*disabled/.test(html)).toBe(true);
  });
});
