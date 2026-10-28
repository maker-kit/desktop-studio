# V2 · React 迁移 — Design

> 依据 requirements.md。本质：**core/画布不动，只把 `ui.ts` 这层"大字符串+手动 refresh"换成"React 组件树 + 订阅 hook"**。
> 一句话架构：React 只管面板；SceneStore 仍是事实源；PixiJS 画布活在 React 之外，用 ref/effect 隔离。

## 0. 三层边界（哪些动、哪些不动）
```
┌─ 不动 ────────────────────────────────────────────┐
│ core/*  SceneState · Command · CAM · 几何 · material · nodeOps │
│ render/pixiRenderer  PixiJS 画布                              │
│ shell/i18n · theme · preference · nativeMenu  纯逻辑，复用     │
└───────────────────────────────────────────────────┘
┌─ 重写 ────────────────────────────────────────────┐
│ ui.ts（上帝类）→ renderer/ 下的 React 组件树 + hooks + 状态桥 │
└───────────────────────────────────────────────────┘
```
- core 的公共面不变：`SceneStore`（scene/execute/undo/redo/subscribe）、`PixiRenderer`（init/destroy/setTheme/fit/getZoom/screenSize/backgroundHex 等）、`onThemeChange/getResolvedTheme/setThemeChoice`、`t()/changeLanguage/currentLanguage`。React 侧只是这些既有 API 的新调用者。

## 1. 构建：electron-vite + React（R1）
- 引 `electron-vite` + `@vitejs/plugin-react`，`electron.vite.config` 分 main/preload/renderer。renderer 入口 `main.tsx` 把 `<App/>` 挂到 `#root`。
- 保留现有 Electron 主进程/preload 的安全配置（contextIsolation、preload 暴露的 `window.cavoNative`、`window.__cavoTest` 注入时机）。CSP 维持等价（dev 放宽 HMR、prod 收紧，可参考 kit 内 electron-vite 的 CSP 注入做法，但不照搬内容）。
- npm scripts 对齐：`dev`=electron-vite dev，`build`=类型检查 + electron-vite build，`test`=vitest，`e2e`=build + playwright。

## 2. 画布隔离（R2，核心纪律）
```tsx
function CanvasStage({ renderer }: { renderer: PixiRenderer }) {
  const hostRef = useRef<HTMLDivElement>(null);
  useEffect(() => {
    const el = hostRef.current!;
    renderer.setTheme(getResolvedTheme());
    renderer.init(el);              // 挂载一次
    const off = onThemeChange((th) => renderer.setTheme(th));
    return () => { off(); };        // 见下方"清理说明"
  }, [renderer]);                   // 依赖恒定，只跑一次
  return <div ref={hostRef} className="viewport" data-testid="viewport" />;
}
```
- `renderer` 实例在 App 顶层 `useRef`/`useMemo` 建一次，恒定引用传下去。
- **清理说明（核实过代码）**：当前 `PixiRenderer` **没有公共 `destroy()`**（只有内部 `child.destroy()`）。本项目是单窗口单画布、画布在 App 整个生命周期只 init 一次、正常不卸载，故 effect 清理只需 `off()` 解绑主题监听即可，**不要臆造 `renderer.destroy()` 调用**。若 React StrictMode 双调 effect 导致重复 init 出问题，用一个 `initedRef` 守卫"只 init 一次"，或在 dev 关 StrictMode 双调——**不改 PixiRenderer 公共接口**（改 render 层超出本期边界，要改需单独申请）。
- **铁律**：画布容器 `<div>` 的 props 不随领域 state 变。任何面板 state 变化只重渲染面板，不触达 CanvasStage。拖拽/平移/缩放/节点编辑的高频事件直接作用于 renderer + 发 Command，不经 React state 中转画布内容。
- 节点编辑手柄若要用 DOM 画：也挂在画布层之外的 overlay，或继续由 renderer 画；不把每个节点变成 React 元素去 diff。

## 3. 状态桥：SceneStore ↔ React（R3）
- **领域态**（scene/objects/选中/图层/激光参数）：唯一源是 `SceneStore`，改它只经 Command（`store.execute(cmd)`）。React 不复制领域态。
- 订阅 hook：
```ts
function useScene(store: SceneStore): SceneState {
  return useSyncExternalStore(store.subscribe.bind(store), () => store.scene);
}
```
  面板用 `useScene()` 声明式读，store 变 → 相关面板自动重渲染（替代原 `refresh()` 全量手刷）。
