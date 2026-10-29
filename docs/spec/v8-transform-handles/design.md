# V8 · 选中框拖拽缩放 — Design

> 依据 requirements.md。本质：在 useCanvasInteraction 加一条"命中手柄→拖动改 scale 预览→松手提交"的路径，与现有"命中对象→拖动平移"同构。不碰 core。

## 1. renderer 加只读手柄命中（pixiRenderer）
- 现有 `hitTest(point)` 只测对象。新增 `hitTestHandle(point): HandleHit | null`，返回命中的角（`'tl'|'tr'|'bl'|'br'`）+ 对象 id。
- 手柄屏幕恒定像素（现 `handleSize = 4/zoom`）→ 命中半径按 zoom 换算（世界坐标下 `pad / zoom`）。
- 只读方法，不改渲染逻辑；手柄已在 `drawSelection` 画，这里只加"点是否落在某角命中区"。

## 2. useCanvasInteraction 加缩放路径
- `onPointerDown`：在"命中对象"判断**之前**先 `hitTestHandle`——命中手柄且当前单选 → 进入 `resize` 态，记：对象 id、拖的角、原 transform、对角锚点世界坐标。
- `onPointerMove`（resize 态）：
  - 由当前指针世界坐标 + 对角锚点算新包围盒 → 反推 `scaleX/scaleY`（相对原始几何包围盒）。
  - Shift → 取 x/y 缩放比例一致（等比）。
  - 下限保护：scale 不小于某 ε。
  - 预览走 `renderer.setScene(preview)`（同拖动平移，改选中对象 transform 的 scaleX/scaleY + 必要时 x/y 以保持对角锚定）。
- `onPointerUp`（resize 态）：提交 `new TransformObjectsCommand([id], { scaleX, scaleY, x, y })`（现有命令，整体替换 transform 字段，可撤销）；无变化则 `setScene(store.scene)` 还原。
- resize 态与 drag(平移)/pan/node/measure 互斥：resize 优先级在"命中对象平移"之前、在 node/measure 之后（跟现有 early-return 顺序融洽）。

## 3. 锚定数学（对角缩放）
- 拖 `br` 角：锚点 = 对象当前包围盒 `tl`（世界）。新宽 = |指针.x − 锚.x|，新高 = |指针.y − 锚.y|。
- scaleX' = 原scaleX × (新宽 / 当前世界宽)，scaleY 同理。
- 因缩放改变包围盒，需同步调 transform.x/y 让锚点角不动（锚点世界坐标在缩放前后保持）。
- 四个角对称处理（锚点取对角）。

## 4. 代码组织（防巨石）
- 缩放数学抽纯函数 `lib/resizeMath.ts`（入：角/锚点/指针/原transform/原bounds/shift → 出：新 {scaleX,scaleY,x,y}），**可单测**，不堆进 hook。
- useCanvasInteraction 只加 resize 分支，调纯函数；hook 不膨胀。
- renderer 只加 `hitTestHandle` 只读方法。

## 5. 测试
- resizeMath：拖各角、Shift 等比、下限保护、对角锚定（锚点坐标缩放前后不变）各一条。
- E2E（最小）：选中一对象→拖右下角→尺寸变化（可经 __cavoTest 或对象 bounds 断言）→撤销还原。

## 6. 边界（不碰）
- 不改 core/命令签名/画布核心渲染；不扩 Transform；不做旋转/多选缩放/边中点。
- 位图对象显示不在本期。
