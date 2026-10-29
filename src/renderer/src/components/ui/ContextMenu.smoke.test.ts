import { createElement } from 'react';
import { renderToString } from 'react-dom/server';
import { describe, expect, it, vi } from 'vitest';
import { ContextMenu } from './ContextMenu';
import { buildContextItems } from '../../lib/contextMenu';

// 验证 v6 ContextMenu 改走共用 FloatingMenu 基座后，结构/testid/置灰渲染不变。
function actions() {
  return {
    booleanSelection: vi.fn(),
    offsetSelection: vi.fn(),
    arrange: vi.fn(),
    deleteSelection: vi.fn(),
  };
}

describe('ContextMenu on FloatingMenu base (v6 regression)', () => {
  it('renders nothing when closed', () => {
    const html = renderToString(createElement(ContextMenu, {
      open: false,
      x: 10,
      y: 10,
      items: buildContextItems(2, actions()),
      onClose: () => {},
    }));
    expect(html).toBe('');
  });

  it('renders menu container, group items and testids when open', () => {
    const html = renderToString(createElement(ContextMenu, {
      open: true,
      x: 10,
      y: 10,
      items: buildContextItems(2, actions()),
      onClose: () => {},
    }));
    expect(html).toContain('data-testid="context-menu"');
    expect(html).toContain('ui-context-menu');
    expect(html).toContain('ui-floating-menu');
    expect(html).toContain('data-testid="ctx-union"');
    expect(html).toContain('data-testid="ctx-delete"');
  });

  it('keeps disabled rendering: n<2 disables boolean, n>=1 enables delete', () => {
    const html = renderToString(createElement(ContextMenu, {
      open: true,
      x: 0,
      y: 0,
      items: buildContextItems(1, actions()),
      onClose: () => {},
    }));
    // 单选：union 置灰（disabled 属性在），delete 可用。
    expect(/data-testid="ctx-union"[^>]*disabled/.test(html)).toBe(true);
    expect(/data-testid="ctx-delete"[^>]*disabled/.test(html)).toBe(false);
  });
});
