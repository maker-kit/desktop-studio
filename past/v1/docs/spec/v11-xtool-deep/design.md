# V11 · xTool 深度对齐 — Design

> 依据 `requirements.md`。只写落点与接缝，不写实现代码。
> 守则：SceneState 单一事实源；所有编辑经 Command（复用 `MutateCommand` 形态，不新开撤销机制）；几何统一 `Geometry2D`；CAM 是纯函数；重计算走 v4 Worker；不换 PixiJS 渲染栈、不整体重构。
> 数据模型扩展一律为**可选字段**，缺省值 = 现状行为，`.cavo` 维持 `FORMAT_VERSION = 2`（R23 多画布除外，需升版）。

## 0. 本期核心

一句话：**让“设计 → 加工”的出口可信**。P0 全部落在同一条链上：参数可见（R1）、参数有界（R2/R3）、路径在界内（C1）、顺序不毁件（C2）。P1 是围绕这条链的效率与发现性；P2 是体验。

## 1. 数据模型增量（`src/core/types.ts`）

| 字段 | 位置 | 类型 / 缺省 | 服务需求 |
|---|---|---|---|
| `output` | `SceneObject` | `boolean?`，缺省视为 `true` | R4 |
| `imageAdjust` | `SceneObject` | `ImageAdjustOps?`（扩展后），缺省 = 无调节 | R9 |
| `ditherMode` | `LaserAttr` | `'grayscale' \| 'jarvis'`?，缺省 `'grayscale'` | R9f |
| `rasterLineInterval` | `LaserAttr`（已有） | 注释改为“填充/图像雕刻共用行距 mm”（D3） | R10 |
| `material` | `CanvasState` | `{ id: string; thickness?: number }?`，缺省 = 未知材料 | R5 |

- `ImageAdjustOps`（`src/core/imageOps.ts`）扩展：`sharpness`、`saturation`、`temperature`、`tint`、`opacity`（均 `number?`，缺省 0 / 100）。不另起类型（准则一）。
- 不扩 `SceneState` 根结构；`CanvasState.material` 是画布内字段。

## 2. P0

### 2.1 R1 + C1 预检（`src/core/preflight.ts`，新文件，纯函数）
```
preflight(project: ProjectState): PreflightReport
PreflightReport = { groups: PassGroup[]; issues: PreflightIssue[] }
PassGroup      = { key; mode; power; speed; repeat; objectIds; implicit: boolean }
PreflightIssue = { kind: 'implicit-params' | 'out-of-bounds' | 'power-clamped' | 'nothing-to-output';
                   objectIds; groupKey? }
```
- 分组键：`mode|power|speed|repeat`（S14 推断按工艺/参数分组，U5 补证后可调整，只改 key 函数）。
- `implicit`：对象与所在图层均无 `laser`（即走了 `DEFAULT_LASER`）。判定复用 `resolvedLaser` 的同一来源链，不复制逻辑。
- 越界（C1）：对象世界包围盒（`transformGeometry` + `geometryBounds`）与 `canvas` 矩形求包含关系（D5）。
- 跳过 `output === false` 与隐藏图层对象，口径与 `extractCamUnits` 一致——两处共用一个 `isOutputObject(project, object)` 判定函数，定义在 `preflight.ts` 并导出，`cam.ts` 引用它（依赖方向 cam → preflight，preflight 不引用 cam，无环）。
- UI：`components/ParamOverview.tsx`（新）挂在 `EmptyInspector` 顶部；点行 → `setSelection(group.objectIds)`。
- 导出闸门：`useProjectIO.exportGcode` 先调 `preflight`；有 issue → 复用 `ui/Dialog` 出确认框（新组件 `PreflightConfirm.tsx`），用户确认后继续。
- 预检在主线程同步执行（只做包围盒与属性判断，不生成路径），不进 Worker。

### 2.2 R2 功率上限（两层）
- UI：`LaserPanel.build()` 的 `power` 改为 `clamp(0, 100)`。
- CAM：`buildPass` 入口对 `laser.power` 做同一 clamp（防御 `.cavo` 外部数据）；被 clamp 时 preflight 报 `power-clamped`。clamp 函数一处定义，UI 与 CAM 共用（`src/core/laserLimits.ts` 或并入 `types.ts` 旁的工具，不新开目录）。

