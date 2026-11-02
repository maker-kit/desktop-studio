// 工具栏信息架构配置表：一级大类 → 二级项。
// 纯数据——Toolrail 据此渲染一级图标，ToolFlyout 据此渲染二级浮层。
// 功能都已实现，这里只重组入口：不新增命令/几何；占位项 disabled，3d/mako placeholder。

export type ToolGroupKey = 'select' | 'shape' | 'image' | 'text' | '3d' | 'mako';

/** 二级项类型：tool=切 activeTool；action=调一次性回调（import/imageAdjust…）。 */
export type ToolItemKind = 'tool' | 'action';

export interface ToolItem {
  key: string;
  /** i18n key。 */
  label: string;
  /** 快捷键标注（仅展示，不新增绑定）。 */
  shortcut?: string;
  kind: ToolItemKind;
  /** 占位项：无对应实现，灰显不可点（本期不补几何）。 */
  disabled?: boolean;
}

export interface ToolGroup {
  key: ToolGroupKey;
  icon: string;
  /** i18n key。 */
  label: string;
  /** 二级项；无 items = 一级直接触发（select）。 */
  items?: ToolItem[];
  /** 占位大类（3d/mako）：点击仅提示"即将推出"，不开浮层。 */
  placeholder?: boolean;
}

/** 一级大类（竖排，顺序即渲染顺序）。 */
export const TOOL_GROUPS: ToolGroup[] = [
  {
    key: 'select',
    icon: 'select',
    label: 'toolbar.group.select',
    // 无 items：点击直接激活选择工具。
  },
  {
    key: 'shape',
    icon: 'rect',
    label: 'toolbar.group.shape',
    items: [
      { key: 'line', label: 'toolbar.item.line', shortcut: 'L', kind: 'tool' },
      { key: 'rect', label: 'toolbar.item.rect', shortcut: 'R', kind: 'tool' },
      { key: 'circle', label: 'toolbar.item.circle', shortcut: 'C', kind: 'tool' },
      { key: 'polygon', label: 'toolbar.item.polygon', kind: 'tool' },
      { key: 'star', label: 'toolbar.item.star', kind: 'tool' },
      { key: 'vector', label: 'toolbar.item.vector', shortcut: 'P', kind: 'tool', disabled: true },
      { key: 'trim', label: 'toolbar.item.trim', shortcut: '⌘T', kind: 'tool', disabled: true },
      // 示例构图：现有辅助入口，归入图形大类（加一组演示图形），复用 onSample，不新增命令。
      { key: 'sample', label: 'toolbar.item.sample', kind: 'action' },
    ],
  },
  {
    key: 'image',
    icon: 'image',
    label: 'toolbar.group.image',
    items: [
      { key: 'import', label: 'toolbar.item.import', kind: 'action' },
      { key: 'imageAdjust', label: 'toolbar.item.imageAdjust', kind: 'action' },
    ],
  },
  {
    key: 'text',
    icon: 'text',
    label: 'toolbar.group.text',
    items: [
      { key: 'text', label: 'toolbar.item.createText', shortcut: 'T', kind: 'tool' },
    ],
  },
  {
    key: '3d',
    icon: 'cube',
    label: 'toolbar.group.3d',
    placeholder: true,
  },
  {
    key: 'mako',
    icon: 'spark',
    label: 'toolbar.group.mako',
    placeholder: true,
  },
];

/** 底部独立操作（不进大类二级）：加工 / 适应视图。 */
export interface ToolbarFooterItem {
  key: 'apps' | 'process' | 'fit';
  icon: string;
  label: string;
}

export const TOOLBAR_FOOTER: ToolbarFooterItem[] = [
  // 应用中心（v11 R11）：低频工具的统一入口，打开左侧抽屉。
  { key: 'apps', icon: 'cube', label: 'apps.title' },
  { key: 'process', icon: 'play', label: 'rail.process' },
  { key: 'fit', icon: 'fit', label: 'rail.fit' },
];

/** 二级项点击分派到的回调集合（复用 App 现有方法，不新增命令）。 */
export interface ToolItemHandlers {
  onTool: (tool: string) => void;
  onImport: () => void;
  onImageAdjust: () => void;
  onSample: () => void;
}

/**
 * 把二级项分派到对应回调：
 * - disabled 项不触发任何动作。
 * - kind='tool' → onTool(key)；kind='action' → 按 key 调 import/imageAdjust/sample。
 * 返回是否触发了动作（供测试/调用方判断）。
 */
export function dispatchToolItem(item: ToolItem, handlers: ToolItemHandlers): boolean {
  if (item.disabled) return false;
  if (item.kind === 'tool') {
    handlers.onTool(item.key);
    return true;
  }
  if (item.key === 'import') { handlers.onImport(); return true; }
  if (item.key === 'imageAdjust') { handlers.onImageAdjust(); return true; }
  if (item.key === 'sample') { handlers.onSample(); return true; }
  return false;
}

/**
 * activeTool 属于哪个大类（当前大类高亮用）。占位/无映射返回 undefined。
 * 维护耦合：与 ui-types 的 Tool 联合类型手动对齐——新增 activeTool 取值须在此登记，否则不高亮其大类。
 */
export function groupKeyForTool(tool: string): ToolGroupKey | undefined {
  if (tool === 'select') return 'select';
  if (tool === 'rect' || tool === 'circle' || tool === 'line' || tool === 'polygon' || tool === 'star') return 'shape';
  if (tool === 'text') return 'text';
  return undefined;
}
