// 右键菜单项构造：纯函数，把「选区大小 + 现有 action」映射成带置灰规则的菜单项。
// 零新命令——每项只是现有 useEditorActions 方法的调用壳。

import type { ArrangeMode } from '../../../core/commands';
import { t } from '../../../shell/i18n';

export type ContextGroup = 'edit' | 'align' | 'op';

export interface ContextMenuItem {
  key: string;
  group: ContextGroup;
  label: string;
  disabled: boolean;
  run: () => void | Promise<void>;
}

/** 菜单只依赖这几个现有 action（不改签名、不新增）。 */
export interface ContextActions {
  booleanSelection: (op: 'union' | 'intersect' | 'difference') => void | Promise<void>;
  offsetSelection: (delta: number) => void | Promise<void>;
  arrange: (mode: ArrangeMode) => void;
  deleteSelection: () => void;
  /** 原地编辑文字（只在选中单个文字对象时出现）。 */
  editText?: () => void;
  group?: () => void;
  ungroup?: () => void;
}

export interface ContextMenuFlags {
  canEditText?: boolean;
  /** 选区里有组合：可取消组合。 */
  hasGroup?: boolean;
}

/**
 * 依据选区数量构造菜单项与置灰规则：
 * - 布尔（并/交/差）、对齐（左/中/右/顶/中/底）：选中 < 2 置灰。
 * - 分布（水平/垂直）：选中 < 3 置灰。
 * - 外扩/内缩/复制/删除：选中 < 1 置灰。
 */
export function buildContextItems(selectionCount: number, actions: ContextActions, flags: ContextMenuFlags = {}): ContextMenuItem[] {
  const { canEditText = false, hasGroup = false } = flags;
  const n = selectionCount;
  const multi = n >= 2;
  const some = n >= 1;
  const distributable = n >= 3;

  const textItems: ContextMenuItem[] = canEditText && actions.editText
    ? [{ key: 'edit-text', group: 'edit', label: t('ctx.editText'), disabled: false, run: actions.editText }]
    : [];

  return [
    ...textItems,
    { key: 'union', group: 'edit', label: t('ctx.union'), disabled: !multi, run: () => actions.booleanSelection('union') },
    { key: 'intersect', group: 'edit', label: t('ctx.intersect'), disabled: !multi, run: () => actions.booleanSelection('intersect') },
    { key: 'difference', group: 'edit', label: t('ctx.difference'), disabled: !multi, run: () => actions.booleanSelection('difference') },
    { key: 'offset-out', group: 'edit', label: t('ctx.offsetOut'), disabled: !some, run: () => actions.offsetSelection(1) },
    { key: 'offset-in', group: 'edit', label: t('ctx.offsetIn'), disabled: !some, run: () => actions.offsetSelection(-1) },
    { key: 'duplicate', group: 'edit', label: t('ctx.duplicate'), disabled: !some, run: () => actions.arrange('duplicate') },

    { key: 'align-left', group: 'align', label: t('ctx.alignLeft'), disabled: !multi, run: () => actions.arrange('left') },
    { key: 'align-center-x', group: 'align', label: t('ctx.alignCenterX'), disabled: !multi, run: () => actions.arrange('center-x') },
    { key: 'align-right', group: 'align', label: t('ctx.alignRight'), disabled: !multi, run: () => actions.arrange('right') },
    { key: 'align-top', group: 'align', label: t('ctx.alignTop'), disabled: !multi, run: () => actions.arrange('top') },
    { key: 'align-center-y', group: 'align', label: t('ctx.alignCenterY'), disabled: !multi, run: () => actions.arrange('center-y') },
    { key: 'align-bottom', group: 'align', label: t('ctx.alignBottom'), disabled: !multi, run: () => actions.arrange('bottom') },
    { key: 'distribute-x', group: 'align', label: t('ctx.distributeX'), disabled: !distributable, run: () => actions.arrange('distribute-x') },
    { key: 'distribute-y', group: 'align', label: t('ctx.distributeY'), disabled: !distributable, run: () => actions.arrange('distribute-y') },

    ...(actions.group ? [{ key: 'group', group: 'op' as const, label: t('ctx.group'), disabled: !multi, run: actions.group }] : []),
    ...(actions.ungroup ? [{ key: 'ungroup', group: 'op' as const, label: t('ctx.ungroup'), disabled: !hasGroup, run: actions.ungroup }] : []),
    { key: 'delete', group: 'op', label: t('ctx.delete'), disabled: !some, run: () => actions.deleteSelection() },
  ];
}

export const CONTEXT_GROUP_ORDER: ContextGroup[] = ['edit', 'align', 'op'];