### 2.3 R3 速度显示单位（D1）
- 新增 `src/renderer/src/lib/units.ts`：`speedToDisplay(mmPerMin)`、`speedFromDisplay(value)`；只在 UI 边界换算。
- 改动点：`LaserPanel` 速度字段、`ParamOverview`、材料测试网格标签、i18n `laser.speed` →“速度 (mm/s)”。
- `core`、`cam`、`.cavo`、G-code 不变。

### 2.4 C2 加工顺序（`src/core/cam.ts`）
- 新纯函数 `orderUnits(units: CamUnit[]): CamUnit[]`，在 `generateLaserJobFromUnits` 生成 pass 前调用（主线程与 Worker 共用同一路径，`runCam` 不需改协议）：
  1. 按工艺分桶：非切割（engrave-line / engrave / raster / depth）在前，`cut` 在后；桶内保持原插入顺序（稳定排序）。
  2. `cut` 桶内按包含关系排序：包围盒被另一单元包含者先输出（包围盒包含作近似，单测覆盖嵌套三层）。
- 预览与导出均经 `generateLaserJobFromUnits`，顺序天然一致。

## 3. P1

### 3.1 R4 执行开关
- Command：`SetObjectOutputCommand(ids, output)`，内部用 `MutateCommand`（同 `TransformObjectsCommand` 写法），放 `commands.ts` 的对象属性命令族附近；若 `commands.ts` 超出单一职责，按命令族拆出 `commands/objectProps.ts`（准则三）。
- CAM：`extractCamUnits` 改用 `preflight.ts` 的 `isOutputObject`（§2.1）。
- 渲染：`PixiRenderer` 对 `output === false` 的对象降低 alpha（与选中态正交）。
- UI：`SelectionInspector` 参数区标题行加 `Switch`。

### 3.2 R5 材料工程级
- Command：`SetCanvasMaterialCommand({ id, thickness })`（`MutateCommand`）；随后对 implicit 对象/图层批量填参复用现有 `SetLaserAttrCommand` + `applyMaterial`——两个命令合成一次提交（`MutateCommand` 内完成，避免两步撤销）。
- 删除 `App.tsx` 中 `materialChoice` 状态及 `ui-types.ts` 的 `MaterialChoice`；`LaserPanel` 中材料下拉移除，改由右侧顶部常驻区 `components/JobContextBar.tsx`（新：模式 / 材料 / 厚度，R19 模式入口也落这里）。
- 厚度只存不算（U7）。

### 3.3 R6 材料测试网格
- 纯函数：`src/core/materialTest.ts` `buildMaterialTestGrid(params): SceneObject[]`（方块几何 + 每格 `laser`；标签对象 `output: false`）。复用 `arrayUtils.ts` 的偏移计算，不复制。
- 标签文字依赖字体 IO（`loaders/text.ts`，异步）；生成在 UI hook 中先 await 字体再一次性 `AddObjectsCommand`。字体不可用时只插方块并 toast 提示。
- UI：`components/MaterialTestDialog.tsx`；入口两个（参数区按钮、应用中心卡片）打开同一组件。

### 3.4 R7 对象上下文栏
- `components/ContextToolbar.tsx`（新）挂在 `Stage` 画布上方；数据：`selection` + 对象类型判定（`text` 元数据 → 文字；`sourceAssetId` → 位图；其余 → 路径；多选）。命令集用一张配置表描述（同 `toolbarConfig.ts` 纯数据口径），组件只渲染。
- W/H：基于 `renderer.objectWorldBounds`；提交时换算为 `scaleX/scaleY` 走 `TransformObjectsCommand`。
- 翻转：**镜像几何**而非负缩放——纯函数 `mirrorGeometry(geom, axis)`（`geometry.ts`）+ `ReplaceGeometryCommand`。理由：v8 手柄缩放有“下限保护（防负）”，负 scale 会让命中与手柄数学失效。
- `SelectionInspector` 删去 X/Y/缩放/旋转与 `action-grid` 中已迁出的按钮；保留名称、图层、参数面板。

