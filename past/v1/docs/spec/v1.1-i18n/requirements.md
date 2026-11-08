# V1.1 — i18n + theme — Requirements

> 范围：maker-desktop 的国际化（中英文）+ 主题（亮/暗）。纯 UI 基础设施，不碰架构主轴（SceneState/Command）。
> 口径：最小可用、不堆外围。

## 0. 核心
把界面里写死的**文案**和**颜色**抽成可切换的表：文案走 i18n key、颜色走 CSS 变量。现只有英文 + dark，补中文 + light，加切换。

## 1. 功能需求

### R1 国际化 i18n
- 引轻量 i18n 库（i18next 类），界面文案抽成语言包，不写死在组件里（走 key 查表）。
- maker 天然面向多国际化：语言切换入口用 **select（下拉可扩多语言）**，不是 en/zh 二选一开关。首发语言 en / zh，结构上可加更多。
- 默认语言：跟随系统，取不到回退 en。

### R2 主题 theme
- 颜色抽成 CSS 变量（design token），两套值：**dark / light**。
- 主题三态：**light / dark / auto**，**默认 auto（跟随系统）**。auto 下跟随系统亮暗、系统切换时实时响应（`prefers-color-scheme` 监听）。
- 切换入口用 select（light/dark/auto），即时生效。

### R2.1 画布跟随主题（修正当前 bug）
- **当前 bug：切到 light 后画布仍是黑色，没跟随主题。** 画布背景/网格/前景等视觉必须纳入主题变量，随 light/dark 切换，不得写死深色。
- 画布（PixiJS 渲染层）的颜色从主题变量取值，主题切换时画布一并更新。

### R3 偏好持久化
- 语言、主题选择本地持久化（localStorage 类），重启保留。

### R4 单测
- i18n：key 查表、缺失 key 回退、语言切换、默认语言解析（系统→回退 en）。
- theme：light/dark/auto 三态解析、auto 跟随系统（mock `prefers-color-scheme`）、切换后 CSS 变量生效、持久化读写、画布颜色取自主题变量。
- 用现有 Vitest（若未接入，一并接入），`npm test` 全量跑通。

## 2. 验收（全满足）
1. 语言用 select 切换、即时生效，无残留写死英文；结构可扩多语言。
2. 主题 select 三态 light/dark/auto；**默认 auto 跟随系统**，系统切亮暗时 auto 下实时响应。
3. **light 下画布随之变亮**（不再是黑色）；dark 下画布为深色。画布颜色走主题变量。
4. 语言 + 主题选择重启后保留。
5. 默认（lang 跟随系统回退 en、theme=auto）正确。
6. `npm test` 全绿，覆盖 R4。

## 3. 砍掉 / 推后
- 多语言（仅中英文）、RTL、复数/时区等高级 i18n；多套主题（仅亮/暗）；主题自定义编辑器。