- **UI 本地态**（当前工具 activeTool、拖拽中 drag、平移 pan、节点编辑模式 nodeEdit、弹窗开合、材料选择回显）：用 React `useState`/`useReducer`，只活在组件里，不入 SceneState。
- 选中集 selection：当前在 App 类里是 `Set<string>`。迁移时作为 React state（selection 是 UI 态，非领域态），用 context 或顶层 state 下发给需要的面板。

## 4. 组件树（R4，一比一等价）
顶层 `App` 持有 renderer 实例 + selection/tool 等 UI 态，组合：
- `<Titlebar/>`：open/save/undo/redo/preview/export 动作（调 App 传入的 handler）+ `<LangSelect/>`、`<ThemeSelect/>`（读/写 i18n、theme 模块）。
- `<Toolrail/>`：select/rect/circle/text 切 activeTool；import/sample/fit 动作。
- `<Stage/>`：`<CanvasStage/>`（§2）+ `<CanvasHud/>`（画布尺寸/缩放按钮，读 renderer.getZoom）+ `<NodeBar/>`（节点编辑模式时显示：insert/delete/break/simplify/tolerance/exit）。
- `<Inspector/>`：读 `useScene()`+selection → 渲染选中信息 / 图层 / `<MaterialSelect/>` / `<LaserParams/>`（激光参数编辑，发 SetLaserAttrCommand）。
- `<Statusbar/>`：对象数/选中数/缩放（读 scene + renderer）。
- `<TextDialog/>`：受控弹窗（open 态 React 管），确认时产出 {content,font,size,lineHeight}。
- 隐藏 `<input type=file>` 用 ref 触发（导入/打开）。
- **i18n**：组件直接用 `t('key')`；语言切换调 `changeLanguage` 后触发一次顶层重渲染（可用一个 language state 或订阅）。**删掉**原来 `data-i18n` 属性 + `applyDom` 手动回填那套（React 重渲染天然替代）。
- **theme**：UI 颜色仍走 CSS 变量 + `data-theme`（theme 模块已管根节点），React 不介入颜色；仅画布 setTheme 走 §2 的 effect。

## 5. 保留诊断钩子（R6，E2E 命脉）
- `window.__cavoTest` 必须在 React 版注入，字段与签名**完全不变**：`objectCount/selectionCount/backgroundHex/screen/zoom/theme/language`。
- 落点：App 挂载后在一个 effect 里装（objectCount 读 store.scene.objects.size、selectionCount 读 selection state、其余读 renderer/theme/i18n）。E2E 缝 `CAVO_E2E=1`（`#browser-file`、`cavo:e2e-save`、userData 隔离）保持等价。

## 6. 代码组织（R5，防巨型）
- 建议落点 `src/renderer/`：`main.tsx`、`App.tsx`、`components/`（每面板一个文件）、`hooks/`（useScene/useRenderer/useSelection 等）、`state/`（UI reducer，若需要）。
- 具体文件/组件切分粒度 **交给 code**，底线：没有任何一个文件再承担"全部 UI"；单函数不堆成几百行。
- 保持 TS 严格；组件 props 显式类型。

## 7. 迁移顺序（建议，降风险）
1. 先搭 electron-vite+React 骨架，空 `<App/>` 能起、能挂 CanvasStage 显示画布（验证 §2 隔离）。
2. 接 useScene 状态桥 + 顶层 UI 态。
3. 逐面板搬：Stage→Toolrail→Titlebar→Inspector→Statusbar→TextDialog→NodeBar，每搬一块对一次现有行为。
4. 补回 `__cavoTest` + E2E 缝，跑 e2e 对齐到 9/9。
5. 清掉旧 `ui.ts`、`applyDom`/`data-i18n` 残留。

## 8. 边界（不碰）
- 不改 core/render 任何逻辑与公共接口；不改画布视觉；不改颜色体系；不加新功能。
- 不做计算下沉（Worker/utility process 另立一期）。
- 不引第三方 UI 组件库。
