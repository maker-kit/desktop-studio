# V6 · 右键上下文菜单 — Design

> 依据 requirements.md。本质：**一个 ContextMenu 组件 + 一个定位/开合 hook + 连到 useEditorActions 已有方法**。零新命令、零改 core。

## 0. 结构
```
useContextMenu (开合+定位+命中选中态)   ← 新 hook
   ↓ 提供 items（含 disabled 规则）
<ContextMenu/> (components/ui，渲染+键盘+边界翻转)  ← 新基础组件
   ↓ onSelect
useEditorActions 已有方法（booleanSelection/offsetSelection/arrange/deleteSelection/duplicate）
```

## 1. 现有可复用 action（useEditorActions，不新增）
- `booleanSelection('union'|'intersect'|'difference')`
- `offsetSelection(delta)`（外扩正 / 内缩负）
- `arrange(mode)`：`'left'|'center-x'|'right'|'top'|'center-y'|'bottom'|'distribute-x'|'distribute-y'|'duplicate'`（复制=duplicate）
- `deleteSelection()`
> 菜单项 = 这些方法的调用壳。布尔/偏移已是 async（内部走 v4 Worker），菜单点击后 await 即可。

## 2. useContextMenu（新 hook）
- 状态：`{ open: boolean; x: number; y: number }`（React state，纯 UI 态，不入 SceneState）。
- 触发：画布 `onContextMenu`（阻止默认）→ 命中测试：
  - 右键落点命中已选对象 → 保持选区、open at (x,y)；
  - 命中未选对象 → 先 `setSelection([该对象])` 再 open；
  - 命中空白 → 首发不弹（R4 降范围）。
- 命中测试复用画布现有拾取逻辑（useCanvasInteraction 里已有 hitTest 类逻辑；若无导出则提取一个纯函数，不改拾取算法）。
- 关闭：点菜单外 / Esc / wheel 滚动 / 执行后。

## 3. items 构造（含置灰规则，R3）
```ts
const n = selection.length;
const multi = n >= 2;
items = [
  { group:'edit',  key:'union',      label:t('ctx.union'),      disabled:!multi, run:()=>booleanSelection('union') },
  { ... intersect/difference 同，disabled:!multi },
  { group:'edit',  key:'offset-out', label:t('ctx.offsetOut'),  disabled:n<1,    run:()=>offsetSelection(+1) },
  { ... offset-in: offsetSelection(-1) },
  { group:'edit',  key:'duplicate',  label:t('ctx.duplicate'),  disabled:n<1,    run:()=>arrange('duplicate') },
  { group:'align', key:'left'/'center-x'/'top'... disabled:!multi, run:()=>arrange(mode) },
  { group:'align', key:'distribute-x'/'y', disabled:n<3, run:()=>arrange(mode) },  // 分布需>2
  { group:'op',    key:'delete',     label:t('ctx.delete'),     disabled:n<1,    run:()=>deleteSelection() },
];
```
- 偏移步长首发固定 ±1mm（与现有 Inspector 偏移一致）；精确值仍走 Inspector。
- 分组渲染：edit / align / op，组间弱分隔线。

## 4. ContextMenu 组件（components/ui）
- props：`open, x, y, items, onClose`。
- 渲染：fixed 定位到 (x,y)；**边界翻转**（右/下超出视口则向左/上展开）。
- 样式：token——`--panel-raised` 底、`--radius`、`--shadow`、无边框、组间 `--line` 弱分隔；hover 项 `--fill-weak`；disabled 项降透明+不可点。~150ms 淡入（`--dur`/`--ease`）。
- 键盘：方向键在**非 disabled** 项间移动、Enter 执行、Esc 关闭；focus 陷阱在菜单内。
- 可透传 data-testid（E2E 用）。

## 5. 接线（App / 画布层）
- 画布容器加 `onContextMenu`（阻止默认浏览器右键菜单）→ useContextMenu 开。
- `<ContextMenu/>` 挂在 App 顶层 overlay（不进画布 Pixi 层，纯 DOM 覆盖）。
- 执行项 → 调对应 action（已有）→ 关闭。

## 6. 代码组织（防巨型）
- `components/ui/ContextMenu.tsx`（+ ui.css 样式段）、`hooks/useContextMenu.ts`。
- items 构造放 hook 内或一个纯函数 `buildContextItems(selection, actions, t)`，便于单测。
- 不碰 useEditorActions / core / pixiRenderer 核心逻辑（画布只加 onContextMenu 监听）。

## 7. 测试策略
- `buildContextItems`：n=0/1/2/3 时各项 disabled 正确（布尔/对齐需≥2、分布≥3、删除/复制/偏移≥1）。
- 点击项 → 调用对应 action（mock actions，断言调用）。
- E2E（可选最小）：选中 2 对象右键 → 菜单出现 → 点并集 → 对象数变化。

## 8. 边界（不碰）
- 零新命令；不改 useEditorActions 方法签名 / core / SceneState / 撤销语义 / 画布渲染。
- 空白右键完整菜单、自定义菜单项——不做。
- 偏移精确值仍走 Inspector，菜单只给 ±1 快捷。
