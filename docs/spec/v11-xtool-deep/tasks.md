# V11 · xTool 深度对齐 — Tasks

> 依据 `requirements.md` + `design.md`。整份一个事务（准则七）；分阶段只表达依赖顺序，不设阶段门禁。
> 每个任务完成即满足对应需求的“验收标准”；未确认项（requirements §7）不实施。
> 不改 v3/v5 文档；v5 已落地（requirements §0.2）。

## 阶段 0：开工前裁决（阻塞对应任务）
- [x] 0.1 D1 速度显示单位 → 阻塞 2.1（2026-11-02 用户裁决：按推荐，显示 mm/s、存储 mm/min）
- [x] 0.2 D2 位图导入默认行为 → 阻塞 5.6（2026-11-02 用户裁决：按推荐，保留位图、描摹显式）
- [x] 0.3 D3 雕刻密度字段复用 → 阻塞 3.3（2026-11-02 用户裁决：按推荐，复用 rasterLineInterval）
- [ ] 0.4 D4 二维码依赖选型（准则八）→ 阻塞 6.4
- [x] 0.5 D5 越界判定基准 → 阻塞 1.3（2026-11-02 用户裁决：按推荐，以画布为准）
- [ ] 0.6 R23 多画布是否立项（单独架构裁决，不阻塞其余任务）

## 阶段 1：P0 加工安全链
### 1A CAM 防御（`src/core/cam.ts`，单人串行）
- [x] 1.1 R2：功率 clamp 函数（UI 与 CAM 共用一处定义）；`buildPass` 入口 clamp；单测“power 150 → 所有 S ≤ S_MAX”。
- [x] 1.2 R2：`LaserPanel.build()` 功率上限 100；单测/E2E“输入 150 回显 100”。
- [x] 1.3 C2：`orderUnits`（非切割在前、切割内按包含关系内先外后）接入 `generateLaserJobFromUnits`；单测三层嵌套 + 插入顺序打乱。

### 1B 预检核（`src/core/preflight.ts` 新文件，可与 1A 并行）
- [x] 1.4 R1：`isOutputObject`、`preflight()` 分组（key = mode|power|speed|repeat）+ `implicit-params`。
- [x] 1.5 C1：`out-of-bounds`（依 0.5）；`power-clamped`（依 1.1 的 clamp 函数）。
- [x] 1.6 单测：无 laser 对象报警、全显式无报警、同参数同组、越界三种情形、隐藏图层不计入。

### 1C 单位换算（`src/renderer/src/lib/units.ts`，可与 1A/1B 并行）
- [x] 2.1 R3：`speedToDisplay`/`speedFromDisplay`；`LaserPanel` 速度字段与 i18n 改 mm/s；单测“输入 16 → 存 960”；E2E“导出含 F960”。

### 1D 预检 UI（依 1.4–1.6、2.1）
- [x] 2.2 R1：`ParamOverview` 挂 `EmptyInspector` 顶部；点行选中组内对象。
- [x] 2.3 R1：`PreflightConfirm` 导出闸门接入 `useProjectIO.exportGcode`；E2E“有未设参对象 → 确认框 → 取消不落盘”。

## 阶段 2：P1 工作流
### 2A CAM 续（`cam.ts` 与 1A 同一人，依 1A 完成）
- [x] 3.1 R4：`SceneObject.output?` + `SetObjectOutputCommand`；`extractCamUnits` 改用 `isOutputObject`；渲染降 alpha；参数面板“执行”开关；单测 + 往返。
- [x] 3.2 R4：`preflight` 不计 `output === false`（单测）。
- [x] 3.3 R10：填充行距读 `rasterLineInterval`（依 0.3），缺省行为不变；`LaserPanel` 填充分支显示“雕刻密度（行距 mm）”；单测行距减半→行数约翻倍。

### 2B 工程上下文区（右侧面板，单人串行）
- [x] 4.1 R5：`CanvasState.material?` + `SetCanvasMaterialCommand`（合并对 implicit 对象的填参，一步撤销）。
- [x] 4.2 R5：`JobContextBar`（模式/材料/厚度）常驻右侧顶部；删除 `App.tsx` `materialChoice` 与 `ui-types.ts` `MaterialChoice`、`LaserPanel` 内材料下拉；保存再开保留。
- [x] 4.3 R14：`JobActions`（预览/加工）常驻右侧底部 + 设备状态“未连接”；未连接“加工”= 导出（走 2.3 闸门）；`Titlebar` 删预览/导出。