### 3.5 R8 节点坐标
- `NodeBar` 左侧加两个 `CommitNumberInput`；提交调现有 `nodeOps.moveNode` → `ReplaceGeometryCommand`。世界↔局部坐标换算复用 `useNodeEdit` 已用的 `transformPoint`（`core/geometry.ts`）与 `inverseTransformPoint`（`renderer/src/lib/format.ts`）。

### 3.6 R9 位图对象与图像调节
- **渲染（R9a）**：`PixiRenderer.render` 输入增加 `assets` 只读访问（`src/render/types.ts` 的 `SceneView` 加 `assets?: ReadonlyMap<Id, AssetRecord>`，可选以免影响 `IRenderer` 其他实现）；对带 `sourceAssetId` 的对象创建 Texture（按 `asset.hash + adjustKey` 缓存），以对象几何包围盒为放置矩形。render 层不依赖 core 的命令，仍只读。
- **对象绑定（R9b）**：调节参数存 `SceneObject.imageAdjust`；Command `SetImageAdjustCommand(id, ops)`（`MutateCommand`）。`ImageAdjustPanel` 从模态 Dialog 改为左侧面板（复用 R11 抽屉组件），面向选中对象；资产列表选择器删除（关闭 v5 架构裁决中“对象↔资产关联留后”这一项——关联即现有 `sourceAssetId`）。
- **实时预览（R9c）**：拖动中：主线程节流（~60 ms）→ `runImageAdjust`（v4/v5 Worker 通道）→ 更新该对象 Texture；不写 SceneState。松手：一次 `SetImageAdjustCommand`。
- **像素运算（R9d）**：`applyImageAdjust` 扩展新参数，固定处理顺序写入注释；单测逐项。
- **CAM（R9e）**：`extractCamUnitsWithRaster` 解码后对 RGBA 应用 `object.imageAdjust` 再转灰度（同一函数，不分叉）。
- **抖动（R9f）**：`raster.ts` 增加 `ditherJarvis(gray, w, h): Uint8Array`（0/255 二值）；`rasterScan` 前按 `ditherMode` 选择。
- **D2（待裁决）**：若采纳“导入保留位图”：`loaders/bitmap.ts` 增加不描摹分支，产出以位图包围矩形为几何的对象 + `sourceAssetId`，默认 `laser.mode = 'raster'`；“描摹”作为上下文栏动作调用现有 `parseBitmap`。若不采纳：保持导入即描摹，R9a 仅对已描摹对象叠加显示源图。

### 3.7 R10 雕刻密度
- `buildPass` 中 `hatchGeometry` 的行距改读 `laser.rasterLineInterval`，缺省时保持 `depth ? 1.0 : 0.6`（行为不变）；`hatchGeometry` 内部 `Math.max(0.2, spacing)` 下限保留。
- UI：`LaserPanel` 填充雕刻分支显示该字段，标签“雕刻密度（行距 mm）”。

### 3.8 R11 应用中心
- `components/ui/Drawer.tsx`（新，通用左侧抽屉：标题、关闭、内容区）——R9 图像调节、R11 应用中心、R22 素材库共用，避免三套面板。
- `lib/appRegistry.ts`：`{ key, group: 'efficiency' | 'generator', label, desc, icon, action?, disabled? }[]`；`components/AppCenter.tsx` 渲染。
- “最近使用”存 `src/shell/preference.ts`，按现有 `saveLanguage`/`saveTheme` 模式新增读写函数。
- `toolbarConfig.ts` 加一级 `apps` 组（无 items，点击开抽屉）。

### 3.9 R12 首页与最近打开
- main：`src/main/index.ts` 增加 `cavo:recent-list` / `cavo:recent-add` / `cavo:recent-remove`，存 `userData/recent.json`；E2E 下沿用 `CAVO_E2E_USER_DATA` 隔离。preload 暴露同名方法。
- renderer：`components/HomeView.tsx`；`App.tsx` 顶层加 `view: 'home' | 'editor'` 状态。首页渲染不创建 PixiRenderer 画布（编辑器挂载时再初始化），避免首页占 GPU。
- `App.tsx` 已 570 行，本需求顺带把视图切换放到 `main.tsx` 层的外壳组件，**不**继续往 `App.tsx` 塞（准则三）。

