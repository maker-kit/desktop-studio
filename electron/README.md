# Cavo Electron Desktop

本目录是同一 Desktop 仓库中的 Electron 实现，唯一生产写入方为 maker-desktop-electron-gpt 会话。共享视觉规范读取 ../docs/design/ui/，范例读取 ../example/proj/；不复制 CAD/CAM、字体塑形、mesh、采样或 Agent 引擎。

2026-11-30 开始共享渲染迁移，尚未宣称二维或双后端验收完成。采用精确 `three@0.187.0`（官方 npm、MIT、无 runtime 传递依赖），由总架构核验并安装，依赖与锁文件一起提交；本地静态模块与 MIT 声明随包提供，不依赖 CDN。`renderer/rendering/` 只收浏览器 canvas 与资产端口，不引用 Electron/Node，也不写工程；Desktop 负责协议资源路由与 SDK 资产读取，PWA 由其唯一负责人从同一源码锁打包。当前正式 3D 和 SDK CAM 路径预览共用 WebGPURenderer 的 WebGPU 优先/WebGL2 内建回退，保留 SDK cavomesh、点资产与板面绑定。CAM 按加工样式合批并保留原始流顺序的比例截断，正交相机只更新显示状态。旧二维 Canvas2D 主编辑器和板面临时栅格适配仍在，必须等 SDK 正式几何合同后替换，不计为完整二维迁移。

最小资源模型为单一 GPU canvas/context、一个 renderer，2D 正交 y-down 与 3D 透视/必要正交各自保留 scene/camera；互斥视图切换只激活一个，后续分屏也应使用同 canvas viewport/scissor。DPR 上限 2，按实际 CSS 尺寸 resize；隐藏/闲置视图暂停提交。GPU 资源归该 runtime，视图只 retain/release 自己的缓存引用，绝不声称跨独立 context 共享 buffer。丢失后以保留的只读 typed array 重建，释放 view 不写 SDK。几何缓存以工程 id/epoch/候选身份和不可变 assetHash 为键，变换/选中/相机不进入几何键；后续二维再加入对象 geometryVersion/公差档位。当前几何预算 256 MiB，未引用资源按 LRU 淘汰；点/线批次最多 65536 primitive/chunk，禁止逐段 Object3D。屏幕粗线使用正式 LineSegments2 + Line2NodeMaterial，点用两后端共有的一像素 primitive；未复制 shader/三角化算法。

SDK 最小缺口已交总架构转唯一实施方：输入选定 object IDs/sourceRevision/离散公差档位；输出局部 mm 三角形 position/index 缓冲、轮廓点/contour ranges、对象及 border/content 映射、bounds/fillRule、独立 geometryVersion/几何 hash、公差与 glyph/asset 依赖版本，明确 byte offset/count/type/endianness 和 reader/stale/释放语义。对象 transform、可见性和样式与几何版本分离；开放曲线允许只有轮廓。SDK 负责非零/evenOdd、孔洞、自交与字形，Native/WASM 同 schema；宿主不把相机/缩放写回 SDK，不用 Path2D 或 JS 三角化替代正式输出。API 名称以 SDK 最终合同为准，当前没有伪造该接口。

2026-11-30 渲染检查：`node --test tests/rendering.test.mjs` 的 4 项检查覆盖共享 retain/release、关闭后异步资产失效、预算/批次/局部更新与正式 CAM min/max 边界适配。110 个 JS 文件语法及 importmap CSP 摘要核对通过。隐藏生产 `ui:check` 覆盖六组尺寸/主题、真实 SDK/Core 盒子候选/拒绝/Apply、同 Chat 编辑、板面文字/3D、爆炸/装配、保存重开、GPU CAM 共用同一 canvas 与虚拟设备 Prepare/Start/Stop；该检查不代表最终视觉验收。扩展 `smoke` 已经过点序、CAM 比例、照片背景与设备流程，随后在未改动的 GLB 导入用例失败；当前实际动态库返回 `scene3d.gltfImport=false`、`gltfImportModes=[]`，独立 `tests/models.test.mjs` 同样失败，因此不记录全量 smoke 通过，也不更改 SDK 能力声明。隐藏设备替身为连续作业提供独立 ID，并先发布新作业快照再确认下载，避免沿用旧作业停止终态。

`npm run render:check` 使用独立临时 userData、隐藏 offscreen 800×600/DPR 1，在 Apple M1、Electron 37.10.3/Chromium 138 上串行测量。每类 100 万 primitive、16 chunks、17 次 draw（含输出 pass），预热 15 帧后记录 60 个 rAF 样本；CPU 提交耗时与 GPU 完成 fence 分开，以下完成耗时包含等待，不是可见窗口 FPS。WebGPU 首选、真实 adapter 初始化拒绝后的 WebGL2 回退、设备销毁/WebGL context loss 后保留数据重建均通过。SRGB/NoToneMapping 输出使用 UnsignedByte 缓冲；Windows 与 PWA 集成尚未验证。

| 后端 / 数据 | 首帧上传与完成 ms | 首帧几何 bytes | GPU 完成 P50 / P95 ms | CPU 提交 P50 / P95 ms |
| --- | ---: | ---: | ---: | ---: |
| WebGPU / 百万线段 | 45.2 | 24,003,136 | 11.6 / 12.7 | 0.6 / 0.9 |
| WebGPU / 百万点 | 74.6 | 12,000,000 | 8.0 / 8.8 | 0.6 / 1.1 |
| WebGL2 / 百万线段 | 77.8 | 24,003,136 | 17.8 / 22.8 | 1.0 / 1.5 |
| WebGL2 / 百万点 | 58.0 | 12,000,000 | 12.7 / 13.4 | 0.5 / 0.9 |

WebGL2 百万粗线 P95 仍超过 16.7ms，未达到该性能目标。实际 buffer API 观察到相机/材质变化均为 0 几何上传；单线段更新 24 B、单点更新 12 B。释放数据后 renderer.info 的几何/纹理内存分别回到 WebGPU 3,843,115 B、WebGL2 3,843,713 B 基线，基线是保留的 renderer 输出资源；没有把 CPU 提交时间或 offscreen rAF 间隔称作 GPU 帧率。当前 CPU 资产 256 MiB、解码图片 128 MiB 上限，临时板面纹理逐项释放但尚无独立累计预算，正式二维几何仍待 SDK 合同。

