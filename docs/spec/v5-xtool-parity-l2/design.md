# V5 · xtool 功能追平（二级菜单深度）— Design

> 依据 requirements.md。本质：**尽量复用已有 Command/Worker，少造新轮子**。本期选定项大多能落在现有能力的组合/扩展上。
> 守则不变：编辑经 Command 改 SceneState；重计算走 Worker（v4）；UI 在 React 组件（v2）。

## 0. 复用盘点（先看哪些已有、哪些要新增）
| 需求 | 复用现有 | 需新增 |
|------|---------|--------|
| R1 批量加工 | ArrangeCommand(duplicate) + v5 阵列 | 加工模式选择 UI + 批量产出逻辑 |
| R2 剪刀/节点对齐 | nodeOps + ReplaceGeometryCommand | nodeOps 加 cut/alignNodes 纯函数 |
| R3 文字变形/焊接 | TransformObjectsCommand（变形）、BooleanCommand union（焊接） | 文字变形 UI |
| R4 方形/环形阵列 | AddObjectsCommand / ArrangeCommand | ArrayCommand（或扩 Arrange）、测距工具 |
| R5 图像调节 | v4 worker client（renderer Worker）+ 主进程 VTracer `convertPixels` 重描摹 | worker 加 imageAdjust 任务（纯 RGBA 像素运算） |

## 1. R1 加工台/夹具模式
- 加工模式选择：React 弹窗 `<ProcessModeDialog/>`，列出：平面加工（启用）、批量加工（启用）、滚轴旋转/爪盘旋转/拆刀条（**置灰 + tooltip "需对应附件，暂未支持"**）。
- 模式是 UI/导出层概念，**不入 SceneState 根结构**（和 v3 材料一样作为"动作/导出配置来源"）；平面=现状 CAM；批量=对选中对象按阵列（R4）复制后整体生成加工。
- 旋转/拆刀条：仅占位，不生成路径，真机留 iot。

## 2. R2 节点编辑补齐
- `core/nodeOps.ts` 加纯函数：
  - `cutAtNode(geom, locator)`：在指定节点把一条 contour 切成两段（闭合→两条开放，或开放→两段）。
  - `alignNodes(geom, locators, mode)`：多节点对齐（left/center-x/right/top/center-y/bottom），改这些点坐标。
- 落库：算出新 Geometry2D → `ReplaceGeometryCommand([objId], new Map([[objId,newGeom]]), 'Node cut'/'Align nodes')`（沿用 v3 签名，可撤销）。
- NodeBar（v2 组件）加按钮：剪刀、节点对齐一排。

## 3. R3 文字变形/焊接
- 变形：文字已是普通对象（v3 保留 text 元数据）。基础变形（缩放/斜切）作用于 `transform` → 走 `TransformObjectsCommand`（已有）。斜切若超出现 Transform（只有 scale/rotation）字段，**本期仅做缩放+旋转变形，斜切(shear)留后**（不扩 Transform 结构，避免动地基）。
- 焊接：文字轮廓与另一对象并集 → `BooleanCommand(ids,'union')`（已有）。焊接后文字 text 元数据失效（变普通路径），符合预期。

## 4. R4 阵列 + 测距
- 复用 `AddObjectsCommand(objects[], label)`（已有，内部即基于 MutateCommand 的原子批量加、一步可撤销）：
  - 方形：入参 rows/cols/gapX/gapY → 对选中对象算出 rows×cols 份副本（各自 transform 偏移）→ 一次 `AddObjectsCommand`。
  - 环形：入参 count/radius/centerMode → 算出绕中心等角度的 count 份副本 → 一次 `AddObjectsCommand`。
  - 副本生成（算偏移/旋转后的 transform）是主线程纯逻辑，不需 Worker。**不要再引入额外 ArrayCommand 或裸 MutateCommand**——AddObjectsCommand 已满足原子性与可撤销。
