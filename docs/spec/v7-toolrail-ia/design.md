# V7 · 工具栏信息架构重构 — Design

> 依据 requirements.md。本质：**一张"一级大类 → 二级项"的配置表 + Toolrail 渲染一级 + 一个二级浮层组件**。功能都在，只重组入口。

## 0. 结构
```
toolbarConfig（配置表：一级大类 → 二级项[]）   ← 新，纯数据/可增删大类
   ↓
<Toolrail/>（渲染一级图标竖排 + 底部 加工/适应视图）
   ↓ 点一级有二级者 → 开
<ToolFlyout/>（右侧浮层：二级项，从上到下、可滚动、快捷键、勾选当前）
   ↓ 选项
激活工具 / 调现有 action（import/image/process…）
```

## 1. 配置表（新，`lib/toolbarConfig.ts`）
```ts
interface ToolItem {
  key: string;            // 'rect' | 'circle' | 'import' | 'trace' | 'imageAdjust' | 'createText' ...
  label: string;          // i18n key
  shortcut?: string;      // 'R' | 'C' | '⌘T' ...（仅展示，不新增绑定）
  kind: 'tool' | 'action';// tool=切 activeTool；action=调一次性方法（如 import）
  disabled?: boolean;     // 占位项
}
interface ToolGroup {
  key: 'select'|'shape'|'image'|'text'|'3d'|'mako';
  icon: string;
  label: string;
  items?: ToolItem[];     // 无 items = 一级直接触发（select）
  placeholder?: boolean;  // 3d/mako：占位，点击提示"即将推出"
}
```
- 一级顺序：select / shape / image / text / 3d(占位) / mako(占位)。
- **shape**：线条(L,占位)/矩形(R)/圆形(C)/多边形(占位)/星形(占位)/矢量(P,占位)/修剪(⌘T,占位)。现有只实到 rect/circle，其余 `disabled: true` 占位（本期不补几何）。
- **image**：导入图片(action→onImport)/描摹(并入导入或占位)/图像调节(action→onImageAdjust)。
- **text**：创建文字(tool→'text' 或 action 打开文字弹窗)。
- **底部独立**（不进大类）：加工 Process(action)、适应视图 Fit(action)。
- 3d/mako：`placeholder:true`，点击仅 toast "即将推出"，不触发空动作。

## 2. Toolrail 重构
- 渲染一级：遍历 config 的 ToolGroup，竖排图标按钮（现有 rail-btn 样式 + token）。
- 点一级：
  - 无 items（select）→ 直接 `onTool('select')`。
  - 有 items → 打开 `<ToolFlyout group=...>`（锚定该图标右侧）。
  - placeholder（3d/mako）→ `show(t('toolbar.comingSoon'),'ok')`，不开浮层。
- 当前激活大类高亮（activeTool 属于哪个大类则该大类亮）。
- 底部 Process/Fit 保持独立按钮。

## 3. ToolFlyout 组件（`components/ui/ToolFlyout.tsx`）
- props：`open, anchorRect(一级图标位置), items, activeKey, onSelect, onClose`。
- 定位：锚点**右侧**弹出；垂直方向从锚点对齐，超出视口底部则上移收进可视区。
- 内容：items 从上到下；**限高 + `overflow-y:auto`**（内容多可滚动）；每项 label + 右侧 shortcut 标注；`activeKey` 项打勾/高亮；`disabled` 项降透明不可点不可聚焦。
- 交互：点项 → onSelect(key) → 关；点外 / Esc / wheel 关。
- 键盘：方向键在非 disabled 项移动、Enter 执行、Esc 关；focus 陷阱。
- 样式：token（`--panel-raised`/`--radius`/`--shadow`/无边框/组内弱分隔/~150ms）。复用或与 v6 ContextMenu 同一套浮层基建（可抽公共 `FloatingMenu`，避免两套）。

> **复用提示**：v6 已有 ContextMenu 浮层（定位/键盘/边界翻转/token）。ToolFlyout 与之高度同构——**优先抽一个公共 `FloatingMenu` 基座**，ContextMenu 与 ToolFlyout 都基于它，防重复、防巨型。

## 4. onSelect 接线
- `kind:'tool'` → `onTool(key as Tool)` 切 activeTool。
- `kind:'action'` → 调对应回调：import→onImport、imageAdjust→onImageAdjust、process→onProcessMode、fit→onFit、createText→（现有文字入口）。
- 这些回调 App 已传给 Toolrail（现状 props 已有 onImport/onSample/onFit/onProcessMode/onImageAdjust）——本期把它们按 config 归位，不改回调本身。

## 5. Tool 类型（`ui-types.ts`）
- 现 `Tool = 'select'|'rect'|'circle'|'text'` 保持（activeTool 仍是具体工具）。
- 新增的是**配置层的分组**（ToolGroup/ToolItem），不改 activeTool 的取值集（除非接入新 tool）。占位项不进 Tool 联合类型。

## 6. 代码组织（防巨型）
- `lib/toolbarConfig.ts`（配置表 + 占位标记）、`components/ui/ToolFlyout.tsx`（或公共 FloatingMenu + 两个薄封装）。
- Toolrail 只做"渲染一级 + 开浮层"，不堆逻辑。
- 配置驱动：加/改大类改配置表即可（为将来 3d/mako 真接入留低成本入口，但**不做可拆卸机制**）。

## 7. 测试策略
- toolbarConfig：一级顺序、各大类 items、占位项 disabled 正确。
- ToolFlyout：选 tool 项触发 onTool、action 项触发对应回调、disabled 不可选、Esc 关（mock）。
- E2E：现有 rail-import 等锚点不回归（若 testid 位置变，同步更新用例、保持功能可达）。

## 8. 边界（不碰）
- 不新增几何算法（多边形/星形/矢量/修剪占位）；不实现 3d/mako 功能；不做可拆卸/模块化。
- 不改 core/命令/画布渲染；不改 activeTool 既有行为。
- 不引第三方 UI 库。
