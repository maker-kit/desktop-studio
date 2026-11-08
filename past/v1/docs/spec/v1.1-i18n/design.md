# V1.1 — i18n + theme — Design

> 依据 requirements.md。本质：i18n 和 theme 同构——都是"把写死的东西抽成可切换的表"。

## 0. 本质
- i18n：文案不写死在组件 → 走 `t(key)` 查语言表（en/zh）。
- theme：颜色不写死 → 走 CSS 变量，dark/light 两套值。
- 二者都靠一个 Preference（当前语言 + 当前主题，持久化）驱动。

## 1. i18n
- 库：i18next 类（轻量、成熟、MIT）。
- 语言包：`src/shell/i18n/en.json`、`zh.json`，按 key 组织。
- 组件取文案一律 `t('key')`，不留裸英文字符串。
- 初始化：读 Preference → 无则跟随系统 `navigator.language` → 回退 en。

## 2. theme
- 颜色全部 CSS 变量，定义在 `src/styles.css` 的 `:root[data-theme=dark]` / `[data-theme=light]`。
- **三态 light/dark/auto**：用户选的是三态；**auto 解析成实际 light/dark** = 读 `matchMedia('(prefers-color-scheme: dark)')`，并监听其变化实时更新 `data-theme`。
- 切换 = 改根元素 `data-theme`（实际 light/dark），变量级联即时生效，无需重渲染。
- 现有 dark 值平移进 dark 集；补一套 light 值。

### 2.1 画布跟随主题（修 bug）
- **当前 bug：画布颜色写死深色，light 下仍黑。** 画布（PixiJS 渲染层）背景/网格/前景改为**从主题变量取值**（读 CSS 变量或 Preference 的解析结果），主题切换时一并刷新画布。
- 落点：render 层初始化/主题变更时，用当前主题的颜色集重设画布背景等，不写死。

## 3. Preference（唯一状态）
```ts
Preference {
  lang:  string            // 'en' | 'zh' | ...（可扩），select 选
  theme: 'light' | 'dark' | 'auto'   // 默认 'auto'
}
```
- 持久化 localStorage；改 lang → i18next.changeLanguage；改 theme → 解析（auto→系统）后 set data-theme + 刷新画布。
- auto 时额外挂系统 `prefers-color-scheme` 监听，系统变即跟随。
- 切换入口（UI）两个 select（语言 / 主题），只改 Preference，其余级联。

## 4. 边界
- 纯 shell + render 取色，不碰 core/SceneState/Command 逻辑。
- 不做运行时热加载语言包、不做主题自定义编辑器。