### 3.10 R13 线条 / 多边形 / 星形
- `src/core/shapes.ts`（新）：`regularPolygon(sides, r)`、`star(points, rOuter, rInner)`、`line(a, b)` → `Geometry2D`。
- 线条需拖拽：`useCanvasInteraction` 增加 `line` 工具态（按下记起点、松开生成）；`Tool` 联合类型加 `'line' | 'polygon' | 'star'`，同步更新 `groupKeyForTool`（`toolbarConfig.ts` 注释已标明此耦合）。
- `toolbarConfig.ts` 去掉三项 `disabled`。

### 3.11 R14 主出口
- `components/JobActions.tsx`（新）挂右侧 Inspector 底部；设备状态读 v10 的 `IDeviceDispatch` 注入点（未接线时恒为“未连接”），不在 UI 里直接 new `StubDispatch`。
- `Titlebar` 删预览/导出按钮。“加工”→ 未连接 → `io.exportGcode()`（已含 R1 闸门）。

### 3.12 C3 保存闭环
- `useProjectIO` 记 `currentPath`；`window.cavoNative.saveFile` 增加可选 `path` 参数（有则直写不弹框）；新增“另存为”。
- 脏标记：`SceneStore` 增加 `savedVersion` 与 `isDirty()`（比较 undo 栈深度或版本号，放 store 内一处实现）。
- 关闭确认：main 监听 `close` → IPC 询问 renderer `isDirty` → 弹原生三选框。

## 4. P2（落点摘要）

| 需求 | 落点 |
|---|---|
| R15 标尺 | `PixiRenderer` 增加屏幕空间标尺层（随 view 变换重绘），选区投影来自 `objectWorldBounds` |
| R16 旋转手柄 | `PixiRenderer` 画手柄 + 命中；`useCanvasInteraction` 旋转拖拽 → `TransformObjectsCommand`；边中点手柄复用 `resizeMath.ts` |
| R17 内联文字 | DOM `contenteditable` 覆盖层定位到对象屏幕矩形（不进 Pixi），提交走现有文字再生成路径 |
| R18 条码 | `core/barcode.ts`：QR 矩阵 → 合并方块为闭合轮廓（复用 `booleanGeometry` union）；依赖按 D4 审批 |
| R19 加工模式卡片 | 只改 `ProcessModeDialog` 呈现；入口迁到 `JobContextBar` |
| R20 说明气泡 | 扩展 `ui/Tooltip`：`title`、`shortcut`、`body`、`image?`；参数说明进 i18n `help.*` |
| R21 面板折叠 | `Inspector` 外层加折叠态，状态存 `preference.ts`；折叠后调用 `renderer.fit` |
| R22 素材库 | 复用 `ui/Drawer`；内置 Shape 素材为 `core/shapes.ts` 生成的几何表（无外部文件） |
| R23 多画布 | **只给接缝草案**：`ProjectState.canvases: { id; name; scene: SceneState }[]` + `activeCanvasId`；撤销栈归属、CAM 作用域、`.cavo` v3 迁移三件事需架构裁决后另起 design |

## 5. 测试策略
- 纯函数（`preflight`、`orderUnits`、clamp、`materialTest`、`shapes`、`mirrorGeometry`、`applyImageAdjust` 新项、`ditherJarvis`、单位换算）：Vitest 单测，每个函数至少覆盖正常/边界/缺省三类。
- Command（执行开关、材料、图像调节、节点坐标）：apply → invert 往返还原。
- E2E（Playwright，沿用 `e2e/helpers.ts`）：①有未设参对象时导出出现确认框、取消不落盘；②功率输入 150 回显 100；③速度输入 16 后导出 G-code 含 `F960`；④首页最近打开重启后保留；⑤⌘S 第二次不弹框、未保存关窗出现三选框。
- 回归：现有单测 + E2E 全绿；v2 `.cavo` 打开无报错。

## 6. 边界
- 不碰：渲染栈、Worker 协议形态（只增任务参数）、撤销机制、v10 上游接缝契约。
- 不做：§6 范围外各项、§7 未确认项涉及的交互。