2026-11-23：用户实际启动后指出界面与 Qt / v2 原型明显不一致，本轮 UI 验收未通过。之前的功能回归不能作为外观对齐结论，也不能据功能入口清单宣称整体交付完成。本批按唯一共享原型重排生产界面，并保留实际 SDK/Core/IoT 链路；具体修改和已做检查见下文。真实设备加工、付费模型、签名分发、跨平台和最终用户视觉验收仍未进行。

## 运行

Node >=22，固定 Electron **37.10.3**（MIT）与 three **0.187.0**（MIT）；当前使用 WebGPURenderer 双后端与待迁移的 Canvas2D 编辑器。Node-API v8 薄桥动态加载 Maker SDK、Mako Core、IoT App 正式 C ABI，原生句柄留在 utilityProcess。

```sh
cd /Users/qy/code/my-github/xt-line/maker-kit/desktop-studio/electron
node scripts/build-native.mjs
npm ci
npm start
```

录制演示可显式使用独立的持久应用数据目录：

```sh
CAVO_ELECTRON_PROFILE_DIR=/Users/qy/Library/Application\ Support/CavoElectronDemo npm start
```

该目录要求绝对路径，模型安全凭据、账户/App 身份、最近工程和作业恢复记录均按 profile 隔离；首次需通过正式设置配置模型并登录账户，不复制 Qt 或其他 profile 的凭据。默认仍使用 `CavoElectron`。正常启动以 Electron 单实例锁防止两个进程同时写同一 profile；重复启动唤回该 profile 的原窗口。所有隐藏检查继续使用随机临时目录，忽略此环境变量。

真实桌面演示使用上述普通启动，不带 `--cavo-*-check`：设置 → AI 模型填写已授权 Base URL/Key，获取目录并选择模型后保存；Key 由此 profile 的主进程 safeStorage 加密保存，设置只保存引用。我的 → 我的账户正式登录 → 我的设备刷新并选择已授权设备，连接时由本端生成 `electron-` 独立身份并走正式 enrollment。默认开发服务配置已指向 User 8081、Community 8082、IoT/对象票据 8080；可在我的 → 高级 → 服务配置核对。持久演示保持“仅本次会话”未选中，账户和独立 App 身份写入同一加密存储；恢复既有账户需主动选择“恢复已保存登录”。

随后从首页提出活动盖指接盒需求，Preview/Apply 后在同一 Chat 把宽度改为 320 mm，选前板添加并修改同一文字为 `MY MAKER BOX`，手动调整后展示 3D/爆炸/装配/整盒排版。回到所选前板 → 编辑板面 → 加工 → 生成加工预览 → 准备加工 → 唯一“确认启动”。这条普通入口不注入模型、HTTP 或设备替身，继续使用正式 Core、SDK、账户、OSS 和 native MQTT；应用与虚拟设备面板应核对同一 runtime/job 的权威进度与终态。`chain:check`/`ui:check` 仍是隔离替身回归，不能替代该真实链路的验收或录制结论。完成模型与设备授权配置前，本段只说明产品入口，不代表真实整链已经通过。

固定依赖已有正式 npm registry 生成的 package-lock.json，记录 Electron 37.10.3 的 tarball integrity 及全部包解析。本目录已独立安装并通过官方包内 checksums 校验运行时，准确包/缓存路径、摘要和声明见 docs/runtime-provenance.json。未拼装、复制或软链其他应用的 node_modules。开发也可显式使用本机已核实的 37.10.3 运行时：

```sh
CAVO_ELECTRON_BINARY=/Users/qy/code/my-github/xt-line/mako-kit/mako-desktop/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron npm start
```

入口拒绝其他运行时版本。此路径的 package metadata 与隐藏运行返回值均为 37.10.3，不声称存在 45.1.0 缓存。打包应保留 Electron/Chromium/Node 第三方声明；依赖分发审核尚未完成。

默认库来自 xt-line 下 maker-kit/maker-sdk、mako-kit/mako-core、iot-kit/sdk 的 target/release macOS 动态库。其他平台运行库路径及打包尚需接线。字体只读复用 SDK 已批准 NotoSansCJKsc-Regular.otf 与 licenses/NOTO-OFL-1.1.txt。现有 Lucide SVG 只读复用 Qt 已核实资源及 LICENSE.lucide；少数简单图标为本目录原创矢量路径。

## 当前实现

