# Cavo Electron Desktop

本目录是同一 Desktop 仓库中的 Electron 实现，唯一生产写入方为 maker-desktop-electron-gpt 会话。共享视觉规范读取 ../docs/design/ui/，范例读取 ../example/proj/；不复制 CAD/CAM、字体塑形、mesh、采样或 Agent 引擎。

2026-11-23：已经形成可运行的真实主壳和原生工程闭环，**尚未完成 Qt 全域功能对齐**。当前无设备加工验收、付费模型调用、签名分发或跨平台运行结论。

## 运行

Node >=22，固定 Electron **37.10.3**（MIT），Canvas2D / WebGL2，无新增渲染依赖。Node-API v8 薄桥动态加载 Maker SDK、Mako Core、IoT App 正式 C ABI，原生句柄留在 utilityProcess。

```sh
cd /Users/qy/code/my-github/xt-line/maker-kit/desktop-studio/electron
node scripts/build-native.mjs
npm install
npm start
```

固定依赖已有正式 npm registry 生成的 package-lock.json，记录 Electron 37.10.3 的 tarball integrity 及全部包解析。本目录已独立安装并通过官方包内 checksums 校验运行时，准确包/缓存路径、摘要和声明见 docs/runtime-provenance.json。未拼装、复制或软链其他应用的 node_modules。开发也可显式使用本机已核实的 37.10.3 运行时：

```sh
CAVO_ELECTRON_BINARY=/Users/qy/code/my-github/xt-line/mako-kit/mako-desktop/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron npm start
```

入口拒绝其他运行时版本。此路径的 package metadata 与隐藏运行返回值均为 37.10.3，不声称存在 45.1.0 缓存。打包应保留 Electron/Chromium/Node 第三方声明；依赖分发审核尚未完成。

默认库来自 xt-line 下 maker-kit/maker-sdk、mako-kit/mako-core、iot-kit/sdk 的 target/release macOS 动态库。其他平台运行库路径及打包尚需接线。字体只读复用 SDK 已批准 NotoSansCJKsc-Regular.otf 与 licenses/NOTO-OFL-1.1.txt。现有 Lucide SVG 只读复用 Qt 已核实资源及 LICENSE.lucide；少数简单图标为本目录原创矢量路径。

## 当前实现

