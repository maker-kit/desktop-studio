# Cavo Desktop

maker-kit 的桌面端 MVP：Electron + PixiJS + 2D/2.5D 激光工作流。

## Run

```bash
./run.sh
```

首次运行会安装依赖（含 Electron 二进制）。若 npm 官方源不可达，`run.sh` 会自动改用 `npmmirror`；也可以手动执行：

```bash
npm install --registry=https://registry.npmmirror.com
ELECTRON_MIRROR=https://npmmirror.com/mirrors/electron/ npm run dev
```

生产构建：

```bash
npm run build
npm start
```

core 单测：

```bash
npm test
```

## MVP 主链路

`导入 SVG/DXF/位图 → 2D 编辑 → 2.5D 深度 → LaserJob → 标准 G-code / 通用激光指令 → 预览`

## Test

```bash
npm test          # Vitest：core / shell 单测
npm run e2e       # 构建 + Playwright 驱动真 Electron 跑端到端（e2e/）
npm run e2e:only  # 跳过构建，直接跑 e2e
```

E2E 通过 `CAVO_E2E=1` 打开测试缝：跳过原生文件/保存对话框、保存写入临时目录、隔离 userData；报告在 `playwright-report/`，机器可读结果在 `test-results/results.json`。

## 结构

- `src/core/`：SceneState、Command、undo/redo、几何 IR、导入、CAM、`.cavo`
- `src/render/`：PixiJS 视口与预览
- `src/renderer/`：React 界面（App + 面板组件 + hooks），PixiJS 画布由 ref/effect 隔离、不进 React 渲染
- `src/shell/`：偏好（语言 / 主题）、i18n、原生菜单标签
- `src/shell/i18n/`：`en.json` / `zh.json` 语言包（i18next）
- `src/main/`、`src/preload/`：Electron 主进程与 preload（electron-vite 构建）
- `docs/spec/mvp/`：MVP requirements / design / tasks

## 当前实现边界

- 位图 trace 使用 `imagetracerjs`，不使用 GPL 的 potrace 系。
- 输出标准 G-code；不绑定、不解密 xTool M2 私有格式。
- `IAgentHost` / `IDeviceDispatch` 为 adapter 形状的桩。
- 2D 布尔/偏移走 `clipper2-wasm`（Clipper2，WASM，BSL-1.0）。
- 2.5D 深度按 `0.1 mm / 遍` 映射为重复遍数；`Gray power %` 线性映射雕刻/深度功率；逐像素灰度图映射留待后续。
- 文字转路径优先选择覆盖输入字符的系统字体；macOS 中文走 Arial Unicode / NISC18030。
- `.cavo` 包含 manifest / scene / assets / cam（有 job 时）/ agent 占位。
- 主题三态 `light / dark / auto`（默认 auto，跟随系统并实时响应）；画布背景、网格、图形与预览色随主题切换。
- 语言 select 支持 English / 中文，首次启动跟随系统、回退 en；语言与主题选择均持久化。
- 文案一律走 `t()`（React 重渲染即时生效）：界面、原生菜单（`src/main/index.ts` 通过 `cavo:menu-labels` 接收翻译）、文件对话框过滤器、错误提示都在语言包内；`src/shell/i18n/keys.test.ts` 会扫源码，发现未登记或用而未定义的 key 直接红。
- core 逻辑由 Vitest 覆盖：布尔/偏移、CAM/G-code、撤销重做、激光属性继承、`.cavo` 往返、SVG/DXF 导入。