- 主壳、首页范例与最近工程、多工程 Tab、2D 与 WebGL2 mesh、整体/排版/爆炸/装配/局部板面视图、紧凑右侧 Chat 和编辑/加工检查器。每工程独立 Chat 与草稿；首页一次提交进入画布并发送一次。13 套主题，Light/Dark 偏好分别保存，默认 laser。
- SDK 独立候选在中央画布只读预览，显式 Apply 或拒绝。Apply 新建独立工程并通过 Core export/load 继承完整会话；来源不改动。冻结身份、epoch、revision，过期及重复 Apply 拒绝。
- 工程菜单接通创建、重命名、系统选择器打开、范例独立副本、保存、checkout/检查/带 token 刷新、归档导出/导入；SDK checkpoint 与宿主事务历史串联撤销/重做。
- 整窗关闭提供保存全部/放弃/取消，确认绑定全部工程身份与版本，保存失败保留窗口；AI、工程任务和设备未确认终态阻止关闭。SDK 任务释放前保持工程只读，不能通过取消后 busy 复位继续写入或释放工程句柄。
- SDK 字体导入/塑形、文字编辑、图片导入/描摹、基本路径、变换与删除确认、规则盒/单板桌参数编辑、GLB 导入与 SDK mesh 采样入口。板面使用正式 y-down frame，精确识别旧 frame，不猜自定义绑定、不自动保存迁移。
- 最近工程支持完整列表、移除记录和失联目录重新定位，识别正式 HEAD 与旧格式，移除记录不删工程文件。模型支持显式严格/仅几何导入、SDK 外观省略警告、等比宽度与 X/Y/Z 旋转、可撤销子树删除；含表面加工内容的删除由 SDK 拒绝。社区模型素材使用同一导入服务，按详情 hash 核对后独立保存，失败保留原工程。
- 二维 Shift 多选、框选、全选、整体拖动、对齐/等间距、复制和批量删除；浏览器显示边界只用于交互，所有确认修改统一提交 SDK 原子事务，一次撤销恢复整组。板面复制保留正式绑定，删除最后一个对象移除空绑定，AI 冻结整个选区。
- 可编辑手绘源、压力笔画、橡皮擦、笔画撤销/重做与透明 PNG；源和派生图由 SDK 资产事务保存，更新保留对象变换与图片设置，可撤销。关闭保留会话内草稿，生成失败不丢草稿。
- 玻璃点集材料范围/边距持久化、模型位置/缩放/旋转、SDK 点序计划与 CBOR reader，三维点序比例和 Z 切片。严格核验工程版本、setup、点资产和计划；越界由 SDK 明确失败。玻璃始终为软件预览，无设备作业。
- 规则孔阵列、分隔板和板材排版参数表单；图片裁剪/亮度/对比度/Gamma/灰度/反色与加工意图，SDK 描摹只读预览后显式加入、一次撤销。图案与六类 SDK 边框只读复用 Qt 现有目录。AI 语义场景摘要省略轮廓/字形，冻结提交时选区；前板局部编辑不能修改其他孔或整盒尺寸。
- SDK CAM 表面/整盒排版/铭牌计划及中央 Canvas2D 刀路查看，直接读取 SDK CBOR 路径、栅格和 router 深度批次，软件比例控制不代表设备进度；核验 revision、planHash、机型、坐标系、批次完整性和审计对象。所选板面雕刻与整盒 sheet-layout 分别读取正式虚拟 JobArtifact，不互相替代；桌 router 仍为软件预览。模型 done 先核对执行结果，宿主工具排空后才结束回合；Stop/deadline 保留已确认修改事实。
- renderer sandbox/contextIsolation 开、nodeIntegration 关；CSP 禁止 renderer 网络，原生选择器限定文件入口，IPC 固定白名单，不暴露任意 FS、native 方法或 exec。独立 userData，不占用 Qt 身份。API Key 通过主进程 safeStorage 加密保存，仅在宿主运行内存中解密，不进入明文设置或 renderer 回包。
- 账户 MCP 登录/注册/服务校验恢复，独立 Electron App 身份、账户设备/认领/授权、社区分页/详情/独立工程导入与发布。真实 SDK 归档和 PNG 封面通过短期 OSS 票据传输，校验大小/SHA256，账号 bearer 不转发对象 URL。Electron safeStorage 仅保存加密凭据；不可用时明确失败，可显式选择仅本次会话，不借用 Qt 凭据。
- 隔离宿主通过正式 IoT App ABI 连接；真实 SDK 作业→OSS→设备下载/装载/回零→唯一用户确认→权威运行/停止/终态。冻结工程身份、epoch/revision、planHash、作业 hash/size、device/runtime/job；双快照、分域 sequence、退休 runtime 和重复启动保护。ACK 不视为完成，超时/断线/归属冲突保留 unknown 与工程锁，恢复只观察不重放。板面雕刻要求正式 SDK 原始摘要/机型/局部毫米坐标元数据及 surfacePlacement，设备权威状态必须明确 simulated；桌 router/玻璃与所有物理机下发仍拒绝。
- 设备照片和材料定位已接编辑面板：读取云端 main-camera 绑定，同一 App principal 的独立相机句柄，JPEG PUT 票据→权威 ready→云端登记→GET/大小/hash/实际图像尺寸核验→SDK 非加工背景资产。照片、标定、摆放与运行时身份随工程保存；明确固定布局后才能使用照片定位生成 CAM，移动、照片变化、断线或加工终态使锁和计划失效。标定矩阵直接映射毫米坐标，绝不铺满拉伸后宣称已标定。当前接通 device_rectified 仿射标定；client rectification、透视标定及未声明坐标轴的真机 profile 明确失败。
- 设备命令发出前原子持久化工程/计划/产物摘要、device/runtime/job 与账户/App 身份，不写入密钥或下载 URL。进程重启保留 unknown 锁，通过账户页面恢复原安全凭据与原作业观察；不会重放下载、装载、回零或启动。双快照核验到同一原作业后，用户可明确请求一次停止，权威终态才解锁。旧照片的权威会话随进程或加工变化失效，重启必须重新拍照。
- 对齐 Qt 已有的旧准备处理：同一进程中，仅模拟设备 runtime 已变化、旧准备从未发出启动、工程/产物仍匹配且新双快照非活动时，允许用户显式放弃本地旧准备。确认绑定 preparation/runtime/两域 sequence，状态明确为 abandoned，绝不伪造 cancelled/finished 或自动重放；之后重新准备和显式启动仍分开执行。

## 检查

```sh
node scripts/check.mjs
node --test tests/*.test.mjs
npm run ui:check
npm run chain:check
npm run routing:check
npm run smoke
```

真实 SDK 测试覆盖来源不变、Apply/reject/stale/重复保护、路径撤销重做、板面中文塑形与绑定、资产历史、表面预览、整盒切割 plan/job reader、保存及归档重开。真实 Core 测试仅用 127.0.0.1 随机端口的固定 SSE 服务，验证生成候选、Apply 继承会话及继续文字修改；不是付费模型能力测试。沙箱禁止本地 listen 时需要允许本地回环通信。

--cavo-smoke 使用临时 userData 与隐藏 offscreen 窗口，不显示或激活用户窗口、不截图。实际 Electron 37.10.3 已从生产首页提交，经过真实 Core + localhost 模型替身生成候选、拒绝再生成、Apply 继承同 Chat、规则参数/孔/板面文字编辑、撤销重做、整体/局部二维/排版/装配/爆炸切换、保存关闭与首页最近工程重开、SDK CAM 画布及真实 Stop 排空。另已验证 renderer 无 Node、IPC 白名单、utilityProcess 内 SDK 编辑、Canvas2D 对齐/撤销与刀路、WebGL2 点序、相机 JPEG 解码及标定背景和 CAM 排除背景。相机/云使用固定内存服务和仓内正式模拟 JPEG；普通启动不加载替身。macOS 默认执行沙箱会在 RegisterApplication 处 SIGABRT，需正常桌面进程权限运行隐藏检查；未据此宣称 GPU 真机验收。

## 剩余范围

