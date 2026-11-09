# maker-desktop · Cavo

maker-desktop 正在以 **Qt 6 + Qt Quick/QML 自绘**重新实现。一期聚焦“社区模板 -> 设备照片定位 -> 多铭牌编辑 -> CAM 预览 -> IoT 加工 -> AI 协作”的真实闭环。

当前状态：

- Qt 6.12.0 原生应用骨架、QML 主壳、批量 Scene Graph 画布和领域状态机已经可构建运行。
- maker-sdk ABI major 1 与 mako-core host-tools 已接入真实动态库；工程 check/save/checkout/refresh、归档导入导出和带 revision 冲突保护的手动/AI 交替均走同一个 maker-sdk handle。IoT App C ABI 与 community MCP 已有 Qt application service adapter。缺少运行配置或上游能力时界面明确显示不可用，不生成假成功。
- 一期产品、Qt 宿主和跨域接缝见 [`docs/spec/qt-nameplate-mvp/README.md`](docs/spec/qt-nameplate-mvp/README.md)。
- maker-desktop 维护的跨端视觉与交互唯一基线见 [`docs/design/ui/视觉与交互准则.md`](docs/design/ui/视觉与交互准则.md)，已确认效果参考源码见 [`docs/design/ui/prototype.html`](docs/design/ui/prototype.html)。
- Electron + React + PixiJS 旧基线已归档到 [`past/v1/`](past/v1/README.md)，不再是仓库根入口。
- 首页与交互骨架重构前的完整旧 Qt 实现已废弃并归档到 [`past/v2/`](past/v2/README.md)，仅供历史参考，不参与当前构建或验收。

## 产品边界

Cavo 是轻快、明亮、以作品为中心的创作伙伴，不靠禁用占位或功能堆砌表达规划。关键入口直接可见，点击与 AI 使用同一工程和同一宿主能力。

一期只做 2D CAD/CAM、设备照片/标定、多材料布局、IoT 和 AI。Qt Quick 3D、WebEngine、三维内雕与桌子装配不进入一期；普通二维 G-code 或 2.5D 多遍加工不能冒充三维能力。

Qt 采用有 LGPLv3 路线的必要模块并动态链接，具体模块、插件、对应源码和分发检查以一期规格与工程准则为准。动态链接本身不等于自动合规。

## 本地构建

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/cavo-studio.app/Contents/MacOS/cavo-studio
```

本地构建默认读取相邻 `maker-sdk` 的 release 动态库，也可用 `CAVO_MAKER_SDK_LIBRARY` 覆盖。真实 IoT 连接需要同时提供 `CAVO_IOT_APP_LIBRARY`、`CAVO_IOT_APP_CONFIG`、`CAVO_IOT_MAIN_TARGET` 和 `CAVO_IOT_CAMERA_TARGET`；真实 AI 会话需要 `CAVO_MAKO_CORE_LIBRARY` 及 mako-core 自己规定的密钥环境变量。社区端点由 `CAVO_COMMUNITY_MCP_URL` 配置，发布时还需要 `CAVO_COMMUNITY_ACCESS_TOKEN`。密钥和短期 URL 不写入工程或仓库。
