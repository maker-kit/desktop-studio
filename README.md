# maker-desktop · Cavo

maker-desktop 正在以 **Qt 6 + Qt Quick/QML 自绘**重新实现。一期聚焦“社区模板 -> 设备照片定位 -> 多铭牌编辑 -> CAM 预览 -> IoT 加工 -> AI 协作”的真实闭环。

当前状态：

- Qt 6.12.0 原生应用骨架、QML 主壳、批量 Scene Graph 画布和领域状态机已经可构建运行。
- maker-sdk ABI major 1 与 mako-core host-tools 已接入真实动态库；工程 check/save/checkout/refresh、归档导入导出和带 revision 冲突保护的手动/AI 交替均走同一个 maker-sdk handle。IoT App C ABI 与 community MCP 已有 Qt application service adapter。缺少运行配置或上游能力时界面明确显示不可用，不生成假成功。
- 一期产品、Qt 宿主和跨域接缝见 [`docs/spec/qt-nameplate-mvp/README.md`](docs/spec/qt-nameplate-mvp/README.md)。
- 三维场景正在继续实施，真实 SDK GLB、节点层级、事务历史及 Filament 视口已接线；玻璃内雕和单板桌的领域流程仍未完成，产品 GPU 渲染尚未验证。当前状态与边界见 [`docs/spec/3d-scenes/README.md`](docs/spec/3d-scenes/README.md)。
- maker-desktop 维护的跨端视觉与交互唯一基线见 [`docs/design/ui/视觉与交互准则.md`](docs/design/ui/视觉与交互准则.md)，已确认效果参考源码见 [`docs/design/ui/prototype.html`](docs/design/ui/prototype.html)。
- Electron + React + PixiJS 旧基线已归档到 [`past/v1/`](past/v1/README.md)，不再是仓库根入口。
- 首页与交互骨架重构前的完整旧 Qt 实现已废弃并归档到 [`past/v2/`](past/v2/README.md)，仅供历史参考，不参与当前构建或验收。

## 产品边界

Cavo 是轻快、明亮、以作品为中心的创作伙伴，不靠禁用占位或功能堆砌表达规划。关键入口直接可见，点击与 AI 使用同一工程和同一宿主能力。

原一期覆盖 2D CAD/CAM、设备照片/标定、多材料布局、IoT 和 AI；当前按已确认原型继续玻璃内雕与单板桌场景。三维渲染使用 Filament 原生 Metal 纹理合成，不引入 Qt Quick 3D、WebEngine 或 native 子窗口。普通二维 G-code 或 2.5D 多遍加工不能冒充三维能力。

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

启用 macOS arm64 三维渲染时，配置阶段额外传入
`-DCAVO_FILAMENT_ROOT=/path/to/filament`，指向已审核的 Filament 1.80.0
官方包解压目录（含 `include`、`lib/arm64` 和 `bin/matc`）。构建会校验固定哈希，
不会自动下载依赖；不配置时仍可构建二维应用，三维视口明确提示渲染不可用。

本地构建默认读取相邻 `maker-sdk` 的 release 动态库，也可用 `CAVO_MAKER_SDK_LIBRARY` 覆盖。真实 IoT 连接需要同时提供 `CAVO_IOT_APP_LIBRARY`、`CAVO_IOT_APP_CONFIG`、`CAVO_IOT_MAIN_TARGET` 和 `CAVO_IOT_CAMERA_TARGET`；真实 AI 会话需要 `CAVO_MAKO_CORE_LIBRARY` 及 mako-core 自己规定的密钥环境变量。社区端点由 `CAVO_COMMUNITY_MCP_URL` 配置，发布时还需要 `CAVO_COMMUNITY_ACCESS_TOKEN`。封面与工程下载复用 `CAVO_IOT_HTTP_URL`、`CAVO_IOT_OWNER_ID` 对象存储配置；进入社区后自动加载公开作品，封面通过下载票据、大小、SHA-256 与 PNG 解码检查后缓存到本机。无封面或失败状态明确显示，图片作品可以浏览，仅有一个有效工程归档的作品才提供本地打开入口。本机演示的 `demo-owner` 是共享资产空间，不代表社区账号身份已绑定。密钥和短期 URL 不写入工程或仓库。