| 状态 | 收口内容 |
| --- | --- |
| 已实现并接生产 UI | 上述编辑、候选、CAM、账户社区设备、照片与材料定位；隐藏 Electron 37.10.3 已实际运行，用户可用本目录 npm start 交互启动，尚未进行用户验收 |
| 已实现且本轮接通入口 | 工程菜单、checkout/检查/刷新、归档导入导出、最近工程管理、模型导入/三轴变换/子树删除撤销、社区模型素材独立保存；生产页面隐藏运行通过 |
| 已实现且本轮接通入口 | 账户页面原作业恢复观察/明确停止；真实 SDK 作业的宿主重建测试通过，普通主线隐藏 Electron 运行通过 |
| 本批未做的交互验收 | 用户尚未体验本批界面；系统文件选择器未在隐藏检查中打开。功能入口已接通不等于视觉验收通过 |
| 当前契约未提供 | 进程在下载 ACK 前退出而没有 job ID 时，device.job.state 不含产物 hash 关联字段；保持 unknown，不猜测归属，不重放命令。仅本次会话凭据不支持重启后恢复原 App 身份 |
| 已知能力边界 | 板面雕刻已接正式虚拟 JobArtifact；桌 router、玻璃仅软件预览。物理 profile、工装/焦点/限位标定及真机加工未验证；相机透视/客户端校正不在当前接通能力中 |

账户/OSS/设备测试使用固定内存 HTTP 与权威事件；隐藏生产页面已实际运行登录、设备连接、准备下载/装载/回零、唯一显式启动确认、权威进度与停止终态，不代表真实服务、钥匙串授权或设备验收。真实网络与设备需在允许的独立环境另行验证。签名打包分发尚未验证，不作为已有可交互开发入口的替代说法。

上述功能状态以当前 Qt 实际代码与同一份 SDK 契约为基线；隐藏运行和替身通过不代表用户验收、真实设备或完整视觉一致性验收。

## 本轮 UI 修复与检查

用户反馈的旧版差异包括：48px 斜体两色问候和额外大标题、满宽输入与图标作品块、52px 一级栏、带间隙的圆角工作区、缺少按需创作二级面板、整个品牌词着色，以及短工具统一弹窗。已撤回将旧版视作 UI 完成的表述。

本批生产入口改为顶部新建/打开、居中 30px 手写逐字彩色问候、14px 问题、720px 上限 / 148px 最小高度输入卡、横向最近工程及 5:7 范例卡。封面只读共享范例/当前工程真实封面；缺失时显示“暂无封面”，不拷贝原型示例内容。

工作区使用 44px 顶栏、64px 一级栏、按需 244px 图形面板、中央画布、236px 编辑/加工检查器和按需助手，无外围圆角间隙。最小窗口宽度 1144px 对应左右同时展开时 320px 最小画布与 280px 最小助手；助手默认 320px、上限 560px，按实际剩余空间收窄，键盘/拖动/取消/双击复位和宽度偏好已接通。工程 Tab、品牌单色 v、Light/Dark 中性色和水平主动作渐变沿共享语义。

图案/边框在整高二级面板，图片/文字用轻菜单；文字创建及双击编辑用画布内临时输入层，确认仍由 SDK 塑形。编辑以选中对象为先；材料/相机收在加工折叠组，画布保留真实标尺、工具分组、对象尺寸摘要和材料/照片状态。候选仍在中央只读预览并显示 Apply/拒绝，隐藏编辑检查器。首页全局 Chat 和工程 Chat 各自保留草稿/展开状态；气泡、复制/引用、安全语义 Markdown、真实进行中三点与终态停止均已接线。设置使用轻面板，模型配置单独弹窗；社区使用主区域页面，账户/设备/服务配置使用分栏弹窗。

`npm run ui:check` 在隔离隐藏 Electron 37.10.3 中读取原型生产模板，以相同 viewport / laser 主题量测。1440×900、1536×864、1144×700 的 Light/Dark 六组检查覆盖：首页字号/字体/输入卡尺寸与构图、主题中性色、作品比例、两侧面板占宽与无重叠、独立关闭、44px 面板头、助手宽度/键盘/偏好、工程独立草稿、设置、安全 Markdown、画布内文字与真实 SDK 3D。候选位置与只读、Chat 密度/复制替身/引用/三点真实终态，以及真实 Core + localhost 模型替身的拒绝/Apply/连续编辑/保存重开/CAM/Stop 均在生产页面定向回归。测试不会读写用户剪贴板或显示窗口，不截图、录屏或以图像取证。

这些是 DOM/样式/交互与正式功能检查；未做逐像素图像比较、真实系统文件选择器、用户肉眼体验、付费模型或真机加工验收。画布内文字输入过程使用浏览器编辑控件，确认结果使用 SDK 字形；未声称输入中每个字形与 Qt 完全相同。

当前验收集中规则收纳盒主链。首页建议采用当前 Qt 的收纳盒/单板桌两条文案，盒子优先；70ms 逐字、完整后停 2 秒，完整建议与显示前缀独立保存。空提交只填入完整建议，再次非空提交才创建工程；输入、IME、页面隐藏暂停，清空恢复，离页释放 timer/listener，reduced-motion 显示完整句子。保留桌建议文案不表示本批扩展桌业务。

非空提交在任何原生/模型 await 之前显示空创作区及同一 Chat；真实工程创建成功后复用已记录的需求和助手回合，避免 Enter/点击重复创建或发送。初始化失败保留原始错误与草稿，可从同一 Chat 重试；缺模型配置也保留在工作区，不返回首页或伪造候选。

`npm run chain:check` 是本主链的独立隐藏入口，避免为首页修复重复全量领域回归。Electron 37.10.3 生产页实际首页事件检查轮播跨条、空提交、IME/229/ShiftEnter、重复提交、初始化失败重试及缺配置草稿。主进程测试门控阻止首次模型响应，直接核对响应前画布/同 Chat/唯一需求已存在；其后真实 SDK/Core + localhost 固定 SSE 替身经过独立候选拒绝/再生/Apply、同工程同节点改盒宽、选前板加 MAKE ROOM、同对象文字续改、局部 2D/3D/整盒排版、撤销重做、保存关闭重开、CAM 软件预览与 Stop 排空。测试观察真实 Canvas2D 路径和 WebGL mesh/板面纹理绘制调用，核对前板 world U=+X、V=-Z、N=-Y，不读取像素或截图。初始化错误为主进程测试注入；普通启动不加载门控。用户视觉/交互体验、真实模型及设备仍未验收，不据替身结果宣称整条产品主链或 Qt/原型视觉已全部验收。

