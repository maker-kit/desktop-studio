# V1.1 — i18n + theme — Tasks

> 依据 requirements.md + design.md。先骨架能切，再抽全文案/颜色。

## 阶段 0：Preference + 骨架
- [ ] 0.1 若 Vitest 未接入，先接入（`npm test` 可跑）。
- [ ] 0.2 `Preference`（lang: string / theme: light|dark|**auto**，默认 auto）+ localStorage 持久化 + 默认解析（lang 跟随系统回退 en；theme 默认 auto）。

## 阶段 1：i18n
- [ ] 1.1 接 i18next 类库，建 `en.json` / `zh.json` 语言包骨架。
- [ ] 1.2 界面文案全抽成 `t(key)`，补齐 en/zh，无裸英文残留。
- [ ] 1.3 语言切换入口用 **select**（可扩多语言），即时生效。

## 阶段 2：theme
- [ ] 2.1 `styles.css` 颜色抽成 CSS 变量，dark 现值平移 + 补 light 一套。
- [ ] 2.2 三态 light/dark/auto：auto 读 `matchMedia(prefers-color-scheme)` 解析 + 监听实时跟随；切换 = 改根 `data-theme`。
- [ ] 2.3 **画布跟随主题（修 bug）**：render 层背景/网格/前景改为取主题变量，主题变更时刷新画布，不写死深色。
- [ ] 2.4 主题切换入口用 select（light/dark/auto）。

## 阶段 3：单测（R4）
- [ ] 3.1 i18n：key 查表、缺失回退、changeLanguage、默认语言解析。
- [ ] 3.2 theme：三态解析、auto 跟随系统（mock prefers-color-scheme）、切换后变量生效、持久化读写、画布取主题变量。
- [ ] 3.3 `npm test` 全绿。

**产出**：语言 select 切换 + 主题 light/dark/auto（默认 auto）+ 画布跟随主题 + 重启保留 + 单测全绿（验收 1–6）。

## 不在本 spec
多语言/RTL/高级 i18n、多套主题、主题自定义。
