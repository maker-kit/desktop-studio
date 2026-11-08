# maker-desktop Electron v1 历史基线

本目录保存 2026-11-08 归档的 Electron + React + PixiJS maker-desktop 基线，用于保留 2D/2.5D 编辑、CAM、IoT 闭环、测试和架构证据。它不再代表新版 Cavo 的技术架构，也不应在仓库根执行。

新版入口与规格：

- [`../../README.md`](../../README.md)
- [`../../docs/spec/qt-nameplate-mvp/README.md`](../../docs/spec/qt-nameplate-mvp/README.md)

## 历史运行入口

所有命令都从本目录执行：

```bash
cd past/v1
./run.sh
```

首次运行会安装 Electron/Node 依赖。也可手动执行：

```bash
npm install --registry=https://registry.npmmirror.com
ELECTRON_MIRROR=https://npmmirror.com/mirrors/electron/ npm run dev
```

历史构建与测试：

```bash
npm run build
npm test
npm run e2e
```

归档时未重跑旧全量或 E2E。`run.sh` 会先切换到自身目录；package、Electron/Vite、Playwright、脚本和测试的归档内路径保持同构。原生 IoT bridge 到 `xt-line/iot-kit`、验收脚本到相邻 `maker-cloud` 的跨仓路径已按新增的 `past/v1` 层级重新定位，并通过静态路径与 metadata 检查；这不等同于重跑真实链路。

## 历史结构与边界

- `src/`：TypeScript core、React renderer、PixiJS 视口、Electron main/preload。
- `native/iot-bridge/`：旧 Electron 使用的 Node-API IoT bridge。
- `e2e/`、`scripts/`：旧端到端与真实链路验收脚本。
- `docs/`、`semantic-review/`：旧规格、设计和评审记录。
- 位图描摹主选 VTracer/WASM，`imagetracerjs` 是无宿主接口时的回退。
- IoT 作业链路已有真实实现；相机/标定与 AI 尚未接通。

本地已有的 `node_modules/`、`out/`、`dist/` 和原生构建产物随历史目录保留但继续被 Git 忽略，不属于归档源码提交。根目录未来的 Qt 代码不得依赖这些生成物。