本次按 `8b793f3` 只读 review 的生命周期探针复现并修复两项 P1 和一项 P2。Core context 绑定已打开工程的 id/epoch；明确关闭会先核终态并释放 Core，再释放 Maker。未关闭的 Tab 与 Apply 继续同一可见会话；关闭同路径重开或应用重启，没有可见历史恢复时一律新 taskdir/操作缓存。历史 Core 目录与工程内容不删除，不再按 `active.json` 暗续旧历史。新对话先 cancel/drain 当前回合，再失效未采纳候选并清除当前预览/旧摘要；后续候选以独占归属替代旧候选，旧卡标过期且宿主 Apply 拒绝。候选期只保留实际适应、旋转/缩放和决策，正式排版/爆炸/装配命令由宿主拒绝；原工程视图、几何、绑定与 HEAD 保持。

`tests/conversations.test.mjs` 使用正式 Core/Maker 检查关闭、重开、重启的会话目录/缓存隔离、原历史目录保留、Apply/切 Tab 的继承及真实取消排空；`tests/workspace.test.mjs` 检查同源替代及候选视图边界。`chain:check` 新增生产 UI 开新对话撤预览、同一 Core 回合 A/B 候选旧卡过期、旧 Apply 拒绝、Apply 后返回原草稿、切 Tab、同 root 保存关闭重开首轮模型上下文、保存绑定/HEAD、新对话停止流式回合等检查。此处为真实隐藏 Electron 37.10.3 + SDK/Core + localhost 模型替身运行，未验证真实模型/设备或用户视觉体验。

P3 行距待量测：当前 Web 正文 computed line-height 为 17.4px；最新 Qt 115% 基于其实际字体行高，尚未做同字体/同文本的 Qt 量测。已移除将 17.4px 常数作为 Qt 视觉对齐通过条件的断言，仅保留紧凑字号/内距检查和实际量测值，不以 v2 的旧 1.45 数值代替本项验收。

## Auto 模型路由（2026-11-24）

Chat 原模型下拉以 Auto 为首项，无有效偏好默认 Auto，旧手动选择继续保留。设置保存 Auto、显式候选能力与 context_profile，超过 128K 的窗口按现有上限截断。模型设置只保留 Base URL、Key、获取模型列表、Auto/模型选择与保存；连接有效后自动发现，目录不可用时才展开手填 ID 备用入口。能力、容量与 context_profile 由宿主读取，网关列表没有声明时保持未知，不按名称推测，也不要求用户填写工具能力或 Token 数。Key 使用主进程现有 safeStorage 加密，设置只记录无密钥偏好与随机凭据引用；宿主启动后自动恢复连接、手动/Auto 选择及目录缓存，无需云登录或再次填写。宿主配置写入本身不请求网关；设置页使用未保存的地址/Key 先自动发现（也可主动刷新），显式保存后才更新运行配置。已有有效连接可从 Chat 刷新。

模型选择、连接与候选写入成功后才更新应用偏好；写入失败保留原配置和草稿。刷新不覆盖当前 Auto/手动选择，未返回的手动 ID、空列表和读取失败均保留原有列表。连接变更使旧网关候选和在途结果失效；配置响应带宿主修订号，较旧响应不能回写新选择。进行中的 Core 回合冻结发送时配置，选择或设置变更仅用于下一轮，保持同一可见 Chat、消息、草稿及停止机制。每轮真实 routing.mode=auto/requires/candidates 交给 Core；宿主不实现模型轮询切换或工具重放，不发送 model=auto。实际模型和切换说明位于助手消息紧凑状态区，来自 model_route/model_usage；三点继续只表示活跃状态，模型完成仍不等于工程修改成功。

实际检查：`tests/routing.test.mjs` 使用正式 Core/Maker 与 localhost 网关，触发首模型 503→备用模型成功，核对未知/仅图像模型不被 Auto 请求、成功文字恰好写入一次、model_usage 记录实际模型、运行中改设置不影响当前回合、下一轮手动模型保持同一 Core 历史、失败写入不改偏好、重启保留手动偏好且不落 Key。契约测试覆盖旧连接响应丢弃与 context_profile 上限。`npm run routing:check` 已在隐藏 offscreen Electron 37.10.3 的生产首页、设置和 Chat 事件路径实际运行，覆盖 Auto 默认/首项、设置草稿自动发现/主动刷新、同轮冻结、真实切换显示、多行草稿、下一轮手动选择、目录容量保留、空列表/失败刷新保留。`chain:check` 同批定向回归通过候选拒绝/Apply、同 Chat 盒参数与前板文字、2D/3D/排版、保存重开、CAM 软件预览及 Stop 排空。普通交互入口仍为本目录 `npm start`；本批没有更新或重启用户现有窗口，没有调用付费模型或真实设备。用户视觉验收与上文 P3 Qt 实际行距量测仍未完成，替身运行不代表真实网关/设备验收。

## 规则盒 3D 主链修复（2026-11-24）

Electron 的中央 3D 已使用正式 SDK mesh、节点变换和 surfaceBindings，经 WebGL2 绘制；前板 SDK 文字轮廓在局部 2D 与 3D 板面共用绑定。规则盒软件主链不依赖相机或物理设备。本批对照 Qt/v2 修复了两个实际差异：爆炸程度 0 不再被宿主改为 50%，切换视图保留已确认程度；装配从真实 SDK 部件元数据生成有限步骤、名称和可见节点，按有无隔板/盖板裁定，不再固定六档。下沿控件显示爆炸百分比或装配前后步。拖动只更新视口暂态，完成后确认宿主视图，取消恢复确认值；视图请求核对捕获的工程身份与版本。视图与选择变化复用已上传板面纹理，只更新显示变换；真实资产或工程版本变化仍重建相应纹理。

