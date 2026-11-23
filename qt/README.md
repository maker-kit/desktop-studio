# maker-desktop · Cavo · Qt

Qt 实现位于仓库的 `qt/`。本页构建与启动命令从该目录执行；仓库三个入口见 [`../README.md`](../README.md)。共享文档在 `../docs/`，唯一范例源在 `../example/proj/`，不随源码迁移复制。

maker-desktop 正在以 **Qt 6 + Qt Quick/QML 自绘**重新实现。当前演示主流程为“打开或编辑工程 → 调整加工参数 → CAM 预览 → 准备加工 → 虚拟设备进度”，并支持社区模板和 AI 协作。

当前状态：

- Qt 6.12.0 原生应用骨架、QML 主壳、批量 Scene Graph 画布和领域状态机已经可构建运行。
- maker-sdk ABI major 1 与 mako-core host-tools 已接入真实动态库；工程 check/save/checkout/refresh、归档导入导出和带 revision 冲突保护的手动/AI 交替均走同一个 maker-sdk handle。IoT App C ABI 与 community MCP 已有 Qt application service adapter。缺少运行配置或上游能力时界面明确显示不可用，不生成假成功。
- 一期产品、Qt 宿主和跨域接缝见 [`../docs/spec/qt-nameplate-mvp/README.md`](../docs/spec/qt-nameplate-mvp/README.md)。
- 三维场景正在继续实施，真实 SDK GLB、节点层级、事务历史及 Filament 视口已接线；玻璃内雕和单板桌的领域流程仍未完成，产品 GPU 渲染尚未验证。当前状态与边界见 [`../docs/spec/3d-scenes/README.md`](../docs/spec/3d-scenes/README.md)。
- maker-desktop 维护的跨端视觉与交互唯一基线见 [`../docs/design/ui/视觉与交互准则.md`](../docs/design/ui/视觉与交互准则.md)，已确认效果参考源码见 [`../docs/design/ui/prototype.html`](../docs/design/ui/prototype.html)。
- Electron + React + PixiJS 旧基线已归档到 [`../past/v1/`](../past/v1/README.md)，不再是仓库根入口。
- 首页与交互骨架重构前的完整旧 Qt 实现已废弃并归档到 [`../past/v2/`](../past/v2/README.md)，仅供历史参考，不参与当前构建或验收。

## 产品边界

Cavo 是轻快、明亮、以作品为中心的创作伙伴，不靠禁用占位或功能堆砌表达规划。关键入口直接可见，点击与 AI 使用同一工程和同一宿主能力。

原一期覆盖 2D CAD/CAM、设备照片/标定、多材料布局、IoT 和 AI；当前按已确认原型继续玻璃内雕与单板桌场景。三维渲染使用 Filament 原生 Metal 纹理合成，不引入 Qt Quick 3D、WebEngine 或 native 子窗口。普通二维 G-code 或 2.5D 多遍加工不能冒充三维能力。

Qt 采用有 LGPLv3 路线的必要模块并动态链接，具体模块、插件、对应源码和分发检查以一期规格与工程准则为准。动态链接本身不等于自动合规。

## 本地构建

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCAVO_RUNTIME_CONFIG_FILE="$PWD/config/local-demo.json"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/cavo-studio.app/Contents/MacOS/cavo-studio
```

启用 macOS arm64 三维渲染时，配置阶段额外传入
`-DCAVO_FILAMENT_ROOT=/path/to/filament`，指向已审核的 Filament 1.80.0
官方包解压目录（含 `include`、`lib/arm64` 和 `bin/matc`）。构建会校验固定哈希，
不会自动下载依赖；不配置时仍可构建二维应用，三维视口明确提示渲染不可用。

本地构建默认读取 `../../maker-sdk` 的 release 动态库，也可用 `CAVO_MAKER_SDK_LIBRARY` 覆盖。IoT 原生库优先使用 `CAVO_IOT_APP_LIBRARY`，否则读取 bundle 中的动态库。开发预配连接使用 `./run-device-demo.sh`，只配置主设备 App B → A；相机独立可选。账户设备沿下述真实登录入口配置，不要求手填 App 凭据环境变量。AI 默认加载 bundle 中的 mako-core，也可用 `CAVO_MAKO_CORE_LIBRARY` 覆盖运行库路径；模型凭据由应用显式传入，配置入口见下文。

上述本机开发命令显式选择 `config/local-demo.json`，将非敏感配置打入应用资源：社区 MCP 为 `http://127.0.0.1:8082`，对象 HTTP 为 `http://127.0.0.1:8080`，共享资产空间为 `demo-owner`。构建后直接运行二进制即可使用该配置，不依赖启动目录或 shell export。它依赖现有服务或转发已可达，不会启动或重启服务。其他构建默认选择 `config/unconfigured.json`，发布时应显式选择部署配置，不将本机转发地址作为生产默认。

运行时可用 `CAVO_RUNTIME_CONFIG=/absolute/path/runtime.json` 选择同格式配置文件；`CAVO_COMMUNITY_MCP_URL`、`CAVO_IOT_HTTP_URL`、`CAVO_IOT_OWNER_ID` 分别覆盖对应字段，显式空值可禁用。社区封面与工程下载使用同一份对象配置。配置错误和连接失败显示真实错误并提供重试；重试和重新进入社区会重读配置。发布令牌仍仅通过既有 `CAVO_COMMUNITY_ACCESS_TOKEN` 环境凭证传入，不从配置文件读取。

