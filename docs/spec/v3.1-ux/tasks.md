# V3.1 · UX 视觉系统 — Tasks

> 依据 requirements.md + design.md + `docs/design/UX/UIUX-design.md`。纯视觉层，不碰业务逻辑/core/画布。整包一个事务。
> **前置：V2 迁移 E2E 必须先绿，再开工本期。**

## 阶段 0：基线
- [ ] 0.1 清点现有全部 `data-testid` 与 `window.__cavoTest` 字段，列成"改造中必须保留"清单。
- [ ] 0.2 确认 V2 E2E 已 9/9（本期前置）。

## 阶段 1：Token（改造现有变量，不重命名）
- [ ] 1.1 `styles.css`：`--accent` 改纯色对（dark #72d7ff / light #4a9db0），删渐变 accent；`--accent-soft` 低透明填充。
- [ ] 1.2 `--line` 弱化为极淡中性；保留 `--line-strong` 作输入边界。
- [ ] 1.3 新增 `--dur:150ms`、`--ease`、间距阶（缺则补）；保留 radius/shadow/面板三级/文字三档/CAM 语义色。
- [ ] 1.4 渐变仅留 brand logo。改完界面应基本不坏（变量名未变）。

## 阶段 2：基础组件库 components/ui/
- [ ] 2.1 Button（primary/secondary/ghost + hover 升/active 沉/松开回位，无边框）+ IconButton。
- [ ] 2.2 Slider、NumberInput、TextInput、Select（输入类弱边界 + 聚焦 accent 柔光）。
- [ ] 2.3 Tabs（底条滑动过渡）、Dialog（受控，淡入+轻位移）、Toast、Tooltip、Switch。
- [ ] 2.4 组件只引 token、不写死色值；支持透传 data-testid/aria-*。

## 阶段 3：业务界面改造（结构不变，只换长相）
- [ ] 3.1 Titlebar/Toolrail：按钮→Button，select→Select。
- [ ] 3.2 Stage/CanvasHud/NodeBar：按钮→基础组件；画布容器零动效。
- [ ] 3.3 Inspector/LaserPanel/LayerList：tab→Tabs、滑块→Slider、输入→NumberInput、材料→Select。
- [ ] 3.4 Statusbar/TextDialog/Toast：弹窗→Dialog、提示→Toast。
- [ ] 3.5 移除硬边框→分层+弱分隔；散落色值→token。不动 props/事件/Command/testid/DOM 语义。

## 阶段 4：收口
- [ ] 4.1 light 自查：primary 实心/选中 soft/滑块在浅底不发飘；dark 保持。
- [ ] 4.2 动效自查：~150ms 统一、非弹跳；画布交互零动效。
- [ ] 4.3 testid/__cavoTest 逐项对照阶段 0 清单，无缺失。
- [ ] 4.4 `npm test` 全绿；`npm run e2e` 9/9；`npm run build` 过。
- [ ] 4.5 无巨型文件/函数/class；无功能增删。

**产出**：CSS 变量 token 体系（accent 纯色对、弱分隔、动效基准）、基础组件库（含按压手感）、业务界面改用基础组件+token、light/dark 两套都好看、E2E/单测全绿（验收 1–6）。

## 不在本 spec
core / 画布渲染逻辑 / 业务交互流程 / DOM 语义 testid 改动；第三方 UI 库；新功能（V5）；计算下沉（V4）。