本批 `tests/workspace.test.mjs` 使用正式 SDK 检查 0、设定保留、装配上限、非法参数/过期身份拒绝和原工程内容不变。`npm run chain:check` 已在隐藏 Electron 37.10.3 + 正式 Core/Maker + localhost 模型替身中从首页事件跑过独立候选 3D、拒绝/Apply、同 Chat 改尺寸、前板 MAKE ROOM/同对象续改、局部 2D/3D、爆炸、逐步装配、整板排版、保存关闭重开及 CAM 软件预览。新增验证读取真实 WebGL draw 调用的矩阵与数量，确认爆炸 0 还原 SDK 变换、拖动不提前写宿主、取消还原、装配逐步绘制部件/文字、查看不改 revision/HEAD/几何且不重传纹理；没有截图或读取像素。软件链路已实际隐藏运行，最终用户视觉体验、真实模型及物理加工仍未验收。

更新准备：源代码仍在普通 main，交互入口为本目录 `npm start`，无需重建未改动的原生库。只读进程检查发现现有普通实例早于本批提交启动；本轮没有刷新、关闭或替换用户窗口，更新时沿正常工程保存/关闭机制重新启动。相机当前已接设备校正后的 `device_rectified` 仿射标定；原图/透视校正适配未实现，真机还需明确 `x_right_y_down` 坐标与匹配的设备配置/标定修订，物理误差和设备作业本轮未验证。这些边界不阻止规则盒 SDK/Core/WebGL 软件链路。

## 普通窗口显示（2026-11-24）

PID 92344 的普通启动诊断中，主进程、utility host 和 renderer 均存活。System Events 报窗口数 0，但只读 WindowServer 元数据显示 Cavo 窗口 243562 已创建，尺寸为 1440×900，应用未激活且窗口不在当前屏幕。仅激活该现有实例后，同一 PID、同一窗口 ID 的 onscreen=true、active=true；没有另起普通实例、重载、清理数据或强制退出。这说明进程存活或 Accessibility 窗口数均不足以单独判断窗口是否已显示，也不代表页面内容已验收。

普通启动现在在 ready-to-show 时显式恢复最小化窗口、显示并激活，Dock 的 activate 事件复用已有窗口。stdout 的 CAVO_WINDOW_SHOWN 记录 PID、Electron BrowserWindow ID、显示/焦点状态及边界；加载失败和 renderer 退出有独立日志。隐藏检查在访问窗口前直接跳过显示与激活，关闭确认期间也不抢焦点。新增显示路径在下次正常启动生效，本次现有窗口通过系统激活恢复，没有为加载修复而重启。`tests/presentation.test.mjs` 检查同窗口恢复/激活以及隐藏、销毁、缺失窗口的零显示/零激活行为；本批未另启普通窗口做启动验收。


## 轻量模型设置与可选登录（2026-11-24）

本地创作、AI、CAD/CAM 和文件主线不依赖应用账户登录。公共社区入口沿已有服务开放，受保护的发布、对象票据与设备授权仍由真实后台鉴权；没有访客 token 或伪造连接。源码开发入口从 `config/development-services.json` 补齐 User 8081/mcp、Community 8082/mcp、IoT/文件票据 8080 的非敏感默认端点，已保存的自定义地址优先。账户主界面未登录仅展示账号、密码、登录，成功后展示身份与退出；恢复和服务配置收纳到高级。点击有处理中与原地错误反馈，失败保留密码，成功才清空；设备未配置时刷新禁用，账户状态独立。未对真实服务提交账号密码或注册账户。

模型列表使用当前表单的 Base URL/Key 自动获取，也可点击“获取模型列表”。未保存的发现不改变配置或活动回合；宿主短暂保留与连接绑定的已验证目录，保存时采用其元数据。取消、旧响应或失败不会覆盖现有配置、选择及 Chat 草稿。设置页移除候选 checkbox、能力声明和手动上下文表单；Auto 仍要求显式 chat/tools 能力。目录的 context_window/context/context_length/context_profile 映射正式 Core profile，上限 128K，已有 65536/8192 等声明原样保留，缺失保持未知，预算和压缩由 Core 管理。目录失败后可用手动 ID 沿正式固定模型通路尝试，不把未知能力补成 chat/tools；该备用通路也用真实 Core 和 localhost 网关通过，无需账户登录。

本批实际检查：8 项定向 Node 回归通过（正式 Core/Maker、localhost 模型、受控账户协议）；隐藏生产 `routing:check` 通过表单自动发现、手动刷新保留选择、保存后第一轮 Auto、503→备用模型且 SDK 成功写一次、运行中选择仅下轮生效、容量传入真实 Core、目录失败保留输入与原配置。该隐藏生产页面在退出受控账户后发出 AI 请求，确认模型连接独立于应用登录。可选账户按钮回归覆盖失败密码保留、成功身份更新/密码清空、IoT 未配置不清登录。隐藏 `chain:check` 同批重新从首页生产事件通过独立盒候选/拒绝/Apply、同 Chat 参数与前板文字、局部 2D/3D/爆炸/装配/排版、保存关闭重开、CAM 软件预览与 Stop 排空。隐藏测试使用独立临时 userData，无截图或用户窗口输入；不代表真实付费模型/物理设备或最终视觉验收。

普通窗口更新状态：本批只读确认原 PID 92344 仍运行且没有监听的调试端口；该进程早于本批修改启动，不能把磁盘代码或隐藏回归写成已加载。它没有在线更新宿主/保留 renderer 草稿的现成通道；本批没有强制退出、第二个普通实例或清理用户数据，当前普通窗口仍需正常更新，内存 Key/Chat 草稿不能通过盲目重启保留。

## 首页最近工程与导航收口（2026-11-24）

按 `f88df2c` 首页只读 review 的确定项修复：主页“继续创作”固定展示最近四个真实工程；“最近的工程”进入独立完整浏览状态，提供返回首页，复用同一紧凑 Desktop 工程卡和安全移除记录行为，不把历史列表原地铺在首页。导航请求仅读取现有最近记录并切换页面，不关闭工程、重置会话或创建 Core。列表打开仍复用已打开的正式工程 context；未采纳候选保持只读，仍需显式拒绝或 Apply。候选与正式工程之外的本地范例单独分组、逐卡标注“本地范例”，保留既有 5:7 比例，未将触控 4:5 规则移到 Desktop recent。首页发送和列表跳转箭头映射到已有共享 Lucide 资产；字标 v/问候的主题品牌语义保持。

首页/社区一级导航按真实页面显示唯一主题选中底及 `aria-current="page"`；最近工程属于首页浏览，设备/账户弹窗不改变页面身份。异步进入 recent 若已离开首页或启动创作则放弃旧导航结果，避免覆盖正在进入的工程。

