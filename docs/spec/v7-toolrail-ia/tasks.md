# V7 · 工具栏信息架构重构 — Tasks

> 依据 requirements.md + design.md。纯 UI 层 + 配置重组，不碰 core/命令/画布渲染。整包一个事务。

## 阶段 1：配置表
- [ ] 1.1 `lib/toolbarConfig.ts`：ToolGroup/ToolItem 类型 + 配置数据。
  - 一级：select / shape / image / text / 3d(占位) / mako(占位)。
  - shape 二级：线条L(占位)/矩形R/圆C/多边形(占位)/星形(占位)/矢量P(占位)/修剪⌘T(占位)。
  - image 二级：导入图片/描摹(或并入)/图像调节。text：创建文字。
  - 底部独立：加工Process / 适应视图Fit（不进大类）。
  - 占位项 disabled；3d/mako placeholder=true。

## 阶段 2：浮层基座（复用 v6，防两套）
- [ ] 2.1 抽公共 `components/ui/FloatingMenu.tsx`：定位(锚点+边界翻转)、键盘(方向跳 disabled/Enter/Esc/focus 陷阱)、token 样式、可滚动(限高 overflow-y)。
- [ ] 2.2 v6 `ContextMenu` 改为基于 FloatingMenu（行为不变，回归 v6 用例）。
- [ ] 2.3 `ToolFlyout` 基于 FloatingMenu：右侧锚定、items 从上到下、快捷键标注、activeKey 勾选、disabled 降态。

## 阶段 3：Toolrail 重构 + 接线
- [ ] 3.1 Toolrail 渲染一级图标（配置驱动）+ 底部 Process/Fit 独立按钮；当前大类高亮。
- [ ] 3.2 点一级：无 items→onTool('select')；有 items→开 ToolFlyout（锚右侧）；placeholder→toast "即将推出"不开浮层。
- [ ] 3.3 onSelect：kind=tool→onTool(key)；kind=action→对应回调(onImport/onImageAdjust/onProcessMode/onFit/文字入口)。回调复用 App 现有 props，不改回调本身。
- [ ] 3.4 i18n：新文案（大类名/二级项/toolbar.comingSoon）补 en+zh，无裸英文。

## 阶段 4：收口
- [ ] 4.1 单测：toolbarConfig 结构/占位；ToolFlyout 选 tool/action/disabled/Esc（mock）；FloatingMenu 共用后 v6 ContextMenu 行为不变。
- [ ] 4.2 E2E：工具栏锚点（rail-import 等）功能可达不回归；若 testid 位置变则同步更新用例。
- [ ] 4.3 `npm test` 全绿 + `npm run e2e` 全绿 + `npm run build` 过。
- [ ] 4.4 无巨型文件；未碰 core/命令/画布渲染；activeTool 既有行为不变。

**产出**：一级大类(图形/图片/文字/3D占位/mako占位 + 选择 + 底部加工/适应视图)→右侧弹二级浮层(从上到下可滚动、快捷键、勾选当前)；复用现有功能、不新增命令；v6/v7 共用 FloatingMenu；单测/E2E/build 全绿（验收 1–5）。

## 不在本 spec
3D/mako 实际功能；可拆卸/模块化；补全几何工具（多边形/星形/矢量/修剪实现）；第三方 UI 库；core/命令/画布改动。
