# maker-desktop

> 最新产品决策：maker-desktop 下一代采用 **Qt 6 + Qt Quick/QML 自绘**，基本重新实现，不受当前 React/Electron 结构约束。当前 Electron 成果计划归档到 `past/v1` 一类历史目录，用于保留已跑通的闭环、测试和架构证据；**本轮尚未物理归档，也尚未创建或实现 Qt 版本**。本文后半部分的运行命令仅适用于当前 Electron 历史基线，不代表 Qt 版启动方式。

新版一期的产品、Qt 宿主和跨域接缝统一见 [`docs/spec/qt-nameplate-mvp/README.md`](docs/spec/qt-nameplate-mvp/README.md)。该规格当前待总架构整份审核，尚不代表已实现。

## 产品理念

maker-desktop 不是严肃冰冷、靠功能堆砌形成的全尺寸专业 Studio，而是激发创造欲、易用、轻快明亮的创作伙伴。

下一代界面借鉴浅色留白、作品为中心、上下文工具和图形化能力预览，但不照抄任何参考产品。界面只展示真实可用的能力，不用大量禁用占位项制造“功能很多”的错觉；导入、描摹、预览、设备和加工等关键入口必须一眼可见。

配色方向尚未定稿：暖白底、珊瑚橙主色、青绿辅助色，功能图卡可以使用更丰富的色彩，但不做通体彩虹化。

## 两期规划

只规划两个阶段，避免把 2D、2.5D 和 3D 概念混在一起：

1. **一期：2D CAD/CAM + IoT + AI**。先让用户不依赖 AI 也能完整完成导入、编辑、加工方案、预览、设备下发和状态闭环，再让 AI 调用同一组宿主能力协作完成这些工作。
2. **二期：3D 专项**。覆盖 3D 导入、预览、有限编辑以及相应加工能力。3D 的几何、CAM 和设备能力单独定义；普通二维 G-code 或 2.5D 多遍加工不能表述为三维内雕能力。

## 一期主流程

设备相机是一期主流程的一部分，而不是后续装饰功能：

```text
获取加工床 / 材料照片
  -> 标定并映射到毫米工作坐标
  -> 作为不参与加工的参考背景
  -> 在多个材料或铁片位置放置、缩放、旋转图案 / 文字 / 图片
  -> 固定本次布局与材料位置
  -> 生成并预览同一加工方案
  -> IoT 下发 / 启动
  -> 展示真实状态、进度和结果
```

照片必须关联设备、拍摄时间、工作区和标定信息。材料移动或定位失效后要明确提示重新定位，不能只把照片拉伸铺满画布就宣称能够准确加工。当前 `iot-kit/protocol` 的 camera 领域仍是蓝图/占位，尚未接通；本仓不会在没有协议契约的情况下伪造相机闭环。

主流程先由手动操作跑通，再由 AI 调用完全相同的工程、检查、预览和加工能力驱动。AI 不是产品可用的前置条件。

## AI 与原生能力边界

- 视口旁提供可展开的 chat。用户主动输入文字、附加图片、拍照或按键录音；不持续监听麦克风。
- `mako-core` 是 brain，负责会话与任务循环，不耦合 CAD/CAM 业务。
- 宿主通过 `mako-tools` 提供文件编辑、`check/refresh`、CAD/CAM 和加工等能力。AI 与手动编辑共享同一份工程，可连续交替协作。
- `maker-sdk` 统一原生领域接口：Rust 负责工程、检查刷新及 CAD/CAM 编排；几何、描摹、字体等成熟算法优先复用 C/C++/Rust 库。每项能力先做成熟方案调研和 tradeoff，只有理由充分时才自研。当前这里只记录方向，不创建 SDK 仓库或新增依赖。

## Qt 技术与许可方向

- 优先选择可用于 LGPL 路线的 Qt 模块，以 Qt Quick/QML 自绘并采用动态链接，同时履行所用版本和模块对应的 LGPL 义务。闭源商用可以存在不购买 Qt 商业许可的合规路径，但**不是“只要动态链接就自动合规”**。
- GPL-only 或仅商业许可的模块不得默认混入。具体交付前仍需核对模块许可证、修改披露、替换/重新链接能力、许可证文本和分发方式。
- Qt Quick 3D 不作为二期 3D 视口的默认选型；三维渲染和交互需独立评估。只有出现明确的模块、交付或支持需求后，才把 Qt 商业许可作为替代路线评估。

## 当前 Electron 历史基线

当前仓库仍是 Cavo maker-desktop MVP：Electron + React + PixiJS，覆盖 2D/2.5D 激光工作流。它保留为下一代实现的行为参考和验收证据，目前仍可运行：

```text
导入 SVG / DXF / 位图
  -> 2D 编辑 / 2.5D 深度
  -> LaserJob
  -> 标准 G-code / 通用激光指令
  -> 预览
  -> IoT 下发与真实设备状态闭环
```

当前边界：

- IoT 已有真实链路，不再是 `IDeviceDispatch` 形状桩；相机协议与相机主流程尚未接通。
- 位图描摹主选 VTracer/WASM；`imagetracerjs` 仅在宿主没有提供 VTracer 接口时回退。不使用 GPL 的 potrace 系。
- AI 尚未接通；现有 agent 相关结构不能表述为可用的 AI 功能。
- 2D 布尔/偏移使用 `clipper2-wasm`（Clipper2，WASM，BSL-1.0）。
- 输出标准 G-code，不绑定、不解密 xTool M2 私有格式。
- `.cavo` 包含 manifest、scene、assets、可选 cam job 及 agent 占位数据。
- 主题、双语界面、撤销重做、SVG/DXF/位图导入、CAM/G-code、预览和项目往返已有自动化测试覆盖。

### 运行现有 Electron 版本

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

### 测试现有 Electron 版本

```bash
npm test          # Vitest：core / shell 单测
npm run e2e       # 构建 + Playwright 驱动真 Electron 跑端到端
npm run e2e:only  # 跳过构建，直接跑 e2e
```

E2E 通过 `CAVO_E2E=1` 打开测试缝：跳过原生文件/保存对话框、保存写入临时目录、隔离 `userData`；报告在 `playwright-report/`，机器可读结果在 `test-results/results.json`。

### 现有结构

- `src/core/`：SceneState、Command、undo/redo、几何 IR、导入、CAM、`.cavo`
- `src/render/`：PixiJS 视口与预览
- `src/renderer/`：React 界面、面板组件和 hooks
- `src/shell/`：偏好、主题、i18n 和原生菜单标签
- `src/main/`、`src/preload/`：Electron 主进程与 preload
- `docs/spec/`：各阶段 requirements、design、tasks 和验收证据