实际检查：102 个 JavaScript 文件语法检查、diff 检查通过。`chain:check` 在隐藏 Electron 37.10.3 的正式生产页面、真实 SDK/Core 与 localhost 模型替身中通过；新增生产事件检查以 6 个真实 SDK 工程覆盖首页四条/完整列表/返回、浅深主题选中底与无障碍身份、社区往返和设备弹窗。检查返回同一个 Chat DOM/草稿，工程 id/epoch/revision/HEAD、候选 id/只读状态与场景均保持，随后同一正式 Core 对话继续拒绝/再生/Apply、尺寸/前板文字编辑、2D/3D/爆炸/装配/排版、保存关闭重开、CAM 软件预览与 Stop 排空。既有同轮候选替代、关闭重开新会话与冻结校验回归通过；浏览未增加模型请求。

本批只进行了独立临时 userData 的隐藏运行与 DOM/布局量测，没有截图、录屏、用户窗口输入或付费模型/设备调用。普通用户窗口未更新，因此不声称已加载本批代码，也不把结构和交互检查写成现场视觉验收；Qt 实际 Chat 行距量测仍未完成。

## 模型重启恢复与目录边界（2026-11-25）

修复稳定 review 的两项边界。手动固定模型即使能力未知，也通过正式 C ABI 的 `model_context_profiles` 把已知容量交给 Core；RunOptions 合同不支持顶层 profile，未添加无效字段或捏造 chat/tools。目录元数据变化时按原有 export/load 流程保留会话事实再装载新配置，单纯切模型不替换工程 Chat。成功目录响应中的 chat:false/非聊天 type 会在宿主、设置草稿合并与保存时排除旧候选；全否定目录清除旧 Auto 权限，空列表/503 保留原有效配置。

模型保存默认加密 Key，写新凭据成功后才提交无密钥设置引用与运行配置。安全存储失败不改旧连接，设置文件失败撤销新引用对应的写入；旧凭据始终保留。启动恢复失败会在首页及模型设置显示可恢复错误，保留地址/模型/目录，不伪报已连接。早期版本从未保存过的内存 Key 无法从磁盘恢复；需在此版本保存一次，之后自动恢复。

本批 10 项定向 Node 检查通过，其中真实 Core/Maker+localhost 验证首轮/续轮解析后的 65536/8192 profile、能力保持未知、元数据重载保留历史、加密凭据重建 Application 后恢复、目录离线缓存、Auto/手动偏好，以及存储读写/设置落盘失败不毁旧值。Node 加密文件回归使用 cipher fixture；另在隐藏 Electron 37.10.3 生产页面用实际 safeStorage 完成两个 utilityProcess 宿主的关闭/替换及 renderer 重载，验证加密文件不含测试 Key、Auto 离线首轮/续轮、手动选择重建后仍有效。生产设置草稿/Chat 刷新均验证显式否定不复活旧高优先模型，实际 Core 请求只选择合格模型。104 个 JS 文件语法检查通过。无付费模型、真实设备、截图或视觉验收。

普通窗口更新单独协调：先前 PID 92344 已退出；当前另有普通主进程 PID 31680，未由本批启动，不能将其声明为已加载本批提交。不启动第二个同 userData 写入方，交由已授权的普通窗口更新流程装载稳定提交。

加载 V 复用共享 `docs/design/ui/assets/home/loading-v.svg`（`643e1c0` 的 AvenirNext-DemiBold 固定输出及同目录 `TYPOGRAPHY-NOTICE.md`），通过唯一静态资源路由和 CSS 遮罩按当前 brand 着色，保留等比尺寸、2000ms 呼吸及 reduced-motion 静态完整色；未修改首页问候/字标或 Chat 三点。隐藏生产入口轻量检查确认响应字节与共享 SVG 完全一致（SHA-256 `7bbd0bb8b1526f5ebfbb9c6617d02e88c4ae78e7523f861b9d57e37d8da0375f`）、图像可解码、laser/tiffany 浅深主题着色、呼吸参数与减少动态效果。检查窗口未显示，无截图或模型/设备调用；普通 PID 31680 仍为旧启动实例，未为此重启。

2026-11-25 规则盒板面加工接通：移除宿主此前对 binding 作业 reader 的拦截，直接读取正式 SDK 的所选板面 G-code。生成时核验 SDK jobSha256、精确字节数、MIME/扩展名、profile、surface-local/mm 与冻结 binding/定位元数据；准备时再次核对冻结摘要/大小，OSS 使用原始 G-code MIME 与字节。板面原点/U/V/独立外法向、definition/instance 和可选 audited sheet 映射均来自 SDK 的 surfacePlacement；sheet 的 executionCoordinates:false，不转换刀路为排版或物理机坐标。准备归属持久保存 target/profile/局部坐标/binding ID，唯一启动确认明确板面范围，设备失败原因保留到终态。缺少正式板面元数据的旧 SDK 明确失败。

本批隐藏 `chain:check` 从生产首页事件通过独立盒候选、Reject/Apply、同 Chat 参数/前板文字修改、2D/3D/装配/排版和保存关闭重开，末端改为真正的板面 CAM→受控 OSS/设备协议下载/装载/回零→唯一启动确认→权威 23%→停止 cancelled；不是整盒切割替代。该页面中的设备传输仍为隔离 fixture，未验证 MQTT/真实设备。另以同一份正式 SDK MAKE ROOM JobArtifact 编译调用仓内正式 IoT C runtime，验证实际 G-code 解析、回零、运行、解析运动驱动的非零进度和取消终态；未复制 runtime 或生成算法。Node 定向回归检查错误摘要/大小/profile/单位/坐标拒绝、物理设备拒绝、ACK 不推进、一次启动和恢复归属。模型仅 localhost 替身，无付费模型、用户窗口输入或截图。当前 SDK release 动态库已具上述摘要/坐标映射字段；剩余实质缺口是物理机型 profile、工装/焦点/限位/标定契约及设备实测，不能据虚拟通过声称物理通过。

普通交互入口为 `cd /Users/qy/code/my-github/xt-line/maker-kit/desktop-studio/electron && node scripts/start.mjs`；先沿现有关闭保护退出旧实例。PID 31680（2026-11-25 08:43:53 启动）本批检查时仍存在，未为此强制关闭或启动第二个同 userData 实例，不能声明普通窗口已加载本批代码。

