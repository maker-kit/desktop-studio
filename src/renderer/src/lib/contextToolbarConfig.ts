// 对象上下文栏（R7）的命令配置表：按选中对象类型切换命令集。纯数据，组件只负责渲染。
// action 字符串走 App 现有的 handleAction 分派；不新增命令。

import { isBitmapObject, type SceneObject } from '../../../core/types';

export type SelectionKind = 'path' | 'text' | 'bitmap' | 'multi';

export interface ContextItem {
  key: string;
  /** i18n key。 */
  label: string;
  action: string;
  /** 有图标的项显示为图标按钮（悬停显示名称），省出工具栏宽度。 */
  icon?: string;
  kinds: SelectionKind[];
  /** 未实现：显示但置灰（与工具栏占位口径一致）。 */
  disabled?: boolean;
  /** 至少选中几个对象才可用。 */
  minSelection?: number;
}

export function selectionKind(objects: SceneObject[]): SelectionKind {
  if (objects.length > 1) return 'multi';
  const [object] = objects;
  if (object?.text) return 'text';
  if (isBitmapObject(object)) return 'bitmap';
  return 'path';
}

const ALL: SelectionKind[] = ['path', 'text', 'bitmap', 'multi'];

export const CONTEXT_ITEMS: ContextItem[] = [
  { key: 'flip-h', label: 'ctxbar.flipH', action: 'flip-horizontal', icon: 'flipH', kinds: ALL },
  { key: 'flip-v', label: 'ctxbar.flipV', action: 'flip-vertical', icon: 'flipV', kinds: ALL },
  { key: 'edit-text', label: 'ctxbar.editText', action: 'edit-text', icon: 'pen', kinds: ['text'] },
  { key: 'nodes', label: 'ctxbar.nodes', action: 'toggle-node-edit', icon: 'nodes', kinds: ['path'] },
  { key: 'weld', label: 'ctxbar.weld', action: 'boolean-union', kinds: ['multi'], minSelection: 2 },
  { key: 'offset-out', label: 'selection.offsetOut', action: 'offset-out', icon: 'offsetOut', kinds: ['path', 'multi'] },
  { key: 'offset-in', label: 'selection.offsetIn', action: 'offset-in', icon: 'offsetIn', kinds: ['path', 'multi'] },
  { key: 'adjust', label: 'ctxbar.adjust', action: 'image-open', kinds: ['bitmap'] },
  { key: 'cutout', label: 'ctxbar.cutout', action: 'image-cutout', kinds: ['bitmap'], disabled: true },
  { key: 'crop', label: 'ctxbar.crop', action: 'image-crop', kinds: ['bitmap'], disabled: true },
  { key: 'mask', label: 'ctxbar.mask', action: 'image-mask', kinds: ['bitmap'], disabled: true },
  { key: 'trace', label: 'ctxbar.trace', action: 'image-trace', kinds: ['bitmap'] },
  { key: 'ai', label: 'ctxbar.ai', action: 'image-ai', kinds: ['bitmap'], disabled: true },
];

export const ALIGN_ACTIONS = ['align-left', 'align-center-x', 'align-right', 'align-top', 'align-center-y', 'align-bottom'] as const;
export const DISTRIBUTE_ACTIONS = ['distribute-x', 'distribute-y'] as const;

export function itemsFor(kind: SelectionKind): ContextItem[] {
  return CONTEXT_ITEMS.filter((item) => item.kinds.includes(kind));
}
