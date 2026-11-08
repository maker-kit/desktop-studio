# V3.1 · UX 视觉系统 — Requirements

> 范围：把 `docs/design/UX/UIUX-design.md` 的设计系统落到 React 代码——token 体系 + 基础组件库 + 全界面视觉改造。
> 定位：插在 V3（功能追平四件）与 V4（WebWorker）之间。V2 刚把 UI 迁到 React、组件新鲜，是落视觉系统的最佳时机（晚做=以后堆了功能再统一，返工）。
> **前置硬约束**：派给 code 执行**必须等 V2 迁移 E2E 绿**（在未验证的迁移上叠视觉改动，出锅分不清）。
> 口径：**纯视觉层**。只动 token/样式 + 基础组件 + 把现有 UI 换成用基础组件；**不碰业务逻辑、不碰 core、不碰画布渲染逻辑**。

## 0. 核心（本质）
视觉规范只写文档会腐化；写成 **token + 组件代码**才是活的规范——谁用谁一致。本期做两件地基：① 统一 token（CSS 变量），② 沉淀基础组件库。然后把现有界面改造成遵循它们。依据全部在 `docs/design/UX/UIUX-design.md`，本 spec 不重复定义美学，只定"怎么落到代码"。

## 1. 功能需求

### R1 Token 体系（CSS 变量，改造非重建）
- 在现有 `styles.css` 的 `:root[data-theme]` 变量**基础上改造**（不推倒重命名，code 刚迁移都在用）：
  - accent 改为纯色对：**dark `#72d7ff` / light `#4a9db0`**（替换现有渐变 accent）。
  - 硬边框 `--line` 弱化为极淡中性分隔；新增/明确"弱分隔"token。
  - 渐变只保留 brand logo 一处，从按钮等高频元件移除。
  - 补齐 token：间距、圆角（保留 12px 底子）、阴影（保留柔和大阴影）、**动效时长基准 ~150ms + 标准 ease**。
- 保留现有可取部分：三级面板分层、中性文字三档、CAM 语义色（cut/engrave/成功色，注意与新 accent 灰青拉开）。
- 多主题可扩：加一套 `[data-theme]` 变量即可，不改组件。

### R2 基础组件库
- 新建 `src/renderer/src/components/ui/`（或等价），收敛通用基础组件：
  - Button（primary/secondary/ghost 三层级 + hover 升/active 沉/松开回位 手感）、IconButton
  - Slider、NumberInput、TextInput、Select、Tabs、Dialog（受控）、Toast、Tooltip、Switch。
- 每个组件只引用 token、不写死色值；无边框规则（§视觉规则）内建。
- **边界**：只收通用基础组件；**业务组件**（LaserPanel/Inspector/NodeBar/Titlebar 等）不收进库，改为**用基础组件拼装**。

### R3 界面视觉改造（行为不变）
- 把现有 React 界面的原生元素/内联样式替换为**用基础组件 + token**。
- 落实三条视觉规则：容器无硬边框靠分层、按钮无边框三层级、输入/select 保留弱边界+聚焦主题色柔光。
- light 主题按新 accent `#4a9db0` 跑通，验证 primary 实心、选中 soft、滑块在浅底不发飘。
- **仅视觉**：不增删功能、不改交互流程、不改 DOM 语义/testid。

### R4 动效
- 按 UIUX-design §6：hover/active 过渡、弹窗/面板淡入+轻位移（非弹跳）、tab 底条滑动、聚焦过渡、busy 转圈，统一 ~150ms。
- **画布交互零动效**（拖拽/缩放仍实时跟手，不加过渡）。

### R5 不回归
- `window.__cavoTest` 字段/签名、所有 `data-testid`、E2E 锚点**原样保留**（视觉改造不得破坏 E2E 选择器）。
- 现有单测 + 9 E2E 全绿；`npm run build` 过。
- 无巨型文件/函数/class（组件库按组件分文件）。

## 2. 验收（全满足）
1. token 全走 CSS 变量，accent 为纯色对（dark #72d7ff / light #4a9db0），渐变仅 logo；多主题结构可扩。
2. 基础组件库建成（Button 三层级含按压手感等），只引 token；业务组件改用基础组件拼。
3. 三条视觉规则落地；light 下 primary/选中/滑块不发飘；dark 保持。
4. 动效 ~150ms 统一、非弹跳；画布交互零动效。
5. `__cavoTest`/testid/E2E 锚点不变；单测 + 9 E2E 全绿；build 过。
6. 无巨型文件；无功能增删。

## 3. 砍掉 / 推后
- 不改 core / 画布渲染逻辑 / 业务交互流程。
- 不引第三方 UI 组件库（自写基础组件）。
- 不做新功能（素材库/生成器等在 V5）、不做计算下沉（V4）。
- 主题色值定稿后如需微调，改 token 变量即可（非本 spec 阻塞项）。