### 2C 画布上下文（单人串行）
- [x] 4.4 R7：`ContextToolbar`（配置表驱动）；X/Y/W/H/锁/角度走 `TransformObjectsCommand`；排列/对齐复用 `ArrangeCommand`。
- [x] 4.5 R7：`mirrorGeometry` + 翻转（`ReplaceGeometryCommand`）；单测两次翻转还原。
- [x] 4.6 R7：文字分支（字号/行距/字体/焊接/变形/偏移入口，续接 v5 R3）；位图分支（R9 入口，未实现项置灰）。
- [x] 4.7 R7：`SelectionInspector` 删去已迁出的变换字段。
- [x] 4.8 R8：NodeBar 节点 X/Y 输入（`moveNode` → `ReplaceGeometryCommand`）；“退出”→“完成编辑”；单测。

### 2D 抽屉与应用中心
- [x] 5.1 R11：`ui/Drawer` 通用抽屉组件。
- [x] 5.2 R11：`appRegistry.ts` + `AppCenter`；Toolrail 加 `apps` 一级入口；阵列/测距迁入，`SelectionInspector` 删对应按钮；未实现项置灰；悬停说明卡；最近使用（`preference.ts`）。
- [x] 5.3 R6：`core/materialTest.ts` + `MaterialTestDialog`；参数区按钮与应用中心卡片同入口；标签对象 `output:false`（依 3.1）、速度标签 mm/s（依 2.1）；单测份数/参数/一步撤销。

### 2E 位图对象与图像调节（依 4.6、5.1、0.2；L）
- [x] 5.4 R9a：`SceneView.assets?`；`PixiRenderer` 绘制源位图 Texture（hash 缓存）。
- [x] 5.5 R9b/R9c：`SceneObject.imageAdjust?` + `SetImageAdjustCommand`；`ImageAdjustPanel` 改为 Drawer 面板绑定选中对象；拖动节流走 Worker 实时更新 Texture，松手一次提交。
- [x] 5.6 D2 落地：导入分支（保留位图 / 维持描摹）+ “描摹”显式动作；同步更新受影响 E2E。
- [x] 5.7 R9d：`applyImageAdjust` 增清晰度/饱和度/色温/色调/不透明度；逐项单测。
- [x] 5.8 R9e：`extractCamUnitsWithRaster` 应用对象调节参数；单测反色后灰度取反。
- [x] 5.9 R9f：`ditherJarvis` + `LaserAttr.ditherMode`；参数区“图像模式”；单测二值输出。

### 2F 外壳（单人串行）
- [x] 6.1 C3（关窗原生三选框无法在 E2E 驱动，E2E 下跳过；回首页/打开工程的三选框已 E2E 覆盖）：`currentPath` + 直写保存 + 另存为；`SceneStore.isDirty()`；标题脏标记；main 关窗三选框；E2E 三种选择。
- [x] 6.2 R12：main `recent.json` IPC + preload；`HomeView`；视图切换放外壳组件（不加进 `App.tsx`）；返回首页走 6.1 脏检查；E2E 重启后最近列表保留。

### 2G 图形工具（独立）
- [x] 6.3 R13：`core/shapes.ts`（线条/多边形/星形）+ 单测；`Tool` 类型与 `groupKeyForTool` 同步；线条拖拽工具态；去掉三项 `disabled`。

## 阶段 3：P2
- [ ] 7.1 R15 标尺 + 选区投影（render）。
- [ ] 7.2 R16 旋转手柄 + 边中点手柄（render + ui，续接 v8 R3）。
- [ ] 7.3 R17 画布内联文字编辑（含中文输入法组合输入 E2E）。
- [ ] 6.4 R18 二维码生成器（依 0.4、5.2）。
- [ ] 7.4 R19 加工模式卡片化 + 入口迁到 `JobContextBar`（依 4.2）。
- [ ] 7.5 R20 Tooltip 扩展 + 十个参数说明（中英）。
- [ ] 7.6 R21 右侧面板折叠（依 4.3，避免与底部按钮布局冲突）。
- [ ] 7.7 R22 素材库本地容器（依 5.1、6.3）。
- [ ] 7.8 R23 多画布：仅在 0.6 裁决通过后另起 design，本 spec 不实施。

## 阶段 4：收口
- [x] 8.1 i18n：新增文案 en + zh 齐全，无裸文案。
- [ ] 8.2（部分：commands.ts 未增长；App.tsx 570→637，已外提 lifecycle/模态层，余下为接线）无巨石：`commands.ts` 若超出单一职责按命令族拆分；`App.tsx` 不增长（新逻辑进 hook/组件）。
- [x] 8.3 `npm test` 全绿；`npm run e2e` 全绿（含本期新增 E2E）。
- [x] 8.4 `npm run build` 通过；v2 `.cavo` 打开回归。

