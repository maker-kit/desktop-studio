# V5 · xtool 功能追平（二级菜单深度）— Tasks

> 依据 requirements.md + design.md。尽量复用已有 Command/Worker。整包一个事务。
> 前置：v2 React / v3 四件 / v4 Worker 已落地。

## 阶段 1：R2 节点编辑补齐（纯 core，低风险先做）
- [ ] 1.1 `core/nodeOps.ts`：加 `cutAtNode(geom, locator)`（节点处切断）、`alignNodes(geom, locators, mode)`（多节点对齐）。
- [ ] 1.2 落库走 `ReplaceGeometryCommand([id], Map, label)`（可撤销）。
- [ ] 1.3 NodeBar 组件加「剪刀」「节点对齐（左/中/右/顶/中/底）」按钮。
- [ ] 1.4 单测：cut/alignNodes 出正确几何 + apply/invert 往返。

## 阶段 2：R4 阵列 + 测距
- [ ] 2.1 阵列：纯函数算副本（方形 rows×cols/gap、环形 count/radius 的偏移/旋转 transform）→ 复用 `AddObjectsCommand` 一次原子加入（不新增命令类）。
- [ ] 2.2 `<ArrayDialog/>`：方形/环形参数输入 → 发命令，可撤销。
- [ ] 2.3 测距：UI 工具态（React state），点两点显示 mm，只读不改 SceneState，overlay/renderer 辅助层画线。
- [ ] 2.4 单测：方形/环形副本数与 transform 正确、一步撤销还原。

## 阶段 3：R3 文字变形/焊接
- [ ] 3.1 变形：文字对象缩放/旋转走 `TransformObjectsCommand`（斜切留后，不扩 Transform）。
- [ ] 3.2 焊接：文字与对象并集走 `BooleanCommand(ids,'union')`；焊接后 text 元数据失效（变普通路径）。
- [ ] 3.3 字重：仅当系统有对应字重字体文件时提供选择，不做伪粗。
- [ ] 3.4 单测：变形走 Transform、焊接 union 结果正确。

## 阶段 4：R1 加工台/夹具模式
- [ ] 4.1 `<ProcessModeDialog/>`：平面（启用）、批量（启用）、旋转/爪盘/拆刀条（置灰+tooltip）。
- [ ] 4.2 批量加工：选中对象按阵列（复用阶段 2）复制 → 整体生成加工 pass。
- [ ] 4.3 模式作为 UI/导出配置，不入 SceneState 根结构。
- [ ] 4.4 单测：批量产出 N 份加工 pass。

## 阶段 5：R5 图像调节（走 Worker）
- [ ] 5.1 `worker/protocol.ts` 加 `imageAdjust` 任务；Worker 内像素运算（invert/grayscale/brightness/contrast）。
- [ ] 5.2 `<ImageAdjustPanel/>`：四个调节 + 应用（await Worker）；原图保留可重置。
- [ ] 5.3 调整后触发重描摹预览（若已描摹）。
- [ ] 5.4 单测：四种调节像素运算正确（单测走 fallback 本地算）。

## 阶段 6：收口（R6）
- [ ] 6.1 i18n：新文案（加工模式/节点工具/阵列/文字变形/图像调节）补 en+zh，无裸英文。
- [ ] 6.2 无巨型文件/函数/class（commands.ts 若变大按命令族拆）。
- [ ] 6.3 `npm test` 全绿；`npm run e2e` 9/9。
- [ ] 6.4 `npm run build` 过；v2/v3/v4 能力不回归。

**产出**：加工模式（平面/批量，旋转置灰）、节点剪刀+对齐、文字变形+焊接、方形/环形阵列+测距、图像基础调节（走 Worker），全部可撤销、无巨型残留、单测/E2E 全绿（验收 1–6）。

## 不在本 spec（明确留后）
素材库（#7）、案例库（#8）、应用中心生成器（#16，20+参数化/15+场景化/条码/手机壳徽章对位）、智能排料 nesting、多画布（#2）、抠图/蒙版/裁剪/AI 编辑、色温色调、斜切变形、旋转附件真机路径 / 设备（iot）。