- **测距**：纯 UI 工具态（React state），画布上点两点、显示距离 mm；**只读，不发 Command、不改 SceneState**。渲染两点连线/标注走 overlay 或 renderer 辅助层。

## 5. R5 图像调节（对齐 v4 现状）
> v4 已落地：Worker 通道 `src/worker/{protocol,computeWorker,workerClient}`（现有 boolean/offset/cam 任务 + fallback）；描摹已换为**主进程 VTracer**（`cavoNative.traceBitmap`，bitmap.ts 优先走它、imagetracerjs 为 fallback）。R5 在此之上加：
- **像素运算走 renderer 的 Worker**（复用 v4 workerClient，不是主进程）：`protocol.ts` 加任务 `{ type:'imageAdjust', payload:{ rgba: Uint8Array; width; height; ops:{invert?,grayscale?,brightness?,contrast?} } } → 调整后 rgba`。
  - 像素运算是**纯数组运算**（对 RGBA 字节逐像素算），**不依赖浏览器 API / 不依赖 OffscreenCanvas**，Worker 内直接算，天然满足下沉判据。
  - 主线程负责把位图解码成 RGBA（主线程有 canvas）→ 传 Worker 调整 → 拿回调整后 RGBA。
  - **大块 rgba 用 Transferable 传**（ArrayBuffer），避免拷贝。
  - fallback：Worker 不可用时主线程同步算（v4 client 已有 degraded 机制，imageAdjust 同样支持）。
- 调节结果是对**位图资产**的处理：更新资产的"已调整像素"。**重描摹复用现有 traceBitmap 管线**（调整后 RGBA 编码回 PNG → 现有 bitmap loader → native 走 VTracer `convertBuffer`、无 native 回退 imagetracerjs）。
  - 【架构裁决 2026-10-28】原 design 写"走主进程 `convertPixels`"，code 改为复用 traceBitmap 管线——效果等价、零新 IPC、零改 main/preload 契约，风险更小；多一次 PNG 编码在非实时调节场景可忽略。**采纳此做法**，不加 convertPixels 桥。
- 原图保留以便重置（资产层记"调整参数"，非 SceneState 根结构）。
- 【架构裁决 2026-10-28】图像调节面向**位图资产列表**操作，而非"选中画布对象"——因 SceneObject 无 assetId 回指，为守"不扩 SceneState 根结构"红线。代价：不如"选中图→右侧调"直观，属体验降级但可接受。**"对象↔资产双向关联"留作后续架构专项**（做素材库/图像工作流时评估给 SceneObject 加 assetId 或建关联表）。

## 6. 代码组织（防巨型）
- 新 UI：`<ProcessModeDialog/>`、`<ArrayDialog/>`、`<ImageAdjustPanel/>`、NodeBar 扩按钮、测距工具态——各自成组件/hook。
- 新 core：nodeOps 加 cut/alignNodes。阵列复用 AddObjectsCommand（不新增命令类）；副本生成逻辑放一个纯函数（如 `arrayUtils.ts`），别堆进 commands.ts。
- worker 加 imageAdjust handler。
- 均不碰既有算法/撤销语义。

## 7. 测试策略
- nodeOps：cutAtNode / alignNodes 纯函数各出正确 Geometry2D + ReplaceGeometryCommand 往返。
- 阵列：方形 rows×cols 份、环形 count 份、副本 transform 正确、一步撤销还原。
- 文字：变形走 Transform、焊接走 union 结果正确。
- 图像调节：invert/grayscale/brightness/contrast 像素运算正确；走 Worker（单测 fallback 本地算）。
- 批量加工：产出 N 份加工 pass。

## 8. 边界（不碰）
- 不做素材库/案例库/生成器/nesting/多画布/抠图蒙版 AI/旋转附件真机。
- 不扩 SceneState 根结构、不扩 Transform（斜切留后）、不改撤销语义。
- 重计算走 Worker，不回主线程阻塞。
