# maker-desktop · UI/UX 设计系统（资产）

> 这是 **可复用设计资产**，不随单个 agent/spec 走。后续其它产品也可沿用。
> 状态：主张已定稿；主题色值在真实界面跑起来后可微调（CSS 变量，一行可改）。
> 落地载体：`v3.1-ux` spec（token + 组件库 + 视觉改造）；定稿后提炼为 `.kiro/steering/` 规范。

---

## 0. 设计哲学（一句话）
**画布是主角，UI 退让。** 用层次（背景分层 + 留白 + 弱分隔）而非线条分区；主题色严格限量只作"落点"；动效轻、功能性、不表演。目标：视觉压力小、清晰、安静、耐看。

---

## 1. 三条视觉规则
1. **容器/分区**：无硬边框，靠背景分层 + 留白；必要处用极淡中性分隔线（非主题色）。
2. **按钮**：全部无边框。primary=实心主题色，secondary=弱灰填充，ghost=透明+hover 弱底。
3. **输入/Select**：唯一保留 1px 极淡中性边界（暗示可输入）；聚焦时边界转主题色 + 柔光环。

> 为什么：彩色描边在 light 下必"土"（浅底+彩细线对比不足、发飘）。所以主题色**只以实心块出现**（填充/soft），从不作细线——light/dark 都成立。

---

## 2. 主题色 Accent（一个 token 两套值）
![accent](./assets/accent-tokens.svg)

- **dark `--accent: #72d7ff`**（亮青，发光，科技感）
- **light `--accent: #4a9db0`**（灰青，安静高级，浅底压得住、不飘）
- **只用于**：primary 按钮实心 / 选中 soft 填充 / 聚焦环 / 画布选中态。
- **绝不用于**：图标、正文、普通边框、分隔线（这些全走中性灰）。
- 渐变**只保留给 brand logo** 一处，不进任何高频元件。

---

## 3. 按钮三层级 × 三态
![buttons](./assets/button-states.svg)

| 层级 | 用途 | 样式 |
|------|------|------|
| Primary | 当前页最主操作（一屏唯一） | 实心主题色，白/深字，无边框 |
| Secondary | 常用次操作 | 弱灰填充，无边框 |
| Ghost | 图标/低频 | 透明，hover 才出弱底 |

**按压手感**（关键品质点）：
- **hover = 升起**：translateY(-1px) 或 scale(1.01) + 轻阴影（邀请点击）。
- **active = 沉底**：translateY(+1px) 或 scale(0.97) + 收起阴影（物理按下感）。
- **松开 = 稳回 hover 态**：ease-out 回位，**无弹跳(bounce)**。
- 位移 1px 级，过渡 ~150ms。幅度大了就廉价。

---

## 4. 完整界面效果（定稿色）
DARK：![dark](./assets/ui-dark.svg)

LIGHT：![light](./assets/ui-light.svg)

---

## 5. Token 体系（技术方案）
- **用原生 CSS 自定义属性（CSS Variables），不用 Sass。** 理由：运行时可切主题，是多主题/换肤的地基；Sass 编译期死值做不到。
- 所有颜色/圆角/阴影/间距/动效时长抽成 token，组件只引用 token、不写死值。
- 多主题 = 加一套 `:root[data-theme='xxx']` 的变量值即可。
- **主题色不泛滥**：accent 限 §2 的几处；层次全靠中性灰 token。

### 从现有 styles.css 吸收（现有界面不丑，保留其优点）
- 12px 圆角 + 柔和大阴影（`--radius`/`--shadow`）——圆润轻浮的底子，保留。
- 三级面板分层（`--bg`/`--panel`/`--panel-raised`）——无边框分层雏形，保留强化。
- 中性文字三档（`--text`/`--soft`/`--muted`）——层次清晰，保留。
- CAM 语义色（cut 红 / engrave 蓝 / 成功绿）——功能色，保留；注意与新 accent 灰青拉开。
### 要改的
- 渐变收回给 logo；硬边框 `--line` 弱化为极淡分隔；accent 从渐变改纯色对（§2）。

---

## 6. 动效原则
- **反馈，不表演。** 一个基准时长 ~150ms + 标准 ease。
- 该有：hover/active 过渡、面板/弹窗淡入+轻位移（非弹跳）、tab 底条滑动、选中/聚焦过渡、busy 转圈。
- **画布交互零动效**（拖拽/缩放实时跟手，走 Pixi 不经过渡）。
- 不要：入场花哨、bounce、>250ms 的过渡。

---

## 7. 组件库（沉淀资产）
常用基础组件收敛到 `src/renderer/src/components/ui/`（或等价），作为设计系统的"活规范"，后续开发从这里拿：
- Button（primary/secondary/ghost + 三态手感）、IconButton
- Slider、NumberInput、TextInput、Select、Tabs
- Dialog（受控）、Toast、Tooltip、Switch/Toggle
- 边界：**只收通用基础组件**，不收业务组件（LaserPanel/Inspector/NodeBar 等仍是业务，改为用基础组件拼装）。

---

## 8. 无障碍底线
- primary 按钮文字与底色对比 ≥ AA（这也是 light 选深青 `#4a9db0` 而非亮青的原因）。
- 聚焦态可见（主题色柔光环），键盘可达。
