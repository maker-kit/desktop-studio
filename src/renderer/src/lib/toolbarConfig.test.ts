import { describe, expect, it, vi } from 'vitest';
import {
  TOOLBAR_FOOTER,
  TOOL_GROUPS,
  dispatchToolItem,
  groupKeyForTool,
  type ToolItem,
  type ToolItemHandlers,
} from './toolbarConfig';

function handlers(): ToolItemHandlers {
  return {
    onTool: vi.fn(),
    onImport: vi.fn(),
    onImageAdjust: vi.fn(),
    onSample: vi.fn(),
  };
}

function groupItem(groupKey: string, itemKey: string): ToolItem {
  const group = TOOL_GROUPS.find((candidate) => candidate.key === groupKey)!;
  return group.items!.find((item) => item.key === itemKey)!;
}

describe('TOOL_GROUPS structure', () => {
  it('lists the six top-level groups in order', () => {
    expect(TOOL_GROUPS.map((group) => group.key)).toEqual(['select', 'shape', 'image', 'text', '3d', 'mako']);
  });

  it('select has no items (direct trigger)', () => {
    const select = TOOL_GROUPS.find((group) => group.key === 'select')!;
    expect(select.items).toBeUndefined();
    expect(select.placeholder).toBeFalsy();
  });

  it('3d and mako are placeholders with no items', () => {
    for (const key of ['3d', 'mako'] as const) {
      const group = TOOL_GROUPS.find((candidate) => candidate.key === key)!;
      expect(group.placeholder).toBe(true);
      expect(group.items).toBeUndefined();
    }
  });

  it('shape exposes rect/circle/line/polygon/star enabled and the remaining placeholders disabled', () => {
    for (const key of ['rect', 'circle', 'line', 'polygon', 'star']) {
      expect(groupItem('shape', key).disabled).toBeFalsy();
    }
    for (const key of ['vector', 'trim']) {
      expect(groupItem('shape', key).disabled).toBe(true);
    }
  });

  it('image group wires import + imageAdjust as actions', () => {
    expect(groupItem('image', 'import').kind).toBe('action');
    expect(groupItem('image', 'imageAdjust').kind).toBe('action');
  });

  it('text group creates text as a tool item', () => {
    expect(groupItem('text', 'text').kind).toBe('tool');
  });

  it('footer holds process + fit only', () => {
    expect(TOOLBAR_FOOTER.map((item) => item.key)).toEqual(['apps', 'process', 'fit']);
  });
});

describe('groupKeyForTool', () => {
  it('maps active tools to their owning group', () => {
    expect(groupKeyForTool('select')).toBe('select');
    expect(groupKeyForTool('rect')).toBe('shape');
    expect(groupKeyForTool('circle')).toBe('shape');
    expect(groupKeyForTool('text')).toBe('text');
    expect(groupKeyForTool('unknown')).toBeUndefined();
  });
});

describe('dispatchToolItem', () => {
  it('tool items call onTool with the key', () => {
    const h = handlers();
    expect(dispatchToolItem(groupItem('shape', 'rect'), h)).toBe(true);
    expect(h.onTool).toHaveBeenCalledWith('rect');
  });

  it('action items call the matching callback', () => {
    const h = handlers();
    dispatchToolItem(groupItem('image', 'import'), h);
    dispatchToolItem(groupItem('image', 'imageAdjust'), h);
    dispatchToolItem(groupItem('shape', 'sample'), h);
    expect(h.onImport).toHaveBeenCalledTimes(1);
    expect(h.onImageAdjust).toHaveBeenCalledTimes(1);
    expect(h.onSample).toHaveBeenCalledTimes(1);
  });

  it('disabled items trigger nothing', () => {
    const h = handlers();
    expect(dispatchToolItem(groupItem('shape', 'vector'), h)).toBe(false);
    expect(h.onTool).not.toHaveBeenCalled();
  });
});
