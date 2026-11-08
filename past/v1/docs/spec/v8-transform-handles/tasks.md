# V8 · 选中框拖拽缩放 — Tasks

> 依据 requirements.md + design.md。纯交互层，接现有 TransformObjectsCommand，不碰 core。整包一个事务。

## 阶段 1：缩放数学（纯函数，先可测）
- [ ] 1.1 `lib/resizeMath.ts`：入(角 tl/tr/bl/br、对角锚点、指针世界坐标、原 transform、原 bounds、shift) → 出 {scaleX,scaleY,x,y}；对角锚定 + Shift 等比 + 下限保护。
- [ ] 1.2 单测：各角、等比、下限、锚点缩放前后不变。

## 阶段 2：renderer 手柄命中（只读）
- [ ] 2.1 pixiRenderer 加 `hitTestHandle(point): {id, corner}|null`，命中半径按 zoom 换算；不改渲染逻辑。

## 阶段 3：交互接线
- [ ] 3.1 useCanvasInteraction：onPointerDown 先 hitTestHandle（仅单选）→ 进 resize 态（记 id/角/原 transform/锚点）。
- [ ] 3.2 onPointerMove(resize)：调 resizeMath → `renderer.setScene(preview)` 实时预览；Shift 等比。
- [ ] 3.3 onPointerUp(resize)：提交 `TransformObjectsCommand([id],{scaleX,scaleY,x,y})`；无变化则 setScene 还原。
- [ ] 3.4 优先级：resize 与 drag/pan/node/measure 互斥，顺序融洽（node/measure 之后、命中对象平移之前）。

## 阶段 4：收口
- [ ] 4.1 E2E：选中→拖右下角→尺寸变化→撤销还原。
- [ ] 4.2 `npm test` 全绿 + `npm run e2e` 全绿 + build 过；现有交互不回归。
- [ ] 4.3 无巨石；未改 core/命令签名/画布核心渲染/activeTool。

**产出**：单选对象拖四角手柄实时缩放、对角锚定、Shift 等比、下限保护，松手生成可撤销 TransformObjectsCommand；现有交互不回归；单测/e2e/build 全绿（验收 1–4）。

## 不在本 spec
旋转手柄、多选缩放、边中点单向拉伸；位图对象画布显示（另一专项）；core/命令/Transform 结构改动。