---

## 建议实施顺序

### 依赖图（→ 表示“必须先完成”）
```
0.1 D1 ──→ 2.1 R3 ─────────────┐
0.5 D5 ──→ 1.5 C1              │
1.1 R2 ──→ 1.5 C1(power-clamped)
1.4–1.6 R1核 ──────────────────┼─→ 2.2/2.3 R1 UI ─→ 4.3 R14
1.1 → 1.3 (cam.ts 串行) ─→ 3.1 R4 ─→ 3.3 R10
                              3.1 R4 ─→ 3.2、5.3 R6
4.1 → 4.2 R5 ─→ 4.3 R14 ─→ 7.4 R19、7.6 R21
4.4 → 4.5 → 4.6 R7 ─→ 5.4–5.9 R9 ←─ 5.1 Drawer ←─ 0.2 D2
5.1 → 5.2 R11 ─→ 5.3 R6、6.4 R18、7.7 R22
6.1 C3 ─→ 6.2 R12
```

### 并行车道（同一车道内串行，车道之间可并行）
| 车道 | 内容 | 独占文件（避免冲突的原因） |
|---|---|---|
| L1 CAM | 1.1 → 1.3 → 3.1 → 3.3 | `src/core/cam.ts`、`src/core/types.ts`（LaserAttr/SceneObject） |
| L2 预检 | 1.4 → 1.6 → 2.2 → 2.3 | `src/core/preflight.ts`、`ParamOverview`、`useProjectIO.ts` |
| L3 单位 | 2.1 | `lib/units.ts`、i18n `laser.speed` |
| L4 右侧上下文 | 4.1 → 4.2 → 4.3 | `App.tsx`（删 materialChoice）、`Inspector`、`Titlebar.tsx` |
| L5 画布上下文 | 4.4 → 4.8 | `ContextToolbar`、`SelectionInspector.tsx`、`NodeBar.tsx` |
| L6 抽屉/应用 | 5.1 → 5.2 → 5.3 | `ui/Drawer`、`appRegistry.ts`、`toolbarConfig.ts` |
| L7 外壳 | 6.1 → 6.2 | `src/main/index.ts`、`src/preload/index.ts`、`store.ts` |
| L8 图形 | 6.3 | `core/shapes.ts`、`useCanvasInteraction.ts` |

**跨车道共享文件（需按顺序合入，不同时改）**
- `LaserPanel.tsx`：1.2（L1）→ 2.1（L3）→ 4.2（L4 删材料下拉）→ 3.3（L1 雕刻密度）→ 5.9（图像模式）。
- `SelectionInspector.tsx`：3.1（执行开关）→ 4.7（删变换字段）→ 5.2（删阵列/测距按钮）。
- `toolbarConfig.ts`：5.2（apps 入口）与 6.3（去 disabled）改不同条目，可并行，但合入时需 rebase。
- `src/core/types.ts`：L1（`output`、`ditherMode`）、L4（`CanvasState.material`）、5.5（`imageAdjust`）各加独立可选字段，冲突面小，仍按 L1 → L4 → 5.5 顺序合入。

### 推荐批次
1. **第一批（P0，可并行 3 路）**：L1（1.1–1.3）‖ L2 核（1.4–1.6）‖ L3（2.1）；随后 2.2–2.3。此批完成后，“导出”路径即具备参数有界、单位一致、越界与未设参告警、先雕后切。
2. **第二批（P1，可并行 4 路）**：L1 续（3.1–3.3）‖ L4（4.1–4.3）‖ L5（4.4–4.8）‖ L7（6.1–6.2）；L6（5.1–5.2）与 L8（6.3）可插空并行。
3. **第三批（P1 重项）**：5.3 R6（依 3.1、2.1、5.2）；2E R9（依 4.6、5.1、D2，L 级，单人负责）。
4. **第四批（P2）**：7.1–7.7、6.4，按团队空闲穿插；R23 仅在裁决通过后另起。

### 模型与成本建议
- P0 与 R9（CAM、像素运算、渲染 Texture）用强推理模型；纯 UI 搬迁类（R7 删字段、R11 入口迁移、R14、R19–R21）可用更经济的模型。
- 估算：P0 ≈ 4–6 人日；P1 ≈ 18–25 人日（其中 R9 ≈ 6–8）；P2 ≈ 10–14 人日（不含 R23）。
