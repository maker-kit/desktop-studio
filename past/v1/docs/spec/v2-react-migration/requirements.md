# V2 · React 迁移 — Requirements

> 范围：把 maker-desktop 的渲染层 UI 从"手写原生 DOM（单文件 `ui.ts` 1312 行上帝类）"迁移到 **React + electron-vite**。
> 定位：这是 **V2 功能追平（v2-xtool-parity）的前置基建**。先迁移、后做 V2 的 UI 任务，避免拿旧方式把 ui.ts 继续堆大再推倒重来。
> 口径：**行为等价迁移**——先把现有功能一比一搬到 React 且不回归，不在本期加新功能、不改 core、不改画布渲染、不动计算放哪。

## 0. 为什么做（本质）
现状 UI 全在一个 `App` 类里：大 HTML 字符串 + 事件委托 + 手动 `refresh()` 同步。功能一多，"状态→视图"手动同步易漏易错，面板复用无从谈起。V2 要加大量面板（加工 tab/材料/节点/文字，后续素材库/生成器），不先上组件化会失控。选 React：生态最全（对标 xtool 大而全终局，复杂富控件现成）；代价是守住"画布不进 React 渲染"一条纪律。

## 1. 技术选型（已定，架构决策）
- **React 18+ + react-dom**，**electron-vite** 构建（对齐 kit 内 mako-desktop 的 electron-vite 实践，但 UI 结构按本项目画布编辑器形态自定，不照抄）。
- **保留不动**：`src/core/*`（SceneState/Command/CAM/几何/材料/节点算法）、`src/render/pixiRenderer`（PixiJS 画布）、`src/shell/i18n`、`src/shell/theme`、`src/shell/preference`、`src/shell/nativeMenu`、`src/styles.css`（迁为 CSS 变量/模块，颜色体系不变）。
- **只重写**：`src/shell/ui.ts`（上帝类）→ 拆成 React 组件树 + 状态桥。

## 2. 功能需求

### R1 构建与骨架
- 接 electron-vite + @vitejs/plugin-react，main/preload/renderer 三段式；renderer 入口挂 React 根。
- 现有 npm scripts（dev/build/test/e2e）等价可用；CSP、Electron 安全基线（contextIsolation 等）不降级。

### R2 画布与 React 的隔离（核心纪律，硬约束）
- PixiJS 画布**完全脱离 React 渲染循环**：画布容器用 `ref` 承载，`PixiRenderer` 在 `useEffect`（挂载时 init、卸载时 destroy）里管理，**任何 state 变化都不得触发画布容器重渲染/重建**。
- 画布与 UI 的通信只走：UI→core（发 Command / 调 renderer 方法）、core→UI（订阅 store 变化更新面板）。画布不读 React state、React 不 diff 画布内容。

### R3 状态桥（SceneStore ↔ React）
- 现有 `SceneStore`（store.subscribe）是事实源，**不被 React 取代**。React 侧用一个订阅 hook（`useSyncExternalStore` 类）把 store 变化接进组件，面板声明式读 SceneState/选中态。
- UI 本地态（当前工具、拖拽中、节点编辑模式、弹窗开合）用 React state；**领域态仍只在 SceneState，经 Command 改**（架构主轴不变）。

### R4 组件化迁移（行为等价）
把现有 UI 一比一拆成组件，功能不增不减：
- 顶栏 Titlebar（open/save/undo/redo/preview/export + 语言 select + 主题 select）
- 工具栏 Toolrail（select/rect/circle/text + import/sample/fit）
- 画布台 Stage（viewport 容器 + HUD + 缩放按钮 + 节点工具条 NodeBar）
- 属性面板 Inspector（选中信息 + 图层 + 材料 select + 激光参数编辑）
- 状态栏 Statusbar、文字弹窗 TextDialog、隐藏文件 input。
- i18n：文案走现有 `t()`，语言切换即时重渲染（React 重渲染天然覆盖，去掉原 `data-i18n` 手动回填机制）。
- theme：沿用现有 theme 模块，`onThemeChange` 在 effect 里驱动 `renderer.setTheme`，画布跟随主题不回归。

### R5 代码组织（硬约束，防巨型文件/函数/类）
- **不得出现巨型文件、巨型函数、巨型 class**。原 1312 行上帝类必须拆开：按面板/职责分组件、分 hook、分模块。
- 单组件/单文件保持单一职责，具体拆分粒度 **由 code 自行把握**，但以"没有一个文件再承担全部 UI"为底线。
- core/render 既有模块不受此约束影响（它们本就分好了）。

### R6 不回归（验收锚点）
- 现有 9 个 E2E 用例全绿；`window.__cavoTest` 诊断钩子（objectCount/selectionCount/backgroundHex/screen/zoom/theme/language）在 React 版保留，签名不变。
- 现有 Vitest 单测（core/preference/theme）继续全绿。
- 手动可用：导入 SVG/位图、画形状、选中/拖拽/缩放、撤销重做、材料选择、激光参数、文字创建、预览、导出 G-code、语言/主题切换、画布跟随主题、resize 自适应——逐条不回归。

## 3. 验收（全满足）
1. electron-vite + React 跑起来，dev/build/test/e2e scripts 等价可用，安全基线不降级。
2. 画布由 Pixi 独立渲染，React state 变化不触发画布重建（可用一条针对性测试/说明佐证）。
3. SceneStore 仍是事实源，面板声明式读、经 Command 改；UI 本地态用 React state。
4. 现有全部 UI 功能一比一搬到 React，无功能增减，无巨型文件/函数/类残留。
5. 9 个 E2E + 全部 Vitest 全绿；`__cavoTest` 钩子保留。
6. 手动走查 R6 清单逐条不回归。

## 4. 砍掉 / 推后
- **不做**：任何新功能（V2 四件在 v2-xtool-parity，迁移后再做其 UI）、改 core、改画布渲染逻辑、UI 视觉重设计。
- **不做**：计算下沉（把 clipper/cam/描摹移出渲染线程）——这是独立的一期（Web Worker/utility process 调研另立），本期只搬 UI。
- **不做**：组件库选型/引第三方 UI 库（本期先用自写组件完成等价迁移，引库留素材库那期按需）。
