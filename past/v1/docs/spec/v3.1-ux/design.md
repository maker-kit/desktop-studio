# V3.1 · UX 视觉系统 — Design

> 依据 requirements.md + `docs/design/UX/UIUX-design.md`（美学定义在那，这里只定代码落法）。
> 本质：**token（CSS 变量）作地基 → 基础组件内建视觉规则 → 业务界面用基础组件拼**。三层，纯视觉。

## 0. 分层
```
token (CSS 变量, styles.css)        ← 颜色/间距/圆角/阴影/动效时长，一处定义
   ↑ 只引用，不写死
基础组件库 components/ui/            ← Button/Slider/Select... 内建无边框+手感
   ↑ 拼装
业务组件 Titlebar/Inspector/...      ← 结构不动，把内联样式换成基础组件+token
```

## 1. Token（R1，改造现有，不重命名）
- 在现有 `styles.css` 的 `:root[data-theme='dark'|'light']` 上改：
  - `--accent`：dark `#72d7ff` / light `#4a9db0`（删掉渐变 accent 值）。
  - `--accent-soft`：accent 的低透明填充（选中态）。
  - `--line` → 弱化为极淡中性（如 dark `#1e252d`）；保留 `--line-strong` 给输入框弱边界。
  - 新增：`--dur: 150ms`、`--ease: cubic-bezier(.2,.0,.2,1)`（动效基准）；间距阶 `--sp-1..` 若缺则补。
  - 保留：`--radius`、`--shadow`、面板三级、文字三档、CAM 语义色。
- brand logo 的渐变单独保留（不走 `--accent`）。
- **不改变量名**（code 刚迁移在用），只改值 + 补新。

## 2. 基础组件库（R2）
落点 `src/renderer/src/components/ui/`，每组件一个文件，只引 token：

### Button（示意，手感内建）
```tsx
// variant: 'primary'|'secondary'|'ghost'
// 无边框；hover 升起+阴影；active 沉底；松开回位
.btn { transition: transform var(--dur) var(--ease), background var(--dur), box-shadow var(--dur); }
.btn:hover  { transform: translateY(-1px); box-shadow: var(--shadow-sm); }
.btn:active { transform: translateY(1px);  box-shadow: none; }
.btn--primary   { background: var(--accent); color: var(--on-accent); }
.btn--secondary { background: var(--fill-weak); }
.btn--ghost     { background: transparent; }
.btn--ghost:hover { background: var(--fill-weak); }
```
- 其余：IconButton、Slider、NumberInput、TextInput、Select、Tabs（底条滑动过渡）、Dialog（受控 open，淡入+轻位移）、Toast、Tooltip、Switch。
- 输入类：1px `--line-strong` 边界，`:focus` 转 `--accent` + 柔光 `box-shadow: 0 0 0 3px var(--accent-soft)`。
- 组件只做"通用"，不含业务字段。

## 3. 业务界面改造（R3）
- 现有业务组件（Titlebar/Toolrail/Stage/CanvasHud/NodeBar/Inspector/LaserPanel/LayerList/Statusbar/TextDialog/Toast 等，V2 已拆好）**结构保持**，把其中：
  - 裸 `<button>` → `<Button variant>`；裸 select/input → 基础组件；弹窗 → `<Dialog>`；提示 → `<Toast>`。
  - 内联/散落色值 → token。
  - 移除硬边框 → 背景分层 + 弱分隔。
- **不动**：组件的 props/事件/Command 调用/testid/DOM 结构语义。只换"长相"。
- light 用新 accent 跑通，自查 primary/选中/滑块浅底不飘。

## 4. 动效（R4）
- 统一用 `var(--dur)`/`var(--ease)`；Dialog/面板 opacity+translateY 入场（非 scale 弹跳）；Tabs 底条 transform 滑动。
- busy 态（呼应未来 v4）：转圈组件先建好样式，接入留 v4。
- 画布容器与 Pixi 渲染**不加任何 transition**。

## 5. 不回归（R5）
- 先清点现有 `data-testid` 和 `__cavoTest` 字段，改造中逐一保留（基础组件要支持透传 `data-testid`、`aria-*`）。
- 改造后跑 `npm test` + `npm run e2e` 对齐 9/9。

## 6. 代码组织
- `components/ui/` 每组件一文件 + 一份样式（CSS module 或与现有样式方案一致）。
- 不新增巨型文件；业务组件行数不因改造暴涨（只换标签不堆逻辑）。

## 7. 迁移顺序（降风险）
1. 先落 token（改 styles.css 变量）——此时界面应基本不坏（变量名没变）。
2. 建基础组件库（Button 起，带手感），各自可独立预览。
3. 逐业务组件替换为基础组件 + token，每换一块对一次 testid/行为。
4. light 自查 + 跑单测/E2E 对齐 9/9。

## 8. 边界（不碰）
- core / 画布渲染逻辑 / 业务交互流程 / DOM 语义 testid。
- 不引第三方 UI 库；不做新功能/计算下沉。
- 主题色值后期可改（token 一行），非本期阻塞。