- 主壳、首页范例与最近工程、多工程 Tab、2D 与 WebGL2 mesh、整体/排版/爆炸/装配/局部板面视图、紧凑右侧 Chat 和编辑/加工检查器。每工程独立 Chat 与草稿；首页一次提交进入画布并发送一次。13 套主题，Light/Dark 偏好分别保存，默认 laser。
- SDK 独立候选在中央画布只读预览，显式 Apply 或拒绝。Apply 新建独立工程并通过 Core export/load 继承完整会话；来源不改动。冻结身份、epoch、revision，过期及重复 Apply 拒绝。
- 工程创建、系统选择器打开、范例独立副本、保存、checkout/refresh、归档导出/导入；SDK checkpoint 与宿主事务历史串联撤销/重做。
- 整窗关闭提供保存全部/放弃/取消，确认绑定全部工程身份与版本，保存失败保留窗口；AI、工程任务和设备未确认终态阻止关闭。SDK 任务释放前保持工程只读，不能通过取消后 busy 复位继续写入或释放工程句柄。
- SDK 字体导入/塑形、文字编辑、图片导入/描摹、基本路径、变换与删除确认、规则盒/单板桌参数编辑、GLB 导入与 SDK mesh 采样入口。板面使用正式 y-down frame，精确识别旧 frame，不猜自定义绑定、不自动保存迁移。
- 二维 Shift 多选、框选、全选、整体拖动、对齐/等间距、复制和批量删除；浏览器显示边界只用于交互，所有确认修改统一提交 SDK 原子事务，一次撤销恢复整组。板面复制保留正式绑定，删除最后一个对象移除空绑定，AI 冻结整个选区。
- 可编辑手绘源、压力笔画、橡皮擦、笔画撤销/重做与透明 PNG；源和派生图由 SDK 资产事务保存，更新保留对象变换与图片设置，可撤销。关闭保留会话内草稿，生成失败不丢草稿。
- 玻璃点集材料范围/边距持久化、模型位置/缩放/旋转、SDK 点序计划与 CBOR reader，三维点序比例和 Z 切片。严格核验工程版本、setup、点资产和计划；越界由 SDK 明确失败。玻璃始终为软件预览，无设备作业。
- 规则孔阵列、分隔板和板材排版参数表单；图片裁剪/亮度/对比度/Gamma/灰度/反色与加工意图，SDK 描摹只读预览后显式加入、一次撤销。图案与六类 SDK 边框只读复用 Qt 现有目录。AI 语义场景摘要省略轮廓/字形，冻结提交时选区；前板局部编辑不能修改其他孔或整盒尺寸。
- SDK CAM 表面/整盒排版/铭牌计划及中央 Canvas2D 刀路查看，直接读取 SDK CBOR 路径、栅格和 router 深度批次，软件比例控制不代表设备进度；核验 revision、planHash、机型、坐标系、批次完整性和审计对象。整盒 sheet-layout 有既有虚拟作业产物；板面、桌 router 不产生设备下发。模型 done 先核对执行结果，宿主工具排空后才结束回合；Stop/deadline 保留已确认修改事实。
- renderer sandbox/contextIsolation 开、nodeIntegration 关；CSP 禁止 renderer 网络，原生选择器限定文件入口，IPC 固定白名单，不暴露任意 FS、native 方法或 exec。独立 userData，不占用 Qt 身份。API Key 只在内存。
- 账户 MCP 登录/注册/服务校验恢复，独立 Electron App 身份、账户设备/认领/授权、社区分页/详情/独立工程导入与发布。真实 SDK 归档和 PNG 封面通过短期 OSS 票据传输，校验大小/SHA256，账号 bearer 不转发对象 URL。Electron safeStorage 仅保存加密凭据；不可用时明确失败，可显式选择仅本次会话，不借用 Qt 凭据。
- 隔离宿主通过正式 IoT App ABI 连接；真实 SDK 作业→OSS→设备下载/装载/回零→唯一用户确认→权威运行/停止/终态。冻结工程身份、epoch/revision、planHash、作业 hash/size、device/runtime/job；双快照、分域 sequence、退休 runtime 和重复启动保护。ACK 不视为完成，超时/断线/归属冲突保留 unknown 与工程锁，恢复只观察不重放。当前虚拟 SDK 产物要求设备权威状态明确 simulated，板面/桌 router/玻璃不下发。

## 检查

```sh
node scripts/check.mjs
node --test tests/*.test.mjs
CAVO_ELECTRON_BINARY=/Users/qy/code/my-github/xt-line/mako-kit/mako-desktop/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron npm run smoke
```

真实 SDK 测试覆盖来源不变、Apply/reject/stale/重复保护、路径撤销重做、板面中文塑形与绑定、资产历史、表面预览、整盒切割 plan/job reader、保存及归档重开。真实 Core 测试仅用 127.0.0.1 随机端口的固定 SSE 服务，验证生成候选、Apply 继承会话及继续文字修改；不是付费模型能力测试。沙箱禁止本地 listen 时需要允许本地回环通信。

--cavo-smoke 使用临时 userData 与隐藏 offscreen 窗口，不显示或激活用户窗口、不截图。实际 Electron 37.10.3 已验证 renderer 无 Node、IPC 白名单、utilityProcess 内真实 SDK 编辑与保存。macOS 默认执行沙箱会在 RegisterApplication 处 SIGABRT，需正常桌面进程权限运行隐藏检查；未据此宣称 GPU 真机验收。

## 剩余范围

设备照片链、材料定位锁定与部分 Qt 交互细节仍待对齐。账户/OSS/设备测试使用固定内存 HTTP 与权威事件，不代表真实服务、钥匙串授权或设备验收。真实网络与设备需在允许的独立环境另行验证。进程故障持久恢复与打包仍需检查。

测试通过不代表 Qt 功能已经对齐；继续以现有 Qt 实际代码与同一份 SDK 契约推进。
