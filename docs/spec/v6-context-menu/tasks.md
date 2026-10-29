# V6 · 右键上下文菜单 — Tasks

> 依据 requirements.md + design.md。纯 UI 层，零新命令、不改 core。整包一个事务。

## 阶段 1：ContextMenu 基础组件
- [ ] 1.1 `components/ui/ContextMenu.tsx` + ui.css 段：fixed 定位(x,y)、边界翻转、分组渲染、hover/disabled 态、~150ms 淡入、走 token。
- [ ] 1.2 键盘：方向键跳过 disabled、Enter 执行、Esc 关闭、focus 陷阱；透传 data-testid。

## 阶段 2：items 构造（纯函数，可测）
- [ ] 2.1 `buildContextItems(selection, actions, t)`：edit(并/交/差/外扩/内缩/复制) + align(左/中/右/顶/中/底/分布) + op(删除)。
- [ ] 2.2 置灰规则：布尔/对齐 disabled=选中<2；分布<3；删除/复制/偏移<1。
- [ ] 2.3 i18n：`ctx.*` 文案补 en+zh，无裸英文。

## 阶段 3：useContextMenu + 接线
- [ ] 3.1 `hooks/useContextMenu.ts`：open/x/y 态；画布 onContextMenu 阻止默认 + 命中测试（命中已选→保持；命中未选→先选中；空白→首发不弹）。
- [ ] 3.2 命中测试复用画布现有拾取（如需提取纯函数，不改拾取算法）。
- [ ] 3.3 关闭：点外/Esc/wheel/执行后。
- [ ] 3.4 App 顶层挂 `<ContextMenu/>` overlay（DOM 覆盖，不进 Pixi 层）；项 run→调现有 action→关闭。

## 阶段 4：收口
- [ ] 4.1 单测：buildContextItems 各 n 的 disabled 正确；点击项调对应 action（mock）。
- [ ] 4.2 （可选）E2E：选 2 对象右键→菜单出现→点并集→对象数变化。
- [ ] 4.3 `npm test` 全绿 + `npm run e2e` 不回归 + `npm run build` 过。
- [ ] 4.4 无巨型文件；未改 useEditorActions/core/pixiRenderer 核心逻辑。

**产出**：右键上下文菜单（布尔/对齐/变换/复制/删除，置灰感知、边界翻转、键盘可达、走 token），复用现有命令可撤销，单测/E2E/build 全绿（验收 1–5）。

## 不在本 spec
空白右键完整菜单、自定义菜单项、新编辑命令；偏移精确值（仍走 Inspector）。
