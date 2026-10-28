# V2 · React 迁移 — Tasks

> 依据 requirements.md + design.md。行为等价迁移，不增功能、不碰 core/画布。
> 整包一个事务。顺序按 design §7 降风险：先骨架+画布隔离，再状态桥，再逐面板，最后对齐 E2E。

## 阶段 1：构建骨架（R1）
- [ ] 1.1 引 electron-vite + @vitejs/plugin-react + react/react-dom；配 `electron.vite.config`（main/preload/renderer 三段）。
- [ ] 1.2 renderer 入口 `src/renderer/main.tsx` 挂 `<App/>` 到 `#root`；`index.html` 带 CSP 占位。
- [ ] 1.3 保留 Electron 安全基线（contextIsolation、preload 的 `window.cavoNative`、`__cavoTest` 注入时机）；CSP dev/prod 等价。
- [ ] 1.4 npm scripts 对齐：dev=electron-vite dev、build=类型检查+electron-vite build、test=vitest、e2e=build+playwright，均可跑。

## 阶段 2：画布隔离（R2，核心纪律）
- [ ] 2.1 App 顶层用 useRef/useMemo 建**恒定** PixiRenderer 实例。
- [ ] 2.2 `<CanvasStage/>`：ref 承载 viewport，useEffect 挂载 init + onThemeChange→setTheme；清理只解绑主题监听（PixiRenderer 无公共 destroy，别臆造）。用 initedRef 守卫防 StrictMode 双调重复 init。
- [ ] 2.3 验证隔离：领域/面板 state 变化不触发 CanvasStage 重建（加一条针对性测试或在 PR 说明中佐证）。

## 阶段 3：状态桥（R3）
- [ ] 3.1 `hooks/useScene`：用 useSyncExternalStore 接 `store.subscribe` / `() => store.scene`。
- [ ] 3.2 UI 本地态：activeTool/selection/drag/pan/nodeEdit/弹窗开合用 React state（useState/useReducer）；领域态仍只经 Command 改 SceneStore。

## 阶段 4：逐面板迁移（R4，一比一等价）
- [ ] 4.1 `<Stage/>` + `<CanvasHud/>`（尺寸/缩放按钮）+ 画布交互（选中/拖拽/平移/缩放/wheel/快捷键）接到 renderer+Command。
- [ ] 4.2 `<Toolrail/>`：select/rect/circle/text 切工具 + import/sample/fit。
- [ ] 4.3 `<Titlebar/>`：open/save/undo/redo/preview/export + `<LangSelect/>` + `<ThemeSelect/>`。
- [ ] 4.4 `<Inspector/>`：选中信息/图层/`<MaterialSelect/>`/`<LaserParams/>`（发 SetLaserAttrCommand）。
- [ ] 4.5 `<Statusbar/>` + `<TextDialog/>`（受控，产出 content/font/size/lineHeight）+ 隐藏 file input。
- [ ] 4.6 `<NodeBar/>`：节点编辑模式显示 insert/delete/break/simplify/tolerance/exit（复用 core/nodeOps，走 ReplaceGeometryCommand）。
- [ ] 4.7 i18n：组件用 `t()`，语言切换触发顶层重渲染；删 `data-i18n`+`applyDom` 旧机制。theme 颜色走 CSS 变量，React 不介入。

## 阶段 5：收口（R5/R6）
- [ ] 5.1 注回 `window.__cavoTest`，字段/签名不变；E2E 缝（`CAVO_E2E`/`#browser-file`/`cavo:e2e-save`/userData 隔离）等价。
- [ ] 5.2 删旧 `ui.ts` 及残留；确认无巨型文件/函数/class（按面板/hook/模块拆开）。
- [ ] 5.3 `npm test` 全绿（core/preference/theme 既有单测不回归）。
- [ ] 5.4 `npm run e2e` → 9/9 全绿。
- [ ] 5.5 手动走查 R6 清单逐条不回归（导入/形状/选中拖拽缩放/撤销重做/材料/激光参数/文字/预览/导出/语言主题/画布跟随主题/resize）。
- [ ] 5.6 `npm run build` 过。

**产出**：electron-vite+React 骨架，画布 Pixi 独立隔离，SceneStore 事实源经订阅 hook 接入，全部 UI 一比一组件化、无巨型残留，9 E2E + 全单测全绿、build 过（验收 1–6）。

## 不在本 spec
新功能（V2 四件在 v2-xtool-parity）、改 core/画布逻辑、UI 视觉重设计、计算下沉（Worker/utility process 另立一期）、引第三方 UI 组件库。