进入社区后自动分页加载公开作品，封面通过下载票据、大小、SHA-256 和 PNG/JPEG 解码检查后缓存到本机。无封面保持缺失，图片作品可以浏览，仅有一个有效工程归档的作品才提供本地打开入口。本机演示的 `demo-owner` 不代表社区账号身份已绑定。密钥和短期 URL 不写入工程或仓库。

## AI 助手

在“设置 → AI 模型”填写 Base URL、API Key 和模型 ID；可读取可用模型，也可手动填写模型 ID。macOS 应用独立配置保存在 `~/Library/Preferences/Cavo/Cavo Studio/mako.config.json`，使用 `schema_version: 1` 和 `base_url`、`api_key`、`model`、`image_support` 字段。应用只允许当前用户读写配置文件，Key 通过显式内存凭证接口交给 mako-core，不依赖 Codex 的模型配置或进程密钥环境变量。

启动时会读取已保存配置并尝试加载模型列表；列表不可用时仍可使用手填模型。聊天输入框旁的模型选择与设置共用同一配置，切换模型保留草稿和对话历史，下次发送时生效。每次发送会重新读取配置；缺少模型或配置无效时保留输入，成功受理后清空当前草稿，回复期间显示流式内容与处理状态。

普通聊天由模型直接回答，系统提示不要求先巡检工程或 CAM。默认 `mako__project__scene` 返回对象稳定 ID、可编辑文字、变换和尺寸等场景语义，大段字形和路径轮廓以大小、哈希与局部包围盒代替，短路径保留原文；重复生成参数仅保留一份。精确几何使用同一工具的 `detail:true` 获取原始 SDK 快照，大结果经 Core 已有详情引用和 `detail_get` 按预算读取。`mako__studio__status` 不重复 CAM、设备和设计参数，分别由对应工具读取；编辑结果保留变更后的设计和 CAM 失效状态，不再附带整段 CAM 上下文。

上下文超限后可点“开启新对话”：新模型会话不继承旧上下文，聊天区清空，当前工程与草稿保留，旧 TaskMemo 记录仍留在本地。此操作不会自动重试或调用模型。当前集成的 Core `9b1f8db` 仍存在四项读取后协议预算不足和同会话超大历史阻塞；场景精简和新对话恢复不代表通用上下文故障已修复。大详情分页也仍受其预算限制，后续 Core 新 release 单独集成。

二维铭牌最短链：新建二维工程，在 AI 助手输入要求添加的文字，生成后可继续用手动编辑或 AI 修改同一个 SDK 对象；“生成加工预览”直接使用当前图形和文字，可离线执行，无需材料或摆放确认。AI 的工程修改和 CAM 使用同一套 maker-sdk；设备启动仍由用户在原有启动确认中完成。

2026-11-19 本地集成使用 mako-core `9b1f8dbc45c3c39947872754848c50c18b2274be` release，SHA-256 为 `70473aad34af7c0c9e2a2d820416a84173b3fb17c01595bce378d161f9d337a5`，包含并发详情读取的预算恢复修复。构建会随原生运行库变化重新生成 `build/runtime-manifest.txt` 并重新链接、更新应用 bundle；以该清单和 bundle 内实际库哈希核对本机构建版本。模型配置文件独立于应用构建，仍保留在原位置。

## 账户设备体验（macOS）

直接运行已构建应用，首页左侧“设备”或工程顶栏“设备”打开账户设备面板：登录已有 User 账号后自动显示“我的设备”，已有绑定直接点“选择连接”，无需再次填写 ID/PIN。只有首次添加未绑定设备才输入设备 ID 和八位 PIN 并确认认领。已绑定设备通过现有客户端授权接口授予本机客户端访问；该接口需由 Cloud 部署当前 onboarding 版本。Cloud 在线与 Desktop 已连接分别显示，设备作业/位置两份权威快照齐全后才就绪。

`local-demo` profile 的 User MCP 使用本机转发 `8081`，IoT 管理面使用 `8080`；可通过 `CAVO_USER_MCP_URL` 与 `CAVO_DEVICE_API_ORIGIN` 覆盖。账户文件票据使用真实 JWT Bearer，不用开发 owner header 代替登录。普通模式将 JWT 与本机 App ID/secret 分项保存到系统钥匙串，不保存账号密码；登录项写入后须回读比对成功，不能只凭写入返回成功认定已保存。启动时读取候选登录并经 User 服务校验，校验通过后显示已绑定列表；设备身份仅在连接时读取，不自动恢复加工。

当前开发应用使用 ad-hoc 签名，重新构建后可能无法读取旧钥匙串条目；正常持久化故障尚未修复，不能将临时模式或同一二进制的重启测试当作跨构建修复完成。发生钥匙串错误时可显式选择“继续本次演示（不保存）”，已有有效登录会沿用，凭据只留在本次进程内存，退出后丢失；“退出本次演示”恢复普通模式。此入口只作应急使用。

粘贴真实 `cavo://device-claim/v1` 连接码可校验可信 Cloud 并预填认领；当前不提供二维码图片/摄像头解码。局域网地址入口明确尚未连接，完整 mDNS/LAN 直连仍待 IoT SDK 契约；开发预配设备可单独切换，不混入账户设备列表。进入二维工程后，右侧“加工”调整参数，点“加工预览”直接预览当前工程内容，离线也可使用。连接虚拟设备后点“准备加工”，自动生成、上传、下载、装载并回零，在原有启动确认中确认后查看设备进度；无需添加材料、照片定位或确认摆放位置。
