# Cavo Electron Desktop

本目录是同一 Desktop 仓库中的 Electron 实现，唯一生产写入方为 maker-desktop-electron-gpt 会话。共享视觉规范读取 ../docs/design/ui/，范例读取 ../example/proj/；不复制 CAD/CAM、字体塑形、mesh、采样或 Agent 引擎。

2026-11-23：用户实际启动后指出界面与 Qt / v2 原型明显不一致，本轮 UI 验收未通过。之前的功能回归不能作为外观对齐结论，也不能据功能入口清单宣称整体交付完成。本批按唯一共享原型重排生产界面，并保留实际 SDK/Core/IoT 链路；具体修改和已做检查见下文。真实设备加工、付费模型、签名分发、跨平台和最终用户视觉验收仍未进行。

## 运行

Node >=22，固定 Electron **37.10.3**（MIT），Canvas2D / WebGL2，无新增渲染依赖。Node-API v8 薄桥动态加载 Maker SDK、Mako Core、IoT App 正式 C ABI，原生句柄留在 utilityProcess。

```sh
cd /Users/qy/code/my-github/xt-line/maker-kit/desktop-studio/electron
node scripts/build-native.mjs
npm ci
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
- 工程菜单接通创建、重命名、系统选择器打开、范例独立副本、保存、checkout/检查/带 token 刷新、归档导出/导入；SDK checkpoint 与宿主事务历史串联撤销/重做。
- 整窗关闭提供保存全部/放弃/取消，确认绑定全部工程身份与版本，保存失败保留窗口；AI、工程任务和设备未确认终态阻止关闭。SDK 任务释放前保持工程只读，不能通过取消后 busy 复位继续写入或释放工程句柄。
- SDK 字体导入/塑形、文字编辑、图片导入/描摹、基本路径、变换与删除确认、规则盒/单板桌参数编辑、GLB 导入与 SDK mesh 采样入口。板面使用正式 y-down frame，精确识别旧 frame，不猜自定义绑定、不自动保存迁移。
- 最近工程支持完整列表、移除记录和失联目录重新定位，识别正式 HEAD 与旧格式，移除记录不删工程文件。模型支持显式严格/仅几何导入、SDK 外观省略警告、等比宽度与 X/Y/Z 旋转、可撤销子树删除；含表面加工内容的删除由 SDK 拒绝。社区模型素材使用同一导入服务，按详情 hash 核对后独立保存，失败保留原工程。
- 二维 Shift 多选、框选、全选、整体拖动、对齐/等间距、复制和批量删除；浏览器显示边界只用于交互，所有确认修改统一提交 SDK 原子事务，一次撤销恢复整组。板面复制保留正式绑定，删除最后一个对象移除空绑定，AI 冻结整个选区。
- 可编辑手绘源、压力笔画、橡皮擦、笔画撤销/重做与透明 PNG；源和派生图由 SDK 资产事务保存，更新保留对象变换与图片设置，可撤销。关闭保留会话内草稿，生成失败不丢草稿。
- 玻璃点集材料范围/边距持久化、模型位置/缩放/旋转、SDK 点序计划与 CBOR reader，三维点序比例和 Z 切片。严格核验工程版本、setup、点资产和计划；越界由 SDK 明确失败。玻璃始终为软件预览，无设备作业。
- 规则孔阵列、分隔板和板材排版参数表单；图片裁剪/亮度/对比度/Gamma/灰度/反色与加工意图，SDK 描摹只读预览后显式加入、一次撤销。图案与六类 SDK 边框只读复用 Qt 现有目录。AI 语义场景摘要省略轮廓/字形，冻结提交时选区；前板局部编辑不能修改其他孔或整盒尺寸。
- SDK CAM 表面/整盒排版/铭牌计划及中央 Canvas2D 刀路查看，直接读取 SDK CBOR 路径、栅格和 router 深度批次，软件比例控制不代表设备进度；核验 revision、planHash、机型、坐标系、批次完整性和审计对象。整盒 sheet-layout 有既有虚拟作业产物；板面、桌 router 不产生设备下发。模型 done 先核对执行结果，宿主工具排空后才结束回合；Stop/deadline 保留已确认修改事实。
- renderer sandbox/contextIsolation 开、nodeIntegration 关；CSP 禁止 renderer 网络，原生选择器限定文件入口，IPC 固定白名单，不暴露任意 FS、native 方法或 exec。独立 userData，不占用 Qt 身份。API Key 只在内存。
- 账户 MCP 登录/注册/服务校验恢复，独立 Electron App 身份、账户设备/认领/授权、社区分页/详情/独立工程导入与发布。真实 SDK 归档和 PNG 封面通过短期 OSS 票据传输，校验大小/SHA256，账号 bearer 不转发对象 URL。Electron safeStorage 仅保存加密凭据；不可用时明确失败，可显式选择仅本次会话，不借用 Qt 凭据。
- 隔离宿主通过正式 IoT App ABI 连接；真实 SDK 作业→OSS→设备下载/装载/回零→唯一用户确认→权威运行/停止/终态。冻结工程身份、epoch/revision、planHash、作业 hash/size、device/runtime/job；双快照、分域 sequence、退休 runtime 和重复启动保护。ACK 不视为完成，超时/断线/归属冲突保留 unknown 与工程锁，恢复只观察不重放。当前虚拟 SDK 产物要求设备权威状态明确 simulated，板面/桌 router/玻璃不下发。
- 设备照片和材料定位已接编辑面板：读取云端 main-camera 绑定，同一 App principal 的独立相机句柄，JPEG PUT 票据→权威 ready→云端登记→GET/大小/hash/实际图像尺寸核验→SDK 非加工背景资产。照片、标定、摆放与运行时身份随工程保存；明确固定布局后才能使用照片定位生成 CAM，移动、照片变化、断线或加工终态使锁和计划失效。标定矩阵直接映射毫米坐标，绝不铺满拉伸后宣称已标定。当前接通 device_rectified 仿射标定；client rectification、透视标定及未声明坐标轴的真机 profile 明确失败。
- 设备命令发出前原子持久化工程/计划/产物摘要、device/runtime/job 与账户/App 身份，不写入密钥或下载 URL。进程重启保留 unknown 锁，通过账户页面恢复原安全凭据与原作业观察；不会重放下载、装载、回零或启动。双快照核验到同一原作业后，用户可明确请求一次停止，权威终态才解锁。旧照片的权威会话随进程或加工变化失效，重启必须重新拍照。
- 对齐 Qt 已有的旧准备处理：同一进程中，仅模拟设备 runtime 已变化、旧准备从未发出启动、工程/产物仍匹配且新双快照非活动时，允许用户显式放弃本地旧准备。确认绑定 preparation/runtime/两域 sequence，状态明确为 abandoned，绝不伪造 cancelled/finished 或自动重放；之后重新准备和显式启动仍分开执行。

## 检查

```sh
node scripts/check.mjs
node --test tests/*.test.mjs
npm run ui:check
npm run chain:check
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
| 已知能力边界 | 板面雕刻、桌 router、玻璃仅软件预览；相机透视/客户端校正不在当前接通能力中；不声称有真机坐标精度验收 |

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
