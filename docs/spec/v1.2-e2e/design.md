# V1.2 — E2E — Design

> 依据 requirements.md。

## 0. 本质
E2E = 启一个真 Electron 实例，用自动化驱动模拟用户点击，断言界面/状态。和 core 单测互补：单测验逻辑，E2E 验 UI 链路。

## 1. 框架
- **Playwright 的 Electron 支持**（`_electron.launch`）：成熟、能驱动 Electron、headless 可跑、选择器稳。
- 脚本 `e2e/`，命令 `npm run e2e`。
- 复用 `npm run build` 产物或 dev server 启 Electron（二选一，取稳定者）。

## 2. 用例组织（按链路，不碎）
- `e2e/mvp.spec`：启动 → 导入 SVG → 编辑/撤销/重做 → 出加工文件 → .cavo 存开还原。
- `e2e/v11.spec`：语言切换、主题 light/dark（断言 light 画布变亮）、重启保留、窗口 resize 画布自适应。
- 选择器：给关键 UI 元素加稳定 `data-testid`，不靠文案/样式选（文案会随 i18n 变）。

## 3. 稳定性
- 用例间重置状态（新建工程/清 localStorage）。
- 等待用显式条件（元素可见/状态就绪），不用固定 sleep。

## 4. 边界
- 只测本端 UI 链路，不测 mako/iot（仍是桩）。
- 单平台（macOS）先行；跨平台、视觉回归推后。
- 不碰 core/契约；E2E 只读界面、不改架构。