## Electron 主演示对齐（2026-11-30）

真实 SDK 的隔离复现发现：先生成整盒排版 CAM，再切到前板板面，revision 未变时旧 sheet-layout 仍能进入准备并上传。现已在范围变化时把旧 CAM 标记失效；准备和显式启动均重核当前范围、绑定、修订、机型、原始字节摘要/大小和生成时冻结的计划/poll/JobArtifact 元数据摘要。上传期间的变化也在设备 download 前拒绝；板面操作必须属于该绑定且为雕刻，不把 sheet 切割替换成板面作业。恢复记录保留无秘密的冻结摘要，原进程重启恢复仍只观察、不重放。

设备面板现在持续显示权威运行实例和作业 ID，便于与设备面板核对同一作业。隐藏生产 UI 已实际检查首页候选拒绝/Apply、同工程宽 300→320、同对象 MAKE ROOM→MY MAKER BOX、手动 X/Y/尺寸、保存重开、真实文字 2D/3D 绑定、爆炸/装配/排版、回原前板 surface CAM、一次确认、停止 cancelled 及下一作业非零进度→finished/100% 和工程解锁。finished 检查等待真实 DOM 更新，主进程状态先到不视为画面已显示。SDK/Core 和生产页面是真实实现；模型、OSS、设备事件仍为隔离替身，输出明确 `realCloudMqttVerified:false`，不能作为真实 Cloud/MQTT 整线通过或录制完成证据。没有启动可见窗口、使用其他应用密钥、访问真实模型或发送真实设备命令。

## macOS Apple Silicon 安装包

Maker 安装包面向 macOS 26，内置官方 PrusaSlicer 2.9.7。安装后可在首页打开「双色打印样件」，离线切片和查看分层刀路。安装及手动复测见 [安装说明](docs/macos-install.md)，打包和实测证据见 [验收记录](docs/macos-release-verification.md)。

## 多色 FDM 打印闭环（2026-12-03）

独立于激光 CAM/IoT 作业的 FDM 作业类型，代码在 `services/fdm/` 与 `renderer/fdm.mjs`，配置在 `config/fdm.json`。工程事实仍由 Maker SDK 持有：部件是 SDK 网格节点，摆放是节点变换，耗材槽与部件指派写在 SDK 节点的 `extensions.cavoFdm` 中，保存重开后恢复。

**启动（模型已配置的演示 profile）**

```sh
cd maker-kit/desktop-studio/electron
env -u ELECTRON_RUN_AS_NODE CAVO_ELECTRON_PROFILE_DIR="$HOME/Library/Application Support/CavoElectronDemo" npm start
```

**录制步骤**

1. 首页输入「生成一个适合 FDM 打印的双颜色桌面小火箭，主体蓝色，底座橙色，高约 80 mm。主体和底座分成可独立指派耗材的部件，底面平整。」并开始创作；助手运行期间可停止，失败后可直接重发。
2. 候选以只读预览出现在三维视图，点「应用到工程」；右侧自动进入「打印」面板。
3. 「居中」或填中心 X/Y 后「摆放到打印床」；网格为 360×360 mm 打印床。
4. 蓝色主体默认用槽 1，橙色底座默认用槽 2，两槽预选 Prusament PLA。可手动修改槽位、耗材和颜色。不同设计色超出槽位容量时，预检会列出未指派的部件。
5. 「切片」，完成后显示作业 ID、工程 revision、SHA-256、用料与预计时长；「查看逐层预览」后拖动层滑块，勾选挤出 / 空移 / 换料。
6. 预检通过后在「打印设备」点「下发」，面板显示虚拟打印机收到的作业 ID、回执、字节数与 SHA-256；「启动打印…」是单独一步。
7. 拦截演示：把槽 2 改为「未装载」、把中心 X 填到 358 后摆放、或切片后再移动模型，「下发」均不可用并说明原因。

**引擎与配置**：安装版在 `Maker.app/Contents/Resources/slicers` 下定位官方 PrusaSlicer 2.9.7，并检查版本。开发版仍可通过 `CAVO_PRUSASLICER` 指定可执行文件，或使用用户缓存和应用目录。Maker 调用独立进程，输入带部件工具槽的 3MF，输出文本 G-code。机型为 `Original Prusa XL - 2T Input Shaper 0.4 nozzle`（XL2IS，360×360×360 mm），工艺为 `0.20mm SPEED @XLIS 0.4`，耗材为 `Prusament PLA @XLIS` / `Prusament PETG @XL`。安装包随附 [许可和对应源码说明](docs/macos-third-party.md)。

**生成**：助手经 `mako__furniture__generate` 的 `params.print_model` 提交部件描述（回转体、长方体、拉伸棱柱、径向翼片），宿主构造封闭网格并以 GLB 交 SDK 严格导入；先用 `mako__project__scene` 的 `furniture_schema=printModel` 读取语法。这是由模型编写的参数化实体组合，不是任意网格的文生 3D。默认上下文预算放不下新增工具定义，所以复用了该工具的自由 `params` 字段。

**检查**

```sh
node --test tests/fdm.test.mjs                               # 真实 SDK + 真实切片 + 虚拟打印机；含 3DBenchy 回归（CAVO_BENCHY_GLB）
env -u ELECTRON_RUN_AS_NODE npm run fdm:check                # 隐藏生产页面，标注样件，临时 profile
env -u ELECTRON_RUN_AS_NODE CAVO_ELECTRON_PROFILE_DIR=… npm run fdm:chain   # 隐藏生产页面，已配置的真实模型
```

**能力限制**

- 设备只有虚拟 FDM 打印机（回环 HTTP，实际接收并校验字节后回执）；未接任何实机，实机接入以确定的机型、固件和官方传输方式为准。
- SDK 没有修改节点 extensions 的编辑，且删除节点必须独占一个事务，所以每次改耗材设置追加一个编号节点、以最大编号为准。最小跨仓改动：SDK 增加 `set3dNodeExtensions` 编辑；GLB 导入保留按图元的材料分区。
- 导入的 GLB 材质会被 SDK 丢弃，无打印配置的单部件导入默认用槽 1，多部件导入可在打印面板逐一指派。已有工程的配置随保存和重开恢复。
- 作业文件在应用数据目录 `fdm/jobs/`，不随工程保存；重开工程后需重新切片。
