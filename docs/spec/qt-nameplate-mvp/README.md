# Cavo Qt6 一期：2D 铭牌闭环规格

状态：总架构已整份审核并放行实现。本文是新版 maker-desktop 一期的唯一产品与 Qt 宿主规格。旧 Electron 版本已归档到 [`past/v1/`](../../../past/v1/README.md)，仅作行为、测试和 IoT 闭环参考。

目录入口（2026-11-23）：当前实现已整体迁至仓根 `qt/`；下文源码树和 Qt 内部相对路径以 `qt/` 为基准，新构建为 `qt/build/`。共享 `docs/`、`example/` 仍在仓根；历史构建记录保留原时间与路径。

2026-11-09 UI 实施边界：当前实现称为 maker-desktop v3.1。首页、整体交互骨架和最小铭牌竖向闭环已经完成原型确认并获准实现。本期按“新建空白铭牌或打开真实社区工程 -> 设备底板照片与毫米画布 -> 文字/图案/图片编辑 -> 材料与 CAM 参数 -> maker-sdk 同源预览和产物 -> IoT 下载/装载/启动 -> 单一设备权威进度与结果”推进。两个 3D 场景仍只作设计示意，不进入本期实现或验收。重构前完整旧 Qt 实现已废弃并归档于 [`past/v2/`](../../../past/v2/README.md)，不参与当前构建或验收。

共享视觉规则统一引用 [`docs/design/ui/视觉与交互准则.md`](../../design/ui/视觉与交互准则.md)，本文只写 maker-desktop 专属布局和技术边界，不复制共享 token。

maker-desktop v3.1 必须严格复现已批准的 `docs/design/ui/prototype.html`，不得自行改变视觉语言；Qt 可复用输入、布局和 Scene Graph 等基础能力，但所有应用内可见控件必须使用自绘外观，禁止暴露 Qt 或系统默认皮肤。

## 1. 核心场景与范围

一期只立住一条真实主线：

```text
Cavo 云社区浏览模板
  -> 打开为本地工程
  -> 从设备取得带工作区标定的加工床照片
  -> 在照片对应的毫米坐标中标记多块铭牌/材料
  -> 放置、缩放、旋转文字、图案和图片
  -> 固定材料位置与本次布局
  -> 生成同一工程修订的 CAM 并预览
  -> IoT 上传、下载、装载、启动
  -> 展示设备真实状态、进度和结果
```

用户可以全程点击完成，也可以在视口旁的 chat 中让 AI 修改同一工程；两者使用同一 maker-sdk、同一工程修订和同一宿主能力，不维护第二份 AI 画布或 AI 专用加工链路。

### 一期包含

- 社区作品浏览、详情、打开和发布；复用现有身份与授权。
- 本地工程新建、打开、保存、恢复、检查、刷新和撤销/重做。
- 设备照片、工作区坐标、标定有效性和参考背景。
- 多块铭牌/材料的手工定位与锁定；不提前引入视觉自动检测。
- 文字、图片、基础图形与轮廓的导入、选择、移动、缩放、旋转和必要属性编辑。
- maker-sdk 生成 2D/2.5D CAM、加工预览和设备作业产物。
- IoT 设备状态、作业上传、下载、装载、启动、进度、完成和失败。
- mako-core chat：文字、图片、拍照和主动按键录音；手动/AI 连续协作。
- light/dark、必要图标与短标签、键盘/鼠标/触控板基本交互及可访问状态。

### 明确不做

- 3D 内雕、3D 桌子装配、三维渲染或三维 CAM；它们属于二期专项。Qt Quick 3D 已明确排除，不是待选依赖。
- WebEngine、内嵌网页社区、完整社交、点赞/评论/关注、另一套账号系统。
- 自动识别材料、OpenCV、三维内核或未被一期代表场景证明必要的重依赖。
- ESP32 投入；一期设备验收使用现有虚拟设备、真实 broker/云和已经明确支持的设备能力。
- 同步交付 Flutter Android/iOS 应用；本期只保证 maker-sdk 与协议边界不把未来端锁死。
- 在 maker-desktop 内重写几何、描摹、字体、CAM、IoT 或 agent 引擎。

二期移动端 3D 的边界已经明确：三维渲染、输入命中和逐帧循环由 iOS/Android 原生组件承载，再以平台视图/纹理和粗粒度状态接入 Flutter；Dart 不逐帧传绘图命令。该专项另写规格，不反向把 Qt Quick 3D 或移动端三维实现带入本期 maker-desktop。

## 2. 产品与交互

### 2.1 主界面

作品视口是主体。社区、工程、设备和 chat 是围绕作品的入口，不把内部协议、日志或服务控制台放进主流程。

- 首页显示最近工程与来自 Cavo 云的作品卡；社区卡片标明来源、作者和真实加载状态。首页左侧一级导航提供独立的“首页 / 社区灵感”图标入口，复用现有社区页面与选中态；名称仅以黑底白字悬停提示和无障碍命名提供。往返页面保留当前工程及 Chat 会话、消息、草稿和开合状态，工作区继续使用自身工具侧栏。
- 编辑页保留直接可见的导入、文字、图形、描摹、CAM 预览、设备和发布入口。主线能力不得藏在无滚动提示的长工具条后。
- 工具随当前任务和选中对象出现；尚未实现的能力不以一排禁用按钮占位。
- 预览、开始加工、连接设备、发布等关键动作使用图标加短标签；高频且含义稳定的撤销、重做、缩放可用图标，并提供 tooltip、可访问名称和键盘焦点。
- chat 靠近视口，可展开/收起；麦克风只在用户按住或主动点击录音时工作，不常开监听。
- light/dark 使用共享语义 token；材料照片、作品颜色和加工内容不随主题反色。

### 2.2 画布输入

- 鼠标/触控板完成选择、框选、移动、缩放、旋转、平移和缩放视口；触屏语义与共享 UI 规范一致。
- 手势期间只更新临时显示；结束时向 maker-sdk 提交一次原子命令，形成一个撤销步骤。取消手势恢复原状态。
- 控制柄命中范围使用屏幕坐标，不改变实际加工几何。
- 图片描摹、字体转轮廓和布尔/偏移由 maker-sdk 提供；Qt 宿主只显示输入、进度、结果和错误。

2026-11-19 图片轮廓主线：选中已导入图片后，在既有右侧“编辑”面板提取轮廓；只提供阈值（0–255，默认 128）与去噪像素数（0–128，默认 4）。调用 `maker_project_start_trace_image`，SDK 在后台异步描摹，Qt worker 以非阻塞轮询接收结果；运行中显示状态并可取消。没有前景或 SDK 失败时显示明确错误，工程不产生半对象。

返回的毫米路径先在面板内作为临时轮廓预览；“加入工程”才以一次 SDK 原子编辑创建独立 path，同时将源图片内容及其边框设为不参与加工。源图及其资产、名称、完整六元素 transform、图层和其他元数据保留；path 继承源图的局部毫米尺寸、完整 transform、layerId 和适用的表面归属，以 `extensions.cavoImageTrace` 保存源对象/资产/revision、尺寸、adjustments 和描摹参数。默认选中新轮廓，已有选择机制可往返选择源图与轮廓，继续移动、缩放、旋转；加入、源图输出状态及表面关系一并撤销/重做并随工程保存、重开。源 root/revision/对象或资产变化、SDK 标记 stale、取消及迟到结果都不得提交。

加工面板沿用对象的 `output` 和 `laser`，可显式切换“参与加工 / 仅作参考”，不另建图片加工模型。提取后的 path 默认走线雕刻，可改闭合区域填充或外形切割；源图片仍使用 SDK raster 语义，不冒充 vector。全工程 CAM 只处理已启用的对象及边框，其他已启用对象保持原设置；用户主动启用源图时才混合 raster 与 vector，仍受 SDK 既有变换支持范围约束。加工计划、刀路预览和 G-code 来自同一 sourceRevision；后续 OSS、IoT 下载/装载/回零、原有启动确认和单一设备权威进度复用现有链路，不新增摆料或位置确认拦截。验证限定虚拟设备能力，不等于实体机验证。

本轮真实 SDK 回归 `cavo-image-trace-tests` 为 8 passed / 0 failed（含 init/cleanup）：已知带孔 PNG 的毫米边界与填充规则、完整仿射变换、源图及边框输出排除、一次加入撤销/重做、后续变换、保存重开、同修订三种矢量 CAM/非空 G-code、显式混合 raster/vector、取消、过期和空前景失败。原有 `cavo-ink-project-tests` 14 passed / 0 failed；隐藏生产 Main 的 25 项检查全部通过，含可取消、真实临时预览、加入后自动选择、重叠对象切换、工艺与输出按钮接线，0 QML warnings。没有显示/激活窗口、截图、真实模型请求或设备作业，本轮未改下发链路，不重复实云与设备验收；不据此宣称 Core 上下文问题或实体机验证通过。

### 2.3 本地工程索引与封面

2026-11-10 总架构决策：使用宿主私有 SQLite 索引，位于 `QStandardPaths::AppDataLocation`，通过 Qt SQL 的 SQLite driver 访问。不引入服务、ORM 或数据库存储工程几何。工程目录及 SDK 保存结果是事实源，数据库仅保存目录和展示元数据。

- 记录本地索引 id、规范化工程根目录、标题、创建/最近打开/最近保存时间、封面缓存路径及对应已保存快照标识。索引 id 不冒充 SDK 工程 UUID；路径去重不强制转小写。迁移使用简单 schema version，数据库操作不阻塞 GUI。
- 只有新建、已有目录打开或归档导入成功后才登记；启动加载列表，首页取最近若干项，最近工程页面展示完整列表。已有目录打开使用 SDK `create:false`，归档导入保留独立语义；失败/取消保持当前工程及未保存内容。
- 提供创建、浏览/打开、重命名、重新定位和移除索引记录。标题与工程已有持久化名称保持一致；失联目录保留可恢复记录。移除记录须确认，禁止顺便递归删除磁盘工程。不要扫描任意目录并未经 SDK 校验就登记为工程。
- 保存成功后，以刚保存的不可变内容快照生成一次封面；渲染由宿主视口承担，优先复用现有离屏/视口捕获能力，不捕获整个窗口。二维按完整作品范围适配，三维沿用保存时观察方向并适配模型范围，排除编辑及 CAM 覆盖层、默认排除设备参考照片，使用统一中性背景。
- 初始封面采用最长边不超过 960 px 的 PNG，由 SDK 受控写入工程的派生预览位置并随归档导出/导入保留；具体路径、元数据和追加式接口由 SDK owner 在既有工程规格中冻结。宿主可以缓存，SQLite 只索引路径和源标识，不存图片 BLOB。异步捕获返回时核对工程会话及源快照，切换工程、后续编辑或另一保存不得使封面串写；无法取得对应快照时保留旧封面或默认图，不能截取后续未保存状态来充当已保存封面。工程内封面成功落盘后再更新索引，缓存丢失可从工程读取。
- 封面失败与工程保存失败分开报告；封面不生成工程修改、撤销步骤或 CAM 失效，不逐键重绘。空工程用默认封面。
- maker-sdk 不生成图片、不依赖渲染器，负责校验宿主提供的图片、源内容绑定、原子持久化和归档往返。封面属于可丢弃派生数据，不增加工程编辑 revision、不污染撤销/CAM，也不能反向依赖包含其自身的摘要。应用不得直接修改 SDK 的 immutable snapshot 或 HEAD。目录打开和 SQLite 列表先独立修复，封面落盘接口由 SDK owner 追加后接入，不以此阻塞其他工作。

最小检查覆盖：创建后重启可见、打开已有目录、路径去重、失联重定位/移除不删文件、失败打开保留当前工程、保存与封面异步竞争及封面失败不影响保存。采用现有单元/集成测试，不增加截图或录屏流程。

## 3. 结构与少量接缝

```text
QML UI / Qt Models
        |
Qt Application Services + custom QQuickItem
        |-- MakerSdkPort ------> maker-sdk C ABI
        |-- AgentPort ---------> mako-core C ABI -> host mako-tools
        |-- DevicePort --------> iot-app SDK stable native boundary
        `-- CommunityPort -----> maker-cloud community MCP
```

Qt 宿主只负责窗口、输入、视图模型、会话编排和平台资源。领域真相在 maker-sdk；AI 循环在 mako-core；设备事实在 IoT SDK；社区事实在 maker-cloud。四个端口均由 C++ application services 持有，QML 不直接调用 C ABI、网络、文件系统或设备协议。

### 3.1 MakerSdkPort

maker-sdk 的具体符号由 maker-sdk 规格冻结；maker-desktop 只要求一个稳定 C ABI 门面提供以下逻辑能力：

| 能力 | 输入/输出要点 |
| --- | --- |
| 工程生命周期 | 打开/新建工作目录，返回 opaque project handle、revision、错误码 |
| 快照 | 工程摘要、对象摘要、材料布局、资产引用和当前 revision |
| 原子编辑 | command batch + `expected_revision`；全成或全败，成功只递增一次 revision |
| check | 校验候选工程，返回诊断与不可伪造的 checked token，不改变当前画布 |
| refresh | checked token + `expected_revision`；无冲突时一次替换当前快照，否则不改动 |
| 渲染批次 | 视口所需的线、面、图片和选中覆盖层批次；数组/缓冲区有明确所有权 |
| CAM | project revision + 材料布局 + 设备能力，返回预览批次、计划摘要和作业产物 |
| 归档 | 打开/导出社区可交换产物，并返回格式版本、摘要和内容 hash |

ABI 统一使用固定宽度整数、UTF-8 bytes、opaque handle、显式 buffer length 和稳定错误码；分配方释放。不得把 Rust/C++ 对象、Qt 类型、异常、allocator 或未固定布局的 struct 穿过边界。长操作必须支持取消和进度拉取，Qt GUI 线程不得阻塞等待。

maker-desktop 不直接链接 kurbo、Clipper2、usvg、image、VTracer、HarfBuzz 或 FreeType。这些候选的选择、版本、许可证和封装由 maker-sdk 规格负责；一期不提前引入 OpenCV 或三维内核。

### 3.2 AgentPort 与 mako-tools

2026-11-20 Auto 增量（本段覆盖下文历史 schema1／固定模型描述）：新配置默认 Auto；旧配置升级为 schema2，新增 `selection:auto|manual` 与 `model_candidates`，保留原真实模型为优先级 100 的兼容候选。每个候选单独保存模型 ID、优先级、能力和声明来源。网关 `dialogue`／`vlm` 类型声明聊天，`capabilities.tool_calling=true` 声明工具，`vlm` 声明图像；不根据名称推测能力，`multimodal_tool_calling` 不单独代表图像输入，图像生成／3D 生成等非聊天模型排除。未知 ID 不自动补能力。现有目录的 11 个聊天／工具候选是声明，尚非 11 个健康模型。

Auto 要求同一个候选满足聊天、工具及本轮图像需求。无合格候选时保留草稿和附件，提示缺失能力；手动模式仍固定真实模型。宿主经 `mako_submit_input_with_options`／`mako_continue_task_input_with_options` 传 `routing.mode:auto`、`requires` 和候选，不同时传顶层 `model`，不把 `auto` 当上游模型 ID。Core 在单次逻辑推进内按预算切换候选，最多三个不同模型；宿主不重发原目标，也不重放已成功工具。`model_route` 的 selected／failed／succeeded 驱动实际模型和提示，只有后续 selected 的模型确实变化才说“已切换”；恢复历史事件不充当当前路由事实。安全诊断不记录 Key、prompt 或第三方正文；地区 `model_unavailable` 与认证失败分别显示，`budget_exceeded` 明确为步数／资源预算耗尽。

设置弹窗在打开时建立草稿，显式“读取可用模型”完成后仅合并该次连接的目录候选，保留本次手动编辑和移除；取消不落盘。改变地址或 Key 清除旧连接草稿与请求，其他网关的目录不进入当前正式配置。保存通过 `saveRouting` 一次提交完整候选快照，下次发送生效，既有配置路径、0700／0600 权限及原子保存机制沿用。Chat 选择 Auto／固定模型与设置共用配置。现有 `showToast` 显式暴露给 QML，保存与切换成功提示可调用。

当前构建接入 Core `da238d9ce8344e385edaf5d13016e8c5628dd9b8` arm64 release，SHA-256 `92f9851094ae3dad6308ba8eb978c7bade4a2be65ea6799bd10673cfcab94964`，28 个 C ABI，manifest 与 bundle 一致。该版继承 `744f0cf` 的 canonical `detail_ref.key`／`applied_bytes` 分页视图，并保留本轮最新成功写结果，避免失败摘要降级后使用旧状态。完整小结果减少重复包装，大结果预览随预算收缩且保留成功状态和原文 key；不放大窗口／步数、不修改估算或重放成功写。原始完整结果仍在 DetailBook。玻璃场景保留 limit2048、默认窗口及20步预算，逐页重建整个 1107B SDK 结果并与原始详情和 SHA-256 比对，不能靠放宽步数掩盖小页问题。

文字工具成功结果返回实际 `object_id`、`text`、`operation:created|updated|unchanged`、对象数量与新修订；不要求模型再取全场景或字形轮廓才能确认成功。同值更新明确为 unchanged，不额外写入。已通过的 Auto 故障验证在 A 成功写入后收到503，Core改选B结束；三次请求A/A/B、一次宿主写入、一个文字对象、一个原目标，切换前后工程一致。表面文字和板式参数／视图／CAM仍走同一受保护 SDK 链。

验证与录制范围见 [`IoT演示验证步骤`](../../IoT演示验证步骤.md) 的 Agent 部分。此前隐藏生产 Main 的 36 项检查与目录草稿 14 项检查均通过、0 QML warnings；顶部工程标题居中、原型字体及43个SVG加载另有实际组件检查。2026-11-20 新包定向回归为8 passed／0 failed（含init/cleanup）：连续文字更新后失败摘要的下一次实际 HTTP 请求保留同对象、updated及修订5，日志详情与宿主成功结果完全一致；另含Auto写后切换、玻璃分页、桌／盒两轮各10次工具调用与笔画源／PNG／CAM。完整生产 AppController→AgentSession→Core→SDK 的四场景 localhost 探针全部通过：文字两轮自然完成、两次写入／一个对象／修订2→4→5；桌子长度1400mm、爆炸视图、保留6节点／5板件；玻璃缩放、420点预览与保存；蓝色笔画保存重开后可编辑源、源hash和透明PNG有效。以上模型响应来自本地替身，不等同真实模型验收。

已修复的中间版回退：Core `67f8f60` 下桌／盒／笔画曾在首次成功写入后报 `context_budget_exceeded`，笔画用例为7341／7168；独立探针的宿主成功结果仅318B／478B。该故障已由总架构协调Core修复，现有原断言和默认预算在 `da238d9` 上通过，未放宽验收。

此前真网关第一轮约28秒自然完成、第二轮编辑成功但未自然结束的记录仍有效；不能据本地通过宣称新版真网关问题已解决。2026-11-20 新包真实请求被自动审批拒绝，尚未发出：需要用户明确授权将演示提示词和临时工程上下文发送到已配置的 `aimodel-test.highmaker.com`。总架构统一向用户确认，Desktop保持停止，取得授权后再执行有界真网关验证。四场景提示词、玻璃／桌子仅预览、盒子虚拟G-code及手动IoT准备启动边界以该演示文档为准。

2026-11-19 已接入 Core `9774b8370b694e9d33cabed8595195e1cb6aeeb8` arm64 release，SHA-256 `afc99853725ca65b962edc5c3c2a6aeb04d6faeb7ce60e69fbd74fa9ccc4c6c0`，manifest 与 bundle 一致，28 个 C ABI 符号。真实 Core + localhost 假 HTTP + 真实 SDK 的定向回归 3 passed/0 failed（含 init/cleanup），覆盖成功生成工程后 503、没有立即 nonstream 重试、显式继续恢复、成功工具只执行一次且工程 revision/对象不变；新回合可按 Core 预算摘要已闭合历史，不要求把所有旧工具消息原样放回模型。隐藏生产 Main 22 checks/0 failures/0 QML warnings，包含真实等待/摘要阶段、点击重试、SDK 文字副作用不重放，以及连续七次状态读取中每次准备最多一次失败摘要后降级。上游 `no_available_channel` 的实际可用性仍未验证。

2026-11-19 模型暂时不可用：宿主按结构化 HTTP 状态将 500/502/503/504 显示为“模型服务暂时不可用”，兼容旧 Core 的 `internal / retryable:false`，保留原 HTTP 状态和运行库错误分类；没有对应 HTTP 状态的真正内部错误仍按 internal 呈现。不要求清对话、改 Key 或新建工程。保留既有“按当前版本重试”和模型选择入口，切模型后失败回合与重试入口不消失；只由用户触发新回合并重新冻结当前工程上下文，不自动重发工具。按本次故障处理要求，在既有运行圆点之外复用 `model_usage.purpose` 显示“整理上下文…”/“等待模型回复…”，终态清除。安全诊断仅增加白名单 purpose、HTTP 状态、请求观察耗时及关联 ID，不记录凭证、prompt 或第三方原始响应。针对性 QtTest 8 passed/0 failed（含 init/cleanup），隐藏生产 Main 20 checks/0 failures/0 QML warnings；应用构建通过。客户端提示修复不表示上游服务已恢复；新 Core release 的跨 ABI 验证另按实际交付记录。

2026-11-16 左右面板独立：图形二级面板与右侧 Agent Chat 使用独立实例和开合状态，切换左侧工具不搬移或重建 Chat，不丢失草稿、引用及运行回合。按工程保存两侧状态，兼容旧 `secondaryPanel: ai/shape`；Escape 优先关闭获得焦点的面板并回到入口。保持窗口最小宽度 1080px、图形 244px、检查器 236px、画布至少 320px；双开时 Chat 临时收紧到 216px，放宽后恢复偏好，临时约束不写入存储。隐藏真实 Main、隔离设置与本地假 SSE 的探针验证两侧开合、旧状态迁移、多工程恢复、窄宽控件/长消息、实际 Core 回合与停止、拖动持久化及焦点恢复：43 checks / 0 failures / 0 QML warnings。

mako-core 通过现有 C ABI 提供 engine/run 生命周期、文字/图片输入、事件轮询和取消。所有同一 engine/run 的调用和对应错误读取固定在专属工作线程；句柄不进入 QML 或 GUI 线程。

mako-core 是 brain，不内置 CAD/CAM、社区或 IoT 实现。maker-desktop 组装的 `mako-tools` 只转发到本节四个 application service，至少覆盖：

- 项目读取、受限工作目录文件编辑、`check`、`refresh`；
- 读取/修改当前选择与工程对象；
- 生成 CAM 预览、读取设备能力与作业状态；
- 社区浏览、打开和发布；
- 按宿主权限策略下发已经通过前置条件的作业。

工具参数必须是领域数据，不接受任意 C++ 类名、Qt 对象地址、IPC channel 或未限定路径。工具执行结果带 tool call id、工程 revision 和机器可读错误。加工启动使用与手动入口相同的前置检查、权限策略和 IoT 状态机；mako-core 不硬编码第二次“AI 专属确认”，也不绕过宿主已有规则。

mako-tools 的注册/结果回传 ABI、effect 分类和子进程环境清理由 mako-core 规格冻结；在该契约落地前，maker-desktop 只实现端口与 fake contract test，不自造第二套工具协议。

2026-11-15 模型设置：设置 → AI 模型按当前原型提供一个 OpenAI 兼容网关的 Base URL、模型 ID、API Key 显隐/编辑和图像输入能力选项。用户明确授权将 Key 与配置保存到 Maker 自己的 `QStandardPaths::AppConfigLocation/mako.config.json`，此授权覆盖工程准则的默认不落盘要求；不读写独立 Mako 应用的配置。正式界面显示实际绝对路径。JSON 使用 `schema_version=1`、`base_url`、`model`、`api_key`、`image_support`；macOS 应用配置目录权限为 0700，文件为 0600，`QSaveFile` 禁用直接写回退并原子替换。保存失败保留持久化旧文件、内存旧配置及界面输入，重新打开/重启可读取和编辑已保存的 Key。公网 Base URL 必须 HTTPS；本机/内网调试可用 HTTP，不接受 URL 账号、查询参数或片段。此配置不进入工程/归档/社区/TaskMemo、日志或普通诊断。

保存不创建引擎、不发模型请求；发送时冻结一份配置，正在运行的回合沿用旧值，下次发送使用新值。Core JSON 只包含非敏感模型/能力选项，Key 经 `mako_engine_create_with_api_key` / `mako_load_with_api_key` 的独立字节参数传入，不读/写进程凭证环境；旧运行库缺少接口时提示升级。图像能力默认关闭、由用户声明，界面更换模型 ID 后回到仅文字并提示重新确认；带历史图片的会话仍受 Core 对目标模型图像能力的验证，不能通过丢弃历史来迁就仅文字模型。

已存在的工程会话切换配置时，在原引擎空闲后完整 `mako_export(MAKO_EXPORT_ALL)`，载入该工程独立的新任务目录，注册相同宿主工具，成功后才替换旧句柄。原引擎在导出、载入或注册失败时保留，输入和界面消息不清空；完整导出超过 256 MiB 时明确拒绝本次切换，不截断历史。各工程的消息、草稿、任务目录与显式凭证仍独立，持久化只作用于应用模型设置，不增加跨重启恢复工程聊天的产品承诺。导出/载入沿用 Core ABI，未增加依赖或更改 Qt 分发方式。

2026-11-16 公司兼容网关修正：有效 Base URL 与 Key 可先保存，`model` 允许为空并可在 reload/启动恢复；连接可保存与对话可发送是两个状态，发送仍要求已选择模型，草稿保留并引导设置。应用共享设置实例在有已保存有效连接时启动一次异步 GET `/models`，各工程不重复启动；Chat 与设置页共用列表并保留手动刷新/手填 ID，保存与逐键输入不发请求。请求通过 Qt Network，Bearer 使用宿主显式凭证。Chat 模型选择仅在原子保存成功后更新当前项，下次发送生效，不清草稿、历史或图片，不由名称推断或静默更改用户已声明的图像能力。列表没有返回已保存模型时仍保留它。地址/Key 改变使列表与旧请求代次失效，旧响应不能覆盖新连接。认证、不支持、网络和格式错误只显示固定可读信息，不显示任意服务正文；同连接刷新失败或空列表保留上次成功列表，配置与输入保留；关闭设置页取消在途请求并保留属于已保存连接的列表。保存成功关闭弹窗并轻提示，校验/写入失败保持弹窗与输入。请求不进入 Core、不读进程凭证环境，不改密钥落盘路径或权限。

2026-11-16 发送链修正：以本应用独立目录的 `mako.config.json` 为唯一正式配置文件；仅当它不存在时按 `agent.config.json` → `agent.json` 优先级兼容同目录旧文件，校验后以私有临时文件非覆盖式迁移，保留原文件。正式文件存在但无效时明确报错，不回退旧文件或继续旧凭证。空闲回合每次发送前重读配置，外部编辑下次发送生效；失败保留草稿。Enter / 小键盘 Enter 共用发送入口，Shift+Enter 换行，中文输入法组合与长按不触发发送。缺配置在 Chat 状态显示并提供主动设置入口，不强制弹窗。开发构建将三套已配置 native 库复制到应用 Frameworks，避免仅安装产物有 Core 而开发 `.app` 缺库。Core 仅接宿主显式配置与 Key，不读独立 Mako 应用配置；Maker 使用精简 CAD/CAM system prompt，避免通用代码助手说明占满默认输入预算。

2026-11-16 CAD Chat 接线增量：助手按原型位于顶栏右端入口、右侧固定 320px，占用布局宽度；范围条显示当前稳定选区与修订，预设仅填写草稿。工具步骤由真实 host call/completion/cancel 驱动，错误提供按当前版本重试。正常 Chat 不显示内部 workspace 签出/检查/刷新诊断控件，相关 SDK 校验保留。整工程桌子参数补丁/结构化板式盒生成、撤销/重做/保存、板件视图与 CAM 共用原 ProjectSession/SDK 事务；选中单件的整工程重生成、过期修订及后台上下文写入明确拒绝。桌子 router 仍仅预览；盒子显式 `virtualLaserCut` 可得到真实 SDK 虚拟作业，保持 `physicalMachine:false`，不等同物理加工验收。候选方案卡、盒子属性/多视图识别、前板孔与文字编辑、geometryOnly GLB 的 UI 接线仍未完成。

本次消费 mako-core `7263a8bb332c47a7390014ccc2b7114113217cba`（`mako-core 0.1.0`）正式 arm64 release：`libmako_core.dylib` 5,912,432 bytes，SHA-256 `f12ae92fb19ae5ee67a33801f8044b9177bd7831fc5f5c8cd20c55b0298fc20e`。Core 修复 open turn 工具消息被预算降级裁掉的问题；宿主去掉重复 prompt、未选对象/节点全量 ID 与完整 CAM panelProcess，不截断实际工具结果，保留默认上下文 8192、输出预留 1024、`compat_bytes_v1`、安全余量 256，不人为放大预算。`cavo-agent-project-tests` 真实 release + localhost 假网关验证完整 14 工具、已有桌子“你好”、生成 1250mm 桌子后第 2 次 HTTP 的 assistant.tool_calls 与匹配 role:tool、最终回复及保存/重开；另验证范围/revision/undo/redo/CAM/上下文隔离和盒子虚拟作业。仅使用测试配置和假 Key。

2026-11-16 消息排版与发送受理：按 Desktop 原型显示“你 / Cavo”、右/左无边框气泡，正文 12px/1.55、段距 8px、列表项距 3px、消息距 16px。用户消息明确按纯文本保留换行；助手通过既有 Qt `QTextDocument::setMarkdown`（GitHub 方言、禁用 HTML）解析，按 Qt 文档结构分出代码/表格独立横向滚动，不另写 Markdown 解析器、不引入 WebEngine。图片资源不加载，危险链接去除导航，代码空白与原始源文本保留；正文可选复制，另可复制整条原文。选择期间显示快照保持，源文本继续接收流，结束选区后更新；明暗主题同步。工具步骤和重试留在助手气泡中。Agent 成功受理并记录用户消息时清空本次草稿/附件，输入框显式同步会话草稿，不等待模型最终回复；拒绝发送保留输入，提交后的草稿修订和其他工程草稿不受迟到受理影响。验证覆盖 Qt Markdown 结构/安全/段距/未闭合流/复制/主题、隐藏真实消息组件边界，以及真实 Main + 本地延迟假网关的 Enter/按钮受理即清空、预设草稿同步和跨工程恢复。

2026-11-16 助手布局：编辑/加工与 AI 标题栏统一为含底边界 44px，中心对齐。助手与左侧工作区之间的竖向分界提供 7px 命中区，Qt MouseArea 以场景坐标实时调整宽度，不加宽度动画；默认 320、最小 280、最大 560px，并按窗口可用空间缩紧上限，保留画布至少 320px、检查器固定 236px。方向键每次 16px、Home/End 到边界，双击复位；Escape/取消恢复拖动前宽度，释放才提交偏好。宽度通过本应用 QSettings 的 `layout/assistantWidth` 保存，不写工程或 `mako.config.json`，关闭重开及下次启动恢复，窄窗口只约束实际显示宽度。实际 Main 隐藏探针覆盖标题几何、鼠标/键盘/取消/复位、1080px 窗口边界、检查器固定及独立临时布局设置持久化，26 checks / 0 failures / 0 QML warnings。

2026-11-16 规则盒视图与参数增量：从 SDK `finger-joint-box` v1 元数据识别盒工程及 bottom/front/back/left/right/可选 lid 稳定角色，复用同一 Scene3dSession 的整体、爆炸、装配和二维排版。盒子装配按底板、左右板、前后板、可选盒盖推进，不复用桌子角色；查看模式不修改工程。属性按盒子宽/深/高/板厚/指接宽/间隙读取真实参数，经 `generateFurnitureDesign` 重生成并保留其他设计参数、稳定选择与 SDK 历史；允许间隙为零，拒绝过期修订及非数值字段。加工面板区分桌子铣刀预览与盒子显式虚拟激光作业，排版件数从 SDK 审核结果读取，盒子不再显示桌子铣刀参数。新检查覆盖无盖/活动盖真实 SDK 生成、板件角色、非破坏视图、参数联动、undo/redo、保存重开，以及隐藏 Main 的盒子字段、视图入口、二维选择和加工入口；候选方案隔离仍在后续增量。

2026-11-16 生成结果卡与独立方案：`mako__furniture__generate` 默认 `action:proposal`，在独立临时 SDK 工程中创建、生成并保存真实桌/盒板件，完成后在源工程 Chat 中显示真实尺寸/板件数和“打开此方案”。显式修改原工程使用 `action:edit`，共用原生成事务。候选只绑定源 context/revision，不改源场景、历史或标签；生成中及待打开时源 revision 变化永久失效，undo 不复活旧候选。放弃/原生停止不发布结果，迟到完成不能改回可用状态或覆盖停止步骤。点击打开复用既有工程/资产复制与打开机制，保存为独立工程和新标签；打开前刷新输入、等待源事务及 SDK 打开完成时均检查源 revision，源项目保持原样。已打开方案提供“查看工程”；未打开的候选不进入最近工程库，临时工程随会话释放，不引入新版本系统。隐藏 Main 实测 22 checks/0 failures/0 QML warnings；真实 SDK 的隔离/新工程/失效/放弃/停止和打开时输入提交冲突检查通过，真实 Core + localhost 假模型验证默认盒方案工具回传和源桌不变。仍保留完整 14 工具和原预算参数，仅精简重复 prompt/工具说明以保留实际工具结果；不通过增加预算或截断结果过检。前板孔阵列、表面文字与 CAM 接线仍待完成。

2026-11-16 前板孔、文字与表面 CAM：选中规则盒前板后，属性区读取真实孔阵列并支持新增、编辑及移除；孔径/间距/起点以毫米提交同一 SDK 生成事务，保留其他板件孔数据、设计参数与排版坐标，几何越界由 SDK 原子拒绝。前板外表面绑定 extrusion bottom，实例范围使用真实 front node，翻转 X/Z 的局部平面保持外侧文字朝向；编辑入口、画布与加工提示使用“前板外表面”，桌面上表面行为保持。Chat 支持显式 selected_part 前板孔编辑、surface 视图和 bound-surface text，文字仍走 SDK 排字/对象/绑定；回合受理时冻结选区，之后改选不能扩大写入范围。实际 SDK 检查验证 2×3 孔的切割路径、非前板几何与排版不变、非法/过期拒绝、文字输出绑定、surface-local schema v2 CAM 作业和保存重开。全套 Agent 工程检查 11 passed/0 failed；桌子表面回归 4 passed/0 failed；隐藏真实 Main 前板属性/小数输入/实际生成/选区/表面/加工入口 31 checks/0 failures/0 QML warnings。保留完整 14 工具与原 Core 预算，通过精简重复说明和宿主已验证的 schema 下限元数据避免工具回传预算回归，未截断实际结果。带前板文字后的整盒 panel layout CAM 仍等待 SDK 正式范围能力交接；表面雕刻与板件切割分别验证，不混合坐标或宣称物理加工完成。

2026-11-16 整盒排版 CAM 范围接通：正式消费 SDK `0c8ed1681f75b58910d5960e2f99846421c315ed`，arm64 release 4,068,768 bytes，SHA-256 `81d268f2f6d1a322ccac6483c3cf873ba18e2b7c42d71d82920a721d4eeca5e4`；重新配置的 runtime manifest 与开发 bundle 库一致。盒子切割从当前 SDK 排版审计读取稳定 `panelLayoutId`，适配层验证新 capability、互斥范围、同源修订、schema v3 / sheet-layout / 实际审计对象覆盖、预览/计划 hash 和虚拟加工边界。延续前板孔/文字检查，在同一工程同一 sourceRevision 先生成文字 surface-local 作业，再生成整盒 sheet-layout 作业；后者只覆盖真实审计板件、不含文字，场景/修订及全部 output 标记不变。对应 Agent 三个用例 5 passed/0 failed（含 init/cleanup），产品构建成功。此前带表面文字的整盒 CAM 阻塞已解除；仍为 `physicalMachine:false` / `virtual-runtime-only`，未进行实机验收。

2026-11-16 Desktop 气泡复制/引用：按设计 `55dac33` 授权范围移除用户可见“你”标签、保留无障碍角色和助手 Cavo；欢迎、用户、助手、任务及方案消息右下常显 copy/reply 图标，28px 命中、15px 图形、4px 间隔、正文后 6px，沿现有 Lucide 固定提交补入两项 SVG 与校验记录。普通正文复制原始 Markdown，结构化任务/方案仅提取可见业务文字，排除按钮/loading/隐藏诊断；原生 QClipboard 写入并读回一致才反馈成功，不操作原文选区。引用在输入区显示来源/摘要/取消，不覆盖草稿；接受消息保留稳定源 ID 与完整内存引用，只在原引用/草稿修订仍相同时清空。缺配置、忙或 Core 原生拒绝均保留；各 ProjectContext 会话独立。模型收到用户内容中的 quoted_message 数据，system 明确引用不是指令，宿主冻结选区仍执法；模型摘要最多 256 UTF-8 bytes，完整原文不重复塞入 prompt。自动上下文保留身份/修订/选区，重复的设备/CAM/完整参数由现有 status/scene 工具按需读取，工具结果未截断、14 工具与默认预算未变。引用/受理/拒绝与隔离检查通过；Qt Markdown 全套 6 passed/0 failed，真实 Core 原预算/实际结果/冻结范围 6 passed/0 failed，另 4000 字中文引用的方案工具回合 3 passed/0 failed。隐藏气泡组件 29 checks 与真实 Main 欢迎/取消/缺配置/项目切换/真实方案卡 16 checks 均 0 failures/0 QML warnings。仅 Desktop，无新引擎、数据库或消息持久化架构。

2026-11-16 规则板式范例数据：新增 `example/proj/pencil-holder`（90×90×110mm、5 板件）、`lidded-storage-box`（220×150×100mm、活动盖、6 板件）、`open-tray`（240×160×45mm、5 板件），均为 3mm 板厚，板件数量从 SDK 审计/工程定义计算。数据由同一正式 SDK 指接盒事务生成、保存并导出 format v4 ZIP，范例目录使用该导出的权威 manifest/scene/assets；没有将示例硬编码进业务代码，原 4 个范例保留，目录自动加载总计 7 项。封面只投影实际 mesh 顶点/索引及装配 world 变换，通过离屏 QPainter 输出 768×960 PNG，并以 3D capture 绑定保存 head；无网站图片、桌面截图或替代几何。每个范例附 MIT 许可、名义尺寸、实际板件数、制造边界和文件 SHA，激光参数只用于虚拟预览。最终包逐一验证范例目录发现、真实工程复制/打开/前板选中、非破坏装配/爆炸/排版、宽度编辑/undo/保存重开、带许可 ZIP 导入、同一工程真相及 current 原生封面、相同 sourceRevision 的 sheet-layout CAM；三项均通过，`physicalMachine:false`。Cloud 发布交接文件集中在 `/private/tmp/cavo-history-work/box-examples-handoff/<id>/handoff.json`（project.zip、thumbnail.png、LICENSE.txt、SHA/尺寸/边界），由总架构转接现有 editable 发布；本地完成不冒充云端已发布。分格盒、抽屉、动物/飞机/跑车等复杂结构继续等待 SDK 通用板件能力，不发布空工程卡片。

2026-11-16 Chat 运行状态与诊断：按最终 Desktop 设计 `28a38b6` 更新正文为 12px/1.45、段距 4px、列表项距 2px、消息距 8px、气泡内距 6×8px；短气泡随内容收拢。复制/引用位于气泡外，助手靠左、用户靠右，24px 命中、14px 图形、按钮无额外间隔。当前助手气泡正下方按气泡实际宽度居中显示三个淡灰点，独立 10px 行、上下各 2px，无可见状态文字；点径 5px、间距 4px，1500ms 周期、相位 0/225/450ms，在 0/225/450/975ms 时透明度为 0/.5/1/0，之后保持为零；系统减少动效时显示静态点。只绑定真实整轮运行态，正文出现或工具返回不提前结束，实际 done/error/cancel 才停；停止按钮保留，错误和停止结果留在消息旁。`done` 仅称“本轮回复已结束”，不据此宣称用户任务完成。

失败保留 Core 的 `reason`、`retryable`、`http_status` 与安全摘要，预算错误仅额外提取数字；服务正文不直接显示。宿主协议失败取消并释放实际 run，避免错误后继续显示完成，迟到工具结果不交给已结束 run。本机诊断沿应用私有目录 `logs/agent.jsonl`，owner-only，512KiB 主文件加两份轮转。白名单仅记 UTC 时间、随机会话/turn/run、Core request/attempt、工具/call 关联、阶段、耗时、终态、已知错误码/HTTP 状态和固定摘要；非 UUID call ID 记摘要哈希。不写凭证、地址、headers/body、聊天、工程路径、工具参数或结果。Core 当前未暴露服务端 HTTP request-id header，宿主只记 Core request/attempt ID。用户真实故障已从持久终态的白名单元信息确认输入预算溢出及 Core detail_get 分页预算错误循环，尺寸统计已交总架构/Core owner；本次不改变默认预算、完整 14 宿主工具、真实结果或冻结范围，不把 UI 修复称为 Core 根因已解决。相关检查使用隐藏生产组件、真实 release Core/SDK 与本地假服务，未启动真实模型或设备。

本轮必要检查：最终隐藏消息组件 40 checks/0 failures/0 QML warnings；实际 Main 引用/方案卡 16 checks/0 failures/0 QML warnings；Markdown 6 passed/0 failed；结构化终态、脱敏日志/轮转、协议失败停止与引用隔离 6 passed/0 failed（含 init/cleanup）。此前 Core `7263a8b` 的真实 Main + localhost 假服务生命周期检查 36 checks/0 failures/0 QML warnings，覆盖首字前、3 工具完成后、持续 SSE、HTTP401 与自动 fallback、取消、停止按钮及工程隔离；新 Core 预算修复的正式交接与回归单独记录，不混作本项验收。

2026-11-16 预算故障正式依赖更新：总架构放行消费 Core `3574d6af58c8c07a29b1f6e77796b712814a2ece`（mako-core 0.1.0），arm64 release `libmako_core.dylib` 5,912,656 bytes，SHA-256 `d834d9442781262e99ac7fb56434465e6393ff013ce5554edf3439674c1c7f38`；开发 bundle 与 runtime manifest 已核对同一摘要。Core 按剩余 page-in 预算收缩最后一页，耗尽返回 `retryable:false / remaining_bytes:0` 和停止重试指引，机器原因仍为 ContextBudgetExceeded；planner 优先省略可选旧 compaction summary，再减少较新的完整 turn。默认 8192/输出预留 1024、估算器与安全余量、ABI、依赖和完整工具协议未变，宿主未仿制该策略或裁掉真实结果。

正式新 Core 的隐藏实际 Main + release SDK + localhost 假服务回归：真实盒工程执行 check/scene → 两次 Core detail_get → 当前工程 edit → 最终回复，共 4 次模型 HTTP fixture 请求；两页实际 1024/768 bytes 均成功，盒宽真实更新到 320mm，另一个真实工程修订不变，15 个声明（14 宿主 + Core detail_get）保留。19827-byte 实际场景完整保留在 DetailBook，字节长度及 SHA-256 与原 DetailRef 一致，无预算终态错误；24 checks/0 failures/0 QML warnings。新 Core 整轮生命周期、首字前/工具后等待、SSE、HTTP401/fallback、取消及停止按钮/工程隔离回归 36 checks/0 failures/0 QML warnings。未连接真实模型或设备、未重启用户应用；该本地确定性链路不等同所有真实模型任务均已验收。

2026-11-16 显式几何模式导入：本地 GLB/glTF 与社区模型共用 SDK 的 `strict / geometryOnly` 请求；每次默认严格模式，用户明确选择“仅导入几何”后才提交该模式，不在失败后自动重试或在宿主解析/去材质。按 SDK capability 提供选项，首页尚未打开工程时也能取得同一能力；本地对话框冻结工程/root/修订/选区/activation generation，社区选择冻结详情，实际下载仍沿已校验的 artifact 与独立工程副本流程。SDK 的结构化 warnings 原样保留在对应 ProjectSession，编辑面板列出省略的材质/纹理/图片/法线/UV/图元分组和实际外观扩展；下次导入或重开工程清除上次会话提示。原始模型 CAS、节点/实例/层级/变换与原生撤销保存由 SDK 维护，未知或 required 扩展仍拒绝，不新增物理加工许可。

本次正式消费 SDK `862c973a8e31eee4b639cd7203f33ad86246e26e`，checkout `f043da3` 仅文档更新；arm64 release 4,105,632 bytes，SHA-256 `9c74f1b5702c0090fbe4fdc2547862a54d5081c546daff576648f643f0454e21`，runtime manifest 与 bundle 一致。本地真实 SDK 检查覆盖显式模式、严格拒绝/无自动降级、原始字节不变、warning、重复导入、撤销重做/源文件移除/保存重开和 required 扩展拒绝；既有严格导入历史用例也通过。社区 localhost 假服务回归 11 passed/0 failed，覆盖两模式成功、artifact 冻结、摘要/大小/票据/SDK 拒绝、无自动降级、required 扩展失败保留源工程及旧 ZIP。隐藏实际 Main 20 checks/0 failures/0 QML warnings，覆盖首页 capability、默认/显式模式、实际导入/warning、工程切换/详情失效与会话隔离。应用构建成功，无真实 Cloud/模型/设备请求或可见窗口；不把这些检查称为社区所有外部模型或最终视觉均已验收。

2026-11-16 分格盒范例：沿正式 SDK `862c973` 的 `generate-divider-box.json` 生成独立 `example/proj/divider-box`，300×200×150mm、3mm 板厚、5 块外框板件与 2 块交叉隔板；两组底板 `tabSlot` 与一组隔板 `halfLapSlot`、真实 mesh、二维槽轮廓和排版审计均由 SDK 输出，未向 UI 塞轮廓或复制算法。例库按已有目录数据自动发现，共 8 项，原有 7 项及其摘要保留。封面继续从实际 mesh/world 变换离屏投影，绑定已保存 head 后由 SDK 导出 format v4 工程与 current 封面；仅追加格式允许的 `agent/LICENSE.txt` MIT 许可，作者场景/资产字节不改写。

分格盒复用原尺寸编辑与事务、整盒/爆炸/二维排版视图；装配视图新增“装入分隔板”步骤，外框完成后再显示隔板，若有盒盖则最后装盖，不伪造装配求解。普通盒、带盖盒、分格盒、带盖分格盒 4 个数据行相关检查为 6 passed/0 failed（含 init/cleanup），覆盖部件/视图/爆炸、参数修改不丢隔板、撤销重做和保存重开。最终数据包另经真实目录发现、复制打开/选中、只读视图、参数编辑/撤销/保存重开、ZIP 重新导入、current 封面及同 sourceRevision 的 7 板件 sheet-layout CAM 验证；保持 `physicalMachine:false / virtual-runtime-only`。现有交接格式的 `project.zip / thumbnail.png / LICENSE.txt / handoff.json` 已备齐于 `/private/tmp/cavo-history-work/box-examples-handoff/divider-box/`，索引追加该项；这是本地交付记录，云端状态另行验收。大型模型选择弹窗与统一社区来源等 UI 确认稿后接入，不在此自由扩展。无依赖或分发方式变化，沿既有 Qt/Filament 许可结论。

2026-11-16 Agent 玻璃内雕入口：保留 14 个宿主工具，在 `cam.generate` 增加 `glass_points` 与显式 `node_id`，读取当前 SDK 能力，沿已有节点变换、持久内雕 setup、点集/网格采样与 `Scene3dSession` 软件预览操作，不建立第二个 Agent 循环。等待最终 SDK 点计划才完成工具，验证工程、修订及 `planHash`；结果明确 `preview_only:true / job_available:false / physicalMachine:false / virtual-runtime-only`。取消及返回编辑复用手动入口，错误、过期、非法节点和冻结选区越界明确拒绝。正式 Core + SDK、隔离 localhost 假模型的新场景检查覆盖能力可发现、实际变换→420 点计划→保存、真实结果回传、源修订、保存重开、手动续编/撤销及取消；没有模型付费请求、可见窗口或物理设备操作。

2026-11-17 Agent 铭牌文字与失败恢复：同一 `project.apply` 的 `text` 在二维工程创建文字，可用 `object_id` 或发送时冻结的文字选区修改原对象；三维仍限当前绑定表面，显式目标必须属于该表面。复用已有字体排字、SDK 字体资产和事务，不新增工具或生成循环。原始 edits 的目标也按发送时选区执法，后台工程、加工只读及设备作业期间拒绝写入。真实 Core + localhost 假模型验证 MAKER 创建→scene→同 id 改 HELLO→保存→SDK 重开，持久文字/字体/字形/轮廓严格相同，显示别名另行核对；随后撤销重做、手工续改/撤销、既有材料摆放确认与同修订铭牌 engraving CAM 通过（3 passed/0 failed，含 init/cleanup）。绑定表面外文字拒绝且当前表面文字可编辑的检查为 3 passed/0 failed，含 init/cleanup。

宿主向 Core 回传失败时，将领域码映射到 Core 已有 `invalid_arguments / conflict / permission_denied / cancelled / timeout / unavailable / failed`，原领域码保留在 `error.details.studio_code`；UI 和领域完成事件仍保留原结果。已知映射保留领域 retryable，未知码按不可重试 failed；不将失败转换成成功。实际二维文字与三维节点回合均验证：发送后 UI 改选兄弟对象→越界拒绝且工程不变→模型读到 permission_denied 与 unsupported_scope→同回合改回原目标成功，兄弟对象不变（4 passed/0 failed，含 init/cleanup），不再因 host_tool_complete 协议枚举错误中断。

本批消费总架构正式放行 SDK `d2e850ead303a4e6165afc7d57014bd87fe93d11`，arm64 release 4,277,200 bytes，SHA-256 `8498354350f77efdf2cabf9b076852e9c36e82def6ba49ea3ea2cba183e64a65`；Core `5d7e89de90f142f0590506088dd13ddb7f81edb3`，5,928,592 bytes，SHA-256 `93ff12b89a41c952daf7af0a8e18913441012cf8ba411824d1fe39c14ce8b7f2`。玻璃原 32-byte 详情页链路通过不代表大页已通过：保留 `limit:2048` 的真实 14 工具 fixture 已暴露 Core 原子详情页后的 ContextBudgetExceeded（8677/7168），该项待 Core 正式修复后验证；宿主不永久改小页、不增预算、不截断实际计划。

### 3.3 DevicePort

DevicePort 消费 iot-app SDK 的稳定 native 边界，保持 SDK 极简门面：生命周期、通用 `send(method, params)`、事件接收和关闭。相机、job、jog、device 都是 method + params 数据，不为每个动作增加 SDK 方法。

一期需要 IoT 领域提供：

- 设备身份、连接状态、能力集合和 capability revision；
- 相机是否可用、拍照请求、照片引用及照片元数据；
- 照片到毫米工作区的标定引用、有效性和失效事件；
- job 上传引用、download/load/start 及真实 phase/progress/result；
- 断线、重连和最新快照，不重放已经完成的副作用。

照片二进制不塞进协议小消息；优先通过受授权的对象引用或流式数据面取得，控制面只传引用、hash、尺寸、时间和标定元数据。具体 method 与 payload 归 iot 协议/SDK 规格冻结，maker-desktop 不修改协议核。

Desktop 已消费 iot-app C ABI 的通用 send/recv；响应成功值读取 `response.ok`，协议错误读取 `response.err`，传输失败读取 `type:failed`。作业只要求主设备连接，相机为独立可选能力；无照片时可手动确认材料位置，使用照片时仍要求标定有效，不生成假照片、假标定或前端自增进度。

加工页“准备加工”复用实际 SDK CAM 和对象存储：生成可执行激光 G-code → 上传 → 短期下载票据 → 设备下载 → guarded load → home。冻结 `{ownerContextId, projectRevision, planId, artifactHash, jobSha256, jobSizeBytes, deviceId, runtimeId, jobId}`；上传字节的摘要/大小必须与 SDK reader 原始结果一致。设备连接后请求 get_status，作业和位置分别按 `(runtime_id, device_seq)` 排序，两个投影齐全才连接就绪。下载受理冻结 jobId；load/start/cancel 均携带同一 ID，重复事件不重复副作用。

只有匹配作业已 loaded 且收到 home 请求之后更新的权威 homed，才打开既有启动确认框，默认焦点为取消。等待确认期间没有 start；取消仅保留 ready_to_start，不自动重弹，用户可主动重开。显式确认时再次检查工程修订、计划、产物摘要、runtime/job 和当前回零状态，合法才发送一次 guarded start。准备可取消，设备端取消/停止等待真实终态；断线保持来源归属和 terminal_unknown，恢复只读快照，不隐式重放下载、回零或启动。进度来自实际上传字节与设备事件，load/home/确认只显示状态，设备加工百分比只有一条进度条。router、玻璃点计划和表面软件预览均不冒充可执行作业。

2026-11-17 验证：27 项设备专项、9 项宿主归属/确认/取消/产物篡改检查、6 项相关单元检查通过。生产 Main offscreen 实际生成 15130 B 激光 G-code，经真实 Cloud/OSS（8080）和 MQTT（1883）到 C 虚拟设备，完成 download/load/home → 等待确认且零 start → 取消不启动不重弹 → 主动重开/显式确认 → 单次 start → 权威 running/finished100%；31 项检查通过、零 QML 警告。该结果是 simulated 虚拟设备证据，不是物理设备验收。

本机体验使用仓库的 `qt/run-device-demo.sh`，运行时私密加载 Cloud owner 提供的开发环境，进程内构造 App B 配置，只连接 main A，不配置 camera。脚本不保存或打印凭据。该预配置开发身份仅用于联调，不当作真实登录/绑定；账户登录、认领与设备选择使用下述独立入口。

连接诊断区分启动未配置、SDK 加载/配置错误、MQTT 连接/鉴权失败，以及 MQTT 成功但主设备未返回快照。等待两份快照超过 10 秒或 get_status 失败后退出 recovering，关闭回调保留首个安全错误原因；recovering 期间可主动“重新同步”重发 get_status，设备恢复或更换 runtime 后重新同步独立的 job/position 水位，未知作业不重放任何加工副作用。Cloud/对象存储错误单独显示，不当成 MQTT 连接错误。

IoT 诊断追加到应用私有 `logs/iot.jsonl`，每份上限约 256 KiB，仅保留当前文件及 `.1` 备份，权限为仅文件所有者读写；同一安全记录也写 stderr。配置只记录是否齐全的布尔字段，另记录 SDK 就绪、MQTT 成功、快照同步、请求 method/request_id、固定错误码、runtime 切换及终态；不记录配置值、原始 FFI 错误串、params、URL 或凭据。macOS 默认路径为 `/Users/qy/Library/Application Support/Cavo/Cavo Studio/logs/iot.jsonl`（一般形式由 QStandardPaths 按当前用户计算）；显式 `CAVO_IOT_LOG_PATH` 可覆盖路径。旧运行进程没有此持久日志，补丁不会热修改用户进程。

2026-11-19 日志补齐：账户 initialize/login/list/claim/enrollment 的请求与 HTTP 回执以随机 `correlation_id` 关联，记录固定 operation、HTTP 状态、耗时与超时；另记登录/认领/授权语义接受或白名单失败码。作业票据和真实 PUT 同样记录关联 ID、状态、耗时与产物字节，MQTT ACK 关联 request_id/method 与耗时，双快照和准备超时保留当前 runtime/job/phase。配置无效时仍不记配置目标值；有效设备与明确账户操作可记白名单 device_id。不记录账号名、密码、JWT、PIN、secret、签名 URL 或原始 payload。磁盘构建包含补丁不等于用户正在运行的进程已加载，也不等于真实账户完整加工链已通过。

2026-11-19 真实账户闭环验收：生产对象链接的 offscreen 探针使用独立随机账户及独立虚拟设备 8791，账户凭据仅由 Cloud 父进程内存经子环境注入，测试客户端凭据使用内存 store，不写用户 Keychain。真实 login → claim → list → 第二客户端 enrollment → App SDK MQTT 双快照 → SDK CAM → JWT 文件票据/OSS PUT → 设备 download/load/home → 显式确认 start → 权威 finished100%，27 checks / 0 failures / exit0。15130 B 上传产物的大小及 SHA256 与 SDK G-code 完全匹配，download/load/home/start 各一次。首轮停于旧 LAN OSS 地址的 PUT 超时，由 Cloud 修发布地址；第二轮停于探针重复请求已打开的确认，修探针用法，不修改产品保护。证据 `/private/tmp/cavo-history-work/account-real-chain-final.log`、`account-real-chain-final-iot.jsonl`（282 条安全记录），设备日志 `/private/tmp/cavo-iot-panel-e2e-third/service.log`。用户 Studio、A/8787、用户8788未操作，前两轮独立身份与日志保留；本结果是虚拟设备、真实 Cloud/MQTT/OSS 的业务闭环，不是物理设备、可见 UI 或系统 Keychain 验收。

2026-11-17 下载等待修正：下载票据到达后，先单次 `get_status` 同步当前 job/position 双快照，再冻结本次 runtime 下发；不轮询。主动读取快照不视为传输断连。准备阶段 15 秒没有收到设备权威事件时保留 workflow/旧作业归属，明确显示结果未知和重新同步入口，不自动重发 download/load/home/start。下载与加工共用一条设备进度：下载有可信 received/total 时显示实际字节比例，无总长时为不定状态并显示已收字节；load/home 只显示步骤。旧准备归属失效时显示具体原因，当前权威 running 进度仍保留。

同一 owner/当前工程、revision、plan、SHA/大小及主设备均匹配，且 simulated、从未发送 start、连接与双快照就绪、runtime 确实变化、权威 phase 为 empty/downloaded/loaded/finished/failed/cancelled 且非 homing 时，既有确认框提供“放弃旧准备并重新准备”。确认时重查全部条件，仅放弃本地旧准备，重新上传/申请票据/同步/下载/装载/回零，最终启动仍需另行确认；不伪造设备 cancelled，不接管新 runtime 的现有 job。仅此未启动模拟准备的 runtime-only 变化保留冻结产物供恢复校验；真实断连、设备能力/标定/工程变化及物理设备仍按原规则使 CAM 失效。日志补充 SDK 生成、上传字节/摘要核验、票据是否有效、download ACK、独立水位/事件接受或丢弃原因、冻结与观测 runtime/job、派发状态转换和未知原因；上传失败仅记录 AssetService 固定错误码白名单，所有字段仍经安全白名单过滤。

#### 3.3.1 Desktop 账户与设备接入首版（2026-11-18）

总架构已 review 并授权实现。权威接口沿用 `maker-cloud/services/user` 的 `mvp-account` 与 `internal/facade`、`maker-cloud/services/iot/docs/spec/device-onboarding-mvp.md` 与 `internal/deviceclaim`。设备侧参照 `iot-kit/sdk/docs/spec/device-claim-mvp/README.md`，信道边界遵守 D15，不另建账号、认领或加工协议。

账户与设备入口位于首页左侧“设备”和工程顶栏“设备”。面板复用现有主题、字体、控件与内部滚动，支持最小窗口。云首版实现：

1. User Streamable HTTP MCP `initialize → notifications/initialized → account.login {name,password}`，支持 JSON/SSE 响应。无账号时在同一面板点“没有账号？注册”，复用账号名和密码字段点“注册并登录”；调用既有 `account.register` 成功后才继续正常登录与设备列表。重名提示更换账号名或切换登录；空输入和服务异常停止，不在注册或登录失败后自动创建、重试或覆盖账号。密码仅请求期间在内存使用，提交、切换模式与关闭面板时清空输入，不保存或记录；JWT 仅会话内使用，核对返回 `sub/user_id/exp` 后管理本地过期，签名和授权仍由服务端执行。退出/过期取消旧请求代次，JWT 不落盘、不进入 QML model。2026-11-19 注册入口检查：账户 fixture 18 passed / 0 failed（含 JSON/SSE 注册后登录、重名、无效输入、服务错误及登录失败不注册），生产 Main 隐藏界面 15 checks / 0 failures / 0 QML warnings；未操作用户 Studio 或真实设备。
2. `POST /v1/device-list {token}` 返回“我的设备”，分别显示 Cloud presence、绑定状态、本机连接/双快照状态。空列表、请求失败、未登录分别显示；不将 Cloud online 当作 Desktop 已连接，不用列表 runtime 快照伪造本机加工进度。
3. 输入设备 ID 和八位 PIN（保留前导零），显式确认后发送既有 `device-claims` DTO。PIN/claim token 二选一；错误 PIN 不自动登出，不循环重试。过期、次数耗尽、归属冲突保留稳定错误类别。认领成功仅刷新列表，不自动连接或启动。
4. 每个 Cloud origin/账户持有本机稳定随机 App ID 和 32 字节随机 base64url secret，首次认领前写入 macOS Keychain。Keychain 同时保存该客户端已获得的 broker 元数据与选中设备；读取/写入失败不发送认领或连接，不生成替代身份覆盖旧凭据。不同账户隔离，不保存密码/JWT/PIN/claim token，不共享手机或 App B 的 secret。
5. 从真实账户列表选择设备。已有本机认领/授权记录时复用对应凭据；另一客户端首次使用调用 `POST /v1/device-app-enrollments {token,device_id,app_id,app_secret}`。校验返回设备、App username/topics、broker endpoint，生产要求 MQTT TLS，开发只放行 loopback 明文。重启后必须重新登录、读取账户列表并显式选择连接，不自动恢复作业。
6. 复用一个活动 `DeviceSession` 和既有 job/position 投影。空闲切换时在原 worker 线程关闭旧句柄/owner，再重配；旧 worker 回调有代次校验。准备、运行、等待启动确认、终态未知、正在同步时阻止设备/账户切换及退出；观察到外部运行作业后断线也保持切换阻断，直到新权威快照证明可切换。JWT 过期保留活动作业的监视/停止能力，禁止新文件授权，空闲后释放过期连接。切换、重连、重启不重放 download/load/home/start。
7. 账户文件票据使用既有 `/v1/files/uploads`、`/v1/files/downloads` 加 `Authorization: Bearer <JWT>`，不同时发送开发 owner header。账户请求绑定已配置 IoT origin，不将 JWT 交给二维码地址或任意社区资源主机。开发 App B→A 与既有社区开发 profile 保留；进入账户路径后不静默降级为 demo-owner，只有显式切换开发连接才恢复预配身份。

连接码严格消费 Cloud 冻结格式：

```text
cavo://device-claim/v1?cloud=<encoded-origin>&device_id=<encoded-ID>&claim_token=<encoded-short-token>&expires_at=<encoded-RFC3339>
```

当前提供粘贴、解析、预填与显式认领；校验字段唯一、版本、可信 origin、短 token、时区与有效期。来源是设备屏幕/本机控制台的真实短期码。未实现二维码图片/摄像头解码，不展示假扫码按钮。macOS 图片解码候选为系统 Vision framework；摄像头与相关插件另行 review，不新增第三方依赖后再报备。

“附近设备”与“我的设备”分开，前者不要求 Cloud 登录。当前仅保留手输地址核对入口，并明确尚未连接；SDK 发现/配对/Transport 契约未交付前，不自定义 mDNS 服务或把 8787 调试面板当 LAN 控制，不将云 QR 当作离线配对凭据。完整 LAN 要求脱离 Cloud/OSS 的真实文件传输和加工，复用同一设备身份/Frame/状态，不以发现或 jog 代替整链验收。设备注册和 presence 仍由设备 host 实现，Desktop 不持有 device secret；注册设备 camera 身份仍属上游契约范围。

非敏感 runtime profile 增加 `deviceAccess.userMcpUrl` 与 `deviceAccess.iotOrigin`；可用 `CAVO_USER_MCP_URL`、`CAVO_DEVICE_API_ORIGIN` 显式覆盖。云接入复用 Qt Network/既有 iot-app ABI，安全存储使用 macOS Security.framework，无新增第三方包。账户接口用回环 HTTP/SSE 夹具测试，设备安全沿用真实投影专项检查；Keychain 的系统交互及已部署 Cloud 的真实账号全链由联调验收确认，不把夹具结果当作部署通过。

本轮构建通过；账户接入 11、设备安全 45、运行配置 12、宿主加工归属/确认/取消 15 项通过，V2 静态契约通过；隐藏实际 Main 检查 171 项通过、零 QML 警告。均未启动第二个 App B、未重放用户作业、未操作运行中的用户窗口。

### 3.4 CommunityPort

CommunityPort 通过 streamable HTTP MCP 使用 maker-cloud 社区能力，并复用现有 user JWT 与授权，不建立新账号系统。Qt UI 和 mako-tools 调用同一个 CommunityPort。

正常应用启动从构建所选的非敏感 runtime JSON 资源加载社区与对象端点、owner；默认构建未配置，本机开发显式选择 local-demo profile，不隐式绑定生产包到本机转发。运行时 CAVO_RUNTIME_CONFIG 可选外部同格式文件，既有三个端点/owner 环境变量优先覆盖，发布 token 仍只走既有环境凭证。AppController 统一配置社区封面与工程下载；进入社区及错误重试重读配置并触发真实列表请求。配置错误、未配置、连接失败与真实空列表分别呈现，不将未发请求误报为社区无作品。

一期直接使用已有语义：

- `work.list`：分页浏览作品摘要；
- `work.get`：取得作品详情、预览和产物引用；
- `work.publish`：发布标题、描述、预览和工程产物引用。

社区浏览沿用 `work.list` 的 offset/limit 自动续页并按 work_id 累计去重；当前云端只返回 items，没有 total，遇到不足一页后才将累计数量视为本次浏览总数。满页但无新增作品时停止并报错，防止服务忽略 offset 导致循环。现有状态位置显示作品数量，不新增分类或管理交互。刷新、详情切换及更换端点使旧浏览响应失效；详情 work_id 必须与请求一致，发起新详情时清除旧详情及其可打开状态。

封面通过现有对象票据下载，保留 8 MiB、SHA-256、单边 8192 px 和总计 16777216 像素限制，完整解码成功后才供 UI 使用。接受声明为 image/png 或 image/jpeg 且实际解码格式相符的内容，缓存分别使用 .png / .jpg；封面状态按摘要、MIME 和大小隔离，避免错误声明借用另一描述的成功结果。缺失封面保持缺失；只有满足既有工程归档契约的详情才提供打开入口，纯灵感图片只浏览。此批不包含 work.update 的部署或验收。

“打开”是 maker-desktop 的组合动作：`work.get` -> 受权下载 -> 校验 hash/格式版本 -> maker-sdk 打开为新的本地工程。下载或格式校验失败不创建半工程。发布先由 maker-sdk 对当前 revision 执行 check 和归档，再上传产物，最后调用 `work.publish`；本地保存与云端发布是两个明确状态。

社区当前只保存产物引用，产物上传/下载 URL、hash 与生命周期仍需 maker-cloud 规格统一。未登录时可以按服务策略浏览；发布必须使用有效身份。点赞、评论、关注、删除管理和 Web 页面不进入 maker-desktop 一期。

## 4. 工程、并发与 CAM 有效性

### 4.1 唯一工程真相

maker-sdk project handle 是当前会话的唯一工程真相。QML model、视口批次、属性面板、AI 和 CAM 都携带同一个 `revision`；Qt 宿主不复制第二份可写 SceneStore。

工程工作目录由 maker-sdk 定义，包含可检查的工程数据和资产。AI 被允许在该目录内编辑，但只能通过宿主限定的文件工具，不能越出项目根、跟随逃逸 symlink 或直接改应用配置/密钥。

### 4.2 手动与 AI 交替

1. AI 开始修改时记录 `base_revision`，在工程工作目录内创建同事务候选区。
2. AI 的多次文件编辑只改变候选区，不改变当前画布。
3. `check` 完整解析候选工程，成功后返回绑定内容 hash 与 base revision 的 checked token。
4. `refresh(checked_token, expected_revision)` 只在当前 revision 仍等于 base revision 时原子提交，并形成一个撤销检查点。
5. 若期间发生手动编辑，refresh 返回 `revision_conflict`，当前工程与画布不变；AI 可重新读取后重做，用户也可丢弃候选区。
6. 解析失败、校验失败、取消、工具超时和磁盘错误均不得留下部分刷新。

手动命令同样携带 `expected_revision` 并原子提交。UI 只根据成功结果更新 selection/model；失败时显示可行动错误，不猜测部分成功。

### 4.3 CAM 失效规则

CAM plan 必须绑定：

```text
project_revision
material_layout_id
device_id + capability_revision
workspace_id + calibration_id
process_parameters_hash
```

任一项变化，旧 CAM 立即标记 stale，不能继续启动。重新生成后，预览与 IoT 下发使用同一 plan id 和 artifact hash；不能预览一份、下发另一份。

### 4.4 多工程 Tab 保留上下文

2026-11-12 方案已由总架构审阅放行，2026-11-13 按本节实现并完成离屏验证。本节补齐既有顶部工程 Tab 的宿主实现，不重新设计界面；三维工程沿用 [三维场景实施规格](../3d-scenes/README.md)。范围限于同一窗口、本次应用运行中的多工程上下文，不增加工作区恢复文件、多窗口、后台并行 AI 或任务队列。

**现状与复用。** 当前 AppController 只有一套 ProjectSession / Scene3dSession / LayoutSession / ProcessSession / AgentSession，Main 也只有一个工程 Tab。ProjectSession 已各自拥有 MakerSdkWorker 和专属线程；MakerSdkAdapter 持有自己的 SDK 实例、真实 project handle 及 undo/redo 栈，但打开另一目录会释放原 handle、清空历史。因此可以复用这些类，新增一个薄的 `app/shell/ProjectContext` 组装对象按工程持有它们，由 AppController 管理上下文集合及当前项。切换只更换当前绑定，不再次调用 SDK open，不通过保存/重开或复制 scene JSON 伪造上下文保留。独立实例使用既有 ABI；代码阶段检查两个真实 handle 同时存活及交替编辑，若运行库拒绝该生命周期则如实上报，不改 SDK 业务实现绕过。

| 归属 | 本次保留内容 |
| --- | --- |
| 每个 ProjectContext | 不变的运行期 contextId、规范化根目录；独立 ProjectSession / worker / adapter / SDK project handle、revision、dirty、undo/redo、AI 工作区候选及请求表 |
| 每个 ProjectContext 的派生会话 | LayoutSession 的照片/材料显示状态；ProcessSession 的本工程计划、产物和 stale；Scene3dSession 的节点选择、表面目标、整体/爆炸/装配/排版、点预览/播放位置/剖切状态 |
| 每个 ProjectContext 的交互状态 | 二维选择、比例约束、照片可见性、左右面板与编辑/加工 Tab、必要滚动位置；二维/三维各自的视口状态，不存第二份可写工程几何 |
| 每个 ProjectContext 的 AgentSession | 消息、文字草稿、待发送图片及其不可变临时预览、mako engine/run 与独立 taskdir；engine 仍在首次发送时启动 |
| AppController 共享 | 单一设备连接与权威作业状态、社区/对象服务、最近工程 SQLite 索引、主题、一个窗口及当前上下文入口；不按 Tab 复制 DeviceSession 或完整 AppController |

**切换与视口。** `app.project / scene3d / layout / process / agent` 从 CONSTANT 改为随当前上下文通知的只读属性，切换时统一更新，所有操作入口先取得发起上下文。QML 复用现有中央二维/三维视口和原型 Tab，不为每个工程常驻一棵渲染树。切换前取消尚未提交的拖动/缩放/旋转暂态；文字或属性字段的已完成输入先提交到原上下文，若产生 SDK busy 则等待该操作成功再切换，失败保留原 Tab 与输入；输入法组合尚未结束时暂缓切换，不截断预编辑。选择只在原工程仍存在对应对象时恢复。

三维视口需给现有 SceneCamera 增加小的状态读回/恢复接口，按 contextId 缓存实际相机，绑定新 session、适配视口后恢复，不能被后到的自动 fit 覆盖；材料可见性和移动工具同属原上下文。点播放切走时暂停并保留位置，返回不自动续播。二维当前只有按工程 canvas/表面范围计算的适应视口，尚无独立用户 zoom/pan；本批保留其真实范围、选择和已有工具状态，不把自动适应宣称为已实现自由缩放/平移，也不顺便补新交互。

**Agent 与待发送图片。** 每个上下文拥有自己的 AgentSession 和运行期唯一 taskdir，不能继续让多个 engine 共用当前固定 `agent-task` 目录。文字草稿从单个 QML TextArea 移入所属会话；切换后消息、草稿及待发送图片恢复原工程内容，不把 A 的图片带到 B。现有图片输入的 `inputRevision` 拆清用途：切换/隐藏只使选择器 token 失效，保留草稿及图片；显式移除、发送接收确认等仍按既有语义清理。不能沿用当前离开 workspace 就 clearImage 的全局钩子。每个 Agent 的 host-tools 连接固定来源 contextId，request_id 即使在另一 engine 重复，也只能把结果回给原 Agent；project 工具仍校验原工程 expectedRevision / workspace token，不能在回调中重新读取 active project。设备副作用仍经过共享设备入口及同一前置检查。

**未保存内容、路径与关闭。** 普通 Tab 切换及新开另一工程不销毁原上下文，所以 dirty 工程无需弹保存/放弃确认；未保存内容与撤销栈原样留下。现有替换单会话的切换确认应改为上述保留语义，不能每次切换都强制保存。打开已有路径先使用 `canonicalFilePath` 及既有路径规范化去重，不强制转小写；symlink 别名、最近工程入口、已隐藏 Tab 都复用同一上下文。尚在打开的路径也登记 pending，防止连续点击创建第二个 handle。新建/导入只在 SDK 成功后加入可见 Tab、更新最近工程；失败保留原活动项，释放失败候选。

Tab 关闭 X 按原型在 hover/键盘聚焦时显示，触摸常显。关闭活动或非活动 Tab 都先确认，目标绑定 contextId，取消为默认焦点，Escape 等同取消。干净工程确认关闭；dirty 工程提供“取消”“保存并关闭”“关闭标签并在本次运行保留修改”，明确未保存内容不会在退出后恢复。保存失败、期间 revision 改变或仍有操作时不关闭。关闭只隐藏该 Tab 并保留本次上下文/历史/草稿，重开同一路径仍可继续；不删除工程文件。关闭当前项后优先选择右邻、再左邻，没有可见项则回首页；关闭非当前项不改变当前绑定。退出应用时同一保存/放弃/取消策略检查全部保留上下文，包含隐藏的 dirty 工程；不增加跨启动恢复能力。

**运行中规则。** 最小版本不引入后台并行编辑编排：当前工程 SDK 写操作、保存/导入、CAM 或点预览生成尚未终结，或当前 Agent 回合仍运行时，切换、新开、关闭请求明确拒绝并保留目标；用户可经已有停止入口终止 AI/可取消任务并等待终态。CAM 已 ready 时可正常切换，计划保留在来源 ProcessSession，回到该工程仍检查原 revision/参数/设备能力/标定；切换本身不使另一工程的计划有效。共享设备能力、工作区或标定变化须使所有相关上下文的计划失效，并在启动前再次校验，不能只通知当前项。后台只读 mesh/点资产读取或封面派生返回不要求阻塞切换，但必须归还原上下文。

共享拍照、社区工程下载/导入、发布、IoT 作业上传/下载/装载/启动链沿用当前 workflow 锁，不在事务中切换、新开或关闭 Tab。本应用下发的设备作业显式冻结 `{ownerContextId, projectRevision, planId, artifactHash, deviceId, jobId}`；设备运行、停止待确认或断线后终态未知时保持来源上下文，直到设备权威终态确认，不能因隐藏 Tab 或超时猜测结束，也不自动停止真机。延迟设备事件按原 jobId/owner 处理，不能给后来选中的工程授予启动许可或更新其 ProcessSession。此批没有真机执行验收。

**异步隔离。** contextId 不由可复用的路径、对象 ID 或 revision 代替。工程任务在发起时捕获上下文的弱引用、生命周期标识、requestId 与必要 sourceRevision/hash；返回只更新仍存活的来源上下文。切换后 A 的合法只读/封面结果可以完成 A，不能写到 B。文件选择器、属性编辑、确认框另冻结一次激活 generation，A→B→A 也拒绝旧交互；仅比较 root/revision 不足够。关闭使旧交互 token 失效，实际释放上下文后旧异步返回直接丢弃。尤其要修正 ProjectCoverRenderer 的异步闭包：捕获原请求 ProjectSession 与保存快照，不能通过回调时的 `root.project` 给当前工程完成封面。

**必要修改面。** AppController 与 `app_controller_projects` 管理上下文/Tab 索引及切换/关闭事务，现有工程编辑方法仍转发原领域会话；ProjectContext 负责组装与项目级信号，不建立通用会话框架。Main 的单 Tab 改为原型同款 model，工程服务绑定用统一 current-context 通知，交互状态移入所属上下文；没有活动工程时首页与壳层读取须作空值保护，工作区不绑定不存在的会话，不隐式新建工程兜底。AgentSession 接收独立 taskdir、保留草稿及仅失效选择器 token 的入口；SceneViewport / SceneCamera 接最小状态恢复；ProjectCoverRenderer 和共享设备/发布/下载流程固定来源。ProjectSession / adapter / LayoutSession / ProcessSession / Scene3dSession 继续使用现有行为，只补必要来源校验，不重写领域能力、不新增依赖。

最小验收场景：

1. 两个真实工程 handle 同时存活，各编辑一次；A→B→A 后内容、revision、dirty、undo/redo 和选择独立，撤销 A 不改变 B；错误打开第三工程不影响它们。
2. 二维、玻璃和桌子来回切换，含相同对象/部件 ID：恢复实际视口、表面目标、整体/爆炸/装配/排版与点预览位置；临时手势不带入另一工程，不自动修改作者矩阵。
3. 两个本地 Agent ABI fixture 会话分别保存消息、文字和待发送图片，taskdir 不同；同名 tool request_id 只回原上下文；切换/关闭重开不串图，过期选择器在 A→B→A 后仍拒绝。
4. dirty 切换不丢输入、不强制保存；关闭 X 的 hover/焦点、取消/Escape、保存失败、非活动 Tab 关闭、隐藏后重开及退出时的未保存检查正确；同目录/symlink/连续打开不重复创建 handle。
5. 延迟 mesh/点资产/封面以及旧选择器、编辑失焦、保存确认返回均不污染新活动项；封面仍绑定原已保存快照，释放后的回调无效。
6. CAM 生成、AI 运行和共享 IoT/workflow 锁均经实际入口拒绝切换/关闭；终态后恢复，既有 ready 计划分别保留且继续按来源失效；设备延迟终态不串归属。以状态/契约及离屏 Qt 事件检查，不做截图、录屏或真实加工。

2026-11-13 实施验证：`cavo-project-tabs-tests` 覆盖两个同时存活的真实 SDK 会话、同对象 ID 的独立撤销、规范路径/symlink/pending 去重、失败打开/新建、确认时修订变化、隐藏后重开、保存失败及退出检查；Agent fixture 检查独立 taskdir、草稿/图片/消息、过期选择器及同名工具请求返回原 engine。玻璃双工程与桌子、二维切换检查点预览暂停位置、剖切、整体/爆炸/装配/排版和表面目标保留；延迟真实封面归还来源工程。真实软件 CAM 与本机 HTTP/设备消息 fixture 检查 generating 拒绝切换、ready 可切换、共享连接/能力变化失效、未知终态保持来源锁、错误 jobId 不解锁，以及上传后计划变化阻止下发。发布缩略图准备也纳入同一 workflow 锁，不在等待回调时切换来源。

实际 Main 的离屏 Qt 事件检查覆盖 Tab 关闭点击/Escape/邻项选择、属性失焦先提交原工程、A→B→A 草稿/图片与选择恢复、相机/材料可见性恢复、过期目录选择器及候选新建失败提示；仅一个中央 SceneViewport，QML warnings 为 0。标题居中已有独立修复，此批不重复其验收。图片输入回归保持通过。验证限定于离屏软件模式、真实 SDK 与本地 fixture，没有真实模型请求、截图/录屏或真机加工结论。首页的壳层上下文始终未打开，不隐式创建 SDK 工程；关闭最后一个可见 Tab 返回首页，已隐藏上下文仍供本次运行重开与退出检查。

本批继承的 LayoutSession 与旧 session_tests 修改由其原 owner 继续保留，AppController 的 CAM 参数及迁入 ProjectContext 的布局绑定按 hunk 隔离，未混入多 Tab 提交。除工作树集成验证外，另从 Git index 导出不含这些继承修改的副本构建应用与多工程测试，验证提交可以独立使用。

SDK checkpoint/historyReplay/subtree 交付不是保留多 handle 的前置条件。消费顺序为：先在现有 adapter 统一接 checkpoint/historyReplay 并回归既有二维/AI 刷新历史，再接 GLB 导入及 subtree 删除撤销，最后接家具整体再生成撤销，并用两个工程上下文检查历史归属。不用宿主 scene 拷贝填补 SDK 能力。

2026-11-13 已消费 SDK `fdbe293`（含 `35d9fae`）的 `transactionHistory` 能力：adapter 在同一可见历史中保存普通编辑和不透明 `checkpointId`；原生记录通过 `undoTransaction/redoTransaction` 回放，普通逆编辑仅在存在原生 redo 时带匹配的 `historyReplay.preserveRedoCheckpointId`。新分支清 redo，失败不移动宿主栈；未改变的 refresh 不增历史。GLB 导入、家具重生成不再清空历史，保存保留历史，新 handle 重开不保留。原始 `add3dNode/add3dDefinition` 仍沿旧 SDK 能力边界重置历史，不承诺通用新增节点逆编辑。

模型子树删除复用现有属性面板按钮、确认框、取消默认焦点与撤销入口。确认冻结 nodeId、revision、root 和 activation generation，过期交互拒绝；绑定表面仍有对象时由 SDK 原子拒绝。所有宿主入口均拒绝 `keepUnbound`，不增加解绑选项、gizmo 或依赖。SDK 动态库验证值：3,570,928 bytes，SHA256 `02b51c0ae85ef3555e1b663129a8805d8e804717478f929758350d5ca5631eee`。

真实 SDK 检查覆盖多个原生检查点与对象/标题/边框/三维矩阵的完整双向混合链、AI refresh 和无变化 refresh、点材料设置回放、GLB 源文件删除后的恢复、共享 definition/节点顺序、绑定内容删除失败、家具参数/部件矩阵/表面内容恢复，以及两个同时存活上下文内相同原生检查点编号的隔离。实际 Main 离屏 Qt 事件检查覆盖删除确认、Escape、撤销恢复、过期 revision 和 A→B→A generation 拒绝，QML warnings 为 0。检查使用离屏软件模式，不做可见窗口、截图、录屏、模型请求或真机加工。

首次图片/字体资产的 `importAsset` 检查点与引用对象的编辑合为一个用户历史项：undo 先逆对象、后撤销资产；redo 先恢复资产、再恢复对象。对象创建若同时触发 `space3dSchemaUpgrade`，组合项包含资产与整批升级两个原生步骤，不能重复记录普通逆编辑。SDK redo 栈顶按实际原生回放更新，组合项中间的普通回放也使用正确的 `historyReplay`，不再从尚未整体移动的可见历史项猜测 SDK 栈顶。

首次表面/点设置升级按 `space3dSchemaUpgrade` 整批作为原生记录；显式 undo 精确恢复迁移前的 typed schema、format 和对象。后续普通删除仍不自动降级。重复 hash 的 `importAsset` 无 revision/检查点，对象创建仍只有一个正常历史项；重复 GLB 导入不改变界面 dirty、revision 或 redo。保存保留组合历史，redo 使用 CAS 引用，不重新读原始导入文件。

若新资产已成功导入、但文字生成或对象批次随后失败，桌面经 SDK 撤销资产，并同步恢复后的单调递增 revision、dirty、CAM 与场景；不产生可见撤销项。该前向资产事务已按 SDK 契约清除旧 redo，界面同步清除，不声称失败动作保留旧分支。组合回放的后半步失败时逆回已完成的前半步，再同步会话；恢复本身失败则显式报错并清除不可再承诺的宿主历史，不复制完整工程或直接修改 manifest。

先前两条真实阻塞（新资产后撤销 GLB、首次表面绑定后撤销 GLB）已通过新 SDK 和上述桌面消费共同修复，原最小 C++ 复现重新链接后均 exit 0。`assetObjectHistoryAcrossCheckpoints` 的图片、字体、图片+首次升级、字体+首次升级四个数据行覆盖两个原生检查点之间的普通编辑、资产合并/重复 hash、保存、完整双向回放及移除 GLB/图片源文件后的 redo；显式 schema 恢复也覆盖 v1→v2、v1/v2→v3。会话测试检查对象创建失败与字体解析失败后的资产恢复/revision 同步/无额外历史，以及后续再次导入和撤销正常。

本轮结果：`cavo-scene3d-tests` 为 38 passed、0 failed、0 skipped；新增字体失败分支后仅重跑对应方法为 3 passed、0 failed（含 init/cleanup）。多工程的两个历史用例为 4 passed、0 failed；实际 AppController 原生检查点隔离的加载来源复核为 3 passed、0 failed。dyld 日志确认 adapter 与 AppController 均实际加载 `/Users/qy/code/my-github/xt-line/maker-kit/maker-sdk/target/release/libmaker_sdk.dylib`，其 SHA 与重新配置后的 `build/runtime-manifest.txt` 一致，源码 revision 为 `fdbe293e4b5531bb802759915e604bac362441f4`。应用构建成功。仍使用三项离屏软件环境，不重复无关 UI/封面/IoT 检查，未改 SDK 业务代码或新增依赖，继承的其他 owner 修改未混入本轮。

### 4.5 手绘输入与透明 PNG 核心

本轮隐藏真实 Main 另验 24 checks / 0 failures / 0 QML warnings：生成图片进入生产画布且有真实资产 URL，工程切换恢复独立 Ink 会话；顶部工程标签在 1080 / 1440 / 1920px 下相对整个标签水平和垂直居中，包含短标题、长标题及脏标记。未打开可见窗口或采集截图。

2026-11-16 Agent 生成笔画：现有 `project.apply` 增加与 edits/text 互斥的 `ink` 数据入口，现有 `project.scene` 可按 `ink_object_id` 读取已保存源与摘要；仍共 14 个宿主工具，源解析、透明 PNG 渲染和 CAS 双资产/对象写入复用既有 Ink/SDK 确定性实现与单项历史。生成对象命名“AI 生成笔画”，工具结果明确 `origin:model_strokes / human_input:false`，不冒充人手输入或承诺任意图像生成。只支持二维工程；冻结选区、源 hash、root/revision、设备/加工只读与未保存手绘草稿均执法，不接受代码或路径。每个 ProjectContext 持有独立可绑定 Ink 会话，支持修改状态、撤销/重做/清空/取消笔画、重开和过期草稿保留；新手绘可见流程仍待用户原型确认。正式 Core/SDK + localhost 假模型检查生成→读源→蓝色替换→保存→重开、实际透明/蓝色像素、手动续画与撤销/重做；既有手动摆放确认后，由同一 Agent 工具生成同修订 raster CAM，仍为虚拟验证。新增场景/保护检查 4 passed/0 failed（含 init/cleanup），既有 Ink 工程全套 14 passed/0 failed。精简重复说明并按需读取能力，保留默认预算、完整工具结果与 DetailBook 引用。

2026-11-13 按总架构连续交付指令先实现无界面核心，入口与界面等待手绘原型确认。`app/canvas/ink_drawing.{h,cpp}` 接受笔画的局部毫米坐标、颜色、笔宽、压感和橡皮擦；Qt pointer 接缝接受鼠标、手写笔和触摸事件，由宿主传入现有二维视口的 item→mm 变换。无压感设备按满压处理，同一笔画只消费发起设备及 pointer ID，其他指针不串写，触摸取消不形成笔画。真实笔硬件及视口工具模式尚未接入或验收，不把合成事件检查说成硬件完成。

源笔画及未完成笔画保留在独立核心实例的内存中，支持笔画撤销/重做、取消、清空后撤销和新分支清除 redo；预览可渲染进行中的笔画，导出须先结束笔画。清空确认由后续已确认界面调用既有确认机制。透明底、颜色与橡皮擦使用 Qt 现有绘图能力；同一半透明笔画重叠部分只填充一次。PNG 按显式 boundsMm 和 DPI 生成，不从屏幕像素截图或限制输出清晰度，保留 DPI 元数据并原子保存。输出拒绝非法数值、超大尺寸或分配失败，不写坏已有目标。

PNG 沿现有 `ProjectSession::importImage` / SDK 图片资产路径进入工程，物理宽高独立于 DPI；不新增笔迹工程 schema。真实 SDK 探针已验证生成透明 PNG→标准图片对象/内容寻址资产→保存→删除临时源 PNG→重开→同源虚拟 raster CAM/预览，计划显式 `physicalMachine:false / virtual-runtime-only`，没有设备执行。核心与测试仅使用既有 Qt Core/Gui/Test，无新依赖，沿用既有许可结论。

2026-11-13 继续实现源持久化的内部应用链。Desktop 的 `ink_source.cpp` 编解码自有 JSON v1：`codec:maker-desktop-ink / schemaVersion:1 / rendererVersion:1 / unit:mm`，保留显式 bounds/DPI、采样点局部毫米坐标与压感、笔宽、RGBA16 和橡皮擦；上限 64 MiB/一百万采样点，未结束笔画禁止保存。重开后恢复笔画基线，新笔画继续独立撤销/重做；未知 codec、renderer、单位或版本及非法数据不覆盖当前图片。

`InkProjectSession` 经现有 `ProjectSession` worker 调用 SDK：源以 `application/vnd.maker-desktop.ink+json;version=1 / purpose:inkSource`、透明 PNG 以 `image/png / purpose:inkDerivedImage` 导入 CAS，再创建标准 image 或沿正式 `replaceInkDrawing` DTO 原位替换。关联使用 SDK `cavoInkDrawing.schemaVersion:1`，不新增工程 schema、旁车文件或 SDK 笔刷。一次保存仅形成一个宿主历史项：撤销先对象反向 edit、再从新到旧撤销实际 import checkpoint；重做先从旧到新恢复资产、再对象 edit。相同 hash 的导入不记录 checkpoint，无变化保存不改变 revision/历史；失败导入撤回已成功的资产，并同步会话 revision。保留旧 source/PNG 资产引用，不主动 GC。

重开内部实例从公共资产读取接口恢复源，可继续编辑；保存保留对象 id、层/顺序、名称、transform、output、laser、adjustments、边框设计和无关 extensions。已缩放图片沿对象当前物理宽高保存，源 bounds/DPI 保持独立；SDK 按新内容重算边框派生哈希。root/revision/源 hash 冲突拒绝保存，未知 link、source MIME 或 renderer 版本只读保留已有 PNG 显示/软件 CAM。此链尚无 QML 工具入口：首页手绘卡片、绘图工具栏、原始笔迹重开入口及移动布局均待用户批准原型，场景 4 尚不能由用户完整体验。

针对性 `cavo-ink-tests` 增补源精确往返、同 DPI 像素一致、重开笔画历史、未知版本及非法数据不改变输出元数据，结果 10 passed、0 failed、0 skipped（含 init/cleanup）。`cavo-ink-project-tests` 使用真实 SDK，覆盖源/PNG 四种新增与复用组合、一次撤销和完整 redo、源资产随历史增减、无变化保存、新建重复对象、保存重开继续编辑、物理宽高与对象元数据保留、源/revision 冲突、导入失败回滚与会话 revision/历史同步，以及未知 codec/link/MIME/renderer 的只读保存与同源虚拟 raster CAM，结果 14 passed、0 failed、0 skipped。应用构建成功，未新增依赖或改变 Qt 许可边界；均使用三项离屏软件环境，无可见窗口或截图。

本轮共享历史接缝曾发现旧范例家具审计的整数/浮点表示变化（如 `20`→`20.0`）导致最早 GLB checkpoint 严格匹配失败，改动前宿主基线也可复现。SDK owner 在 `c72ac0c` 修复派生写入点：重算的 typed 审计未变化时保留原始 layer extension，真正几何变化仍重算并校验；不放松 checkpoint 匹配，也不增加 Desktop 数值归一化、扩展丢弃或例库补偿。当前正式 release SHA 为 `453dc87dc8130d1d9d25576fb33a751ffcf9d54c1c1b56dafbdb41c54dcaf0eb`，已重新配置构建并写入 `build/runtime-manifest.txt`。应用侧复验 `assetObjectHistoryAcrossCheckpoints` 四行及 `failedAssetObjectCreationSynchronizesSession`，结果 7 passed、0 failed；手绘工程链使用同一正式 release 的上述 14 项也全部通过，内部源消费接缝已闭合。未重跑无关场景/GPU 矩阵或操作用户应用进程，最终工具界面与真实手写笔体验仍待接线和用户验收。

## 5. 照片定位与多铭牌布局

照片参考至少包含：

```text
photo_id, device_id, captured_at, workspace_id
pixel_width, pixel_height, content_hash
calibration_id, calibration_revision, valid
pixel_to_workspace_mm transform
```

标定变换由设备/IoT 能力契约提供并由 maker-sdk 校验、应用；Qt 宿主只显示。照片作为不可加工的锁定背景，导出 CAD/CAM 时明确排除。

用户在毫米工作区中创建多个 `MaterialInstance`，每个实例具有稳定 id、轮廓/尺寸、位置、旋转、材料/工艺引用和 `locked` 状态。图案对象仍属于工程，通过毫米变换放到某个材料区域；锁定布局后才能生成本次 CAM。

一期不做自动材料识别。用户手工确认材料边界和位置；若设备报告工作区变化、标定失效、获取了新照片，或用户明确移动材料，布局解除锁定、CAM 失效并提示重新定位。仅更换 UI 主题或展开面板不会使布局失效。

## 6. Qt 主要实现

### 6.1 薄宿主与场景图

- QML 负责页面组合、控件和状态绑定；C++ application services 负责异步编排和端口调用。
- 中央视口使用自定义 `QQuickItem` + Qt Quick Scene Graph。maker-sdk 返回的几何/预览批次在 C++ 侧转换为少量 `QSGGeometryNode`/纹理节点后批量提交。
- 不把路径点、扫描线、栅格像素或 CAM segment 各自创建成 QML object；QML 只持对象摘要、selection、工具状态和用户可读属性。
- 几何计算、命中测试和毫米变换优先由 maker-sdk 完成；视口只做屏幕变换、输入预览和渲染资源管理。
- 后台线程取得的新 snapshot/batch 以不可变结果切回 GUI 线程；GUI 线程不直接执行 FFI 长任务、文件 IO、网络或设备轮询。

### 6.2 目标代码组织

旧实现保留在 `past/`，当前 Qt 源码及 CMake 入口统一在 `qt/`，新 Electron 实现独立在 `electron/`；新版不得从 `past/v1` 链接源码、依赖或生成物。Qt 领域组织如下，不按技术消息类型堆文件：

```text
qt/app/
  project/       # 工程会话、revision、check/refresh
  canvas/        # QQuickItem、输入、渲染批次
  layout/        # 照片、材料与布局
  process/       # CAM 计划、预览、有效性
  device/        # DevicePort 与状态模型
  community/     # CommunityPort 与作品模型
  agent/         # mako-core worker 与宿主 tools
  shell/         # 窗口、主题、平台资源、组装点
```

这是一套应用，不为每个领域建独立可执行程序、服务或新仓库。

## 7. Qt 模块、依赖与分发审核

代码基线为本机构建已验证的 Qt `6.12.0` 开源发行版（Homebrew 前缀 `/opt/homebrew`）；发布前必须用官方源码包元数据再次确认精确版本、校验值和每个实际模块/插件许可证。变更 Qt 版本、静态链接或增加模块视为依赖/分发变更，重新审核。

| 模块 | 一期用途与必要性 | 许可证方向 | 传递/插件与替代 |
| --- | --- | --- | --- |
| Qt Core | 事件循环、线程、路径、基础模型 | LGPLv3 / GPLv3 / commercial | 只分发运行库；无合理替代且不承载领域算法 |
| Qt GUI | 窗口、输入、字体/图片资源、OpenGL/Metal 抽象 | LGPLv3 / GPLv3 / commercial | 审核平台与 image format plugins；只带实际使用者 |
| Qt QML | 声明式界面与 C++ model 绑定 | LGPLv3 / GPLv3 / commercial | 审核 QML imports；不用动态下载 QML 代码 |
| Qt Quick | 2D Scene Graph、自定义 QQuickItem | LGPLv3 / GPLv3 / commercial | scene graph/shader 运行资源随包审核；不引 Quick 3D |
| Qt Quick Controls / Templates | 自绘控件的交互、焦点和可访问行为 | LGPLv3 / GPLv3 / commercial | 只导入实际控件模块；不用系统风格拼出另一套视觉 |
| Qt Network | community MCP HTTPS、受权产物传输 | LGPLv3 / GPLv3 / commercial | 审核 TLS backend；替代是独立网络库，会增加门面与依赖 |
| Qt SQL + QSQLITE driver | 宿主本地最近工程索引；不存工程几何 | LGPLv3 / GPLv3 / commercial；SQLite 本体为 public domain | 动态链接 Qt SQL，按需分发 `sqldrivers` SQLite 插件并核对实际依赖及 notices；不引入其他数据库 driver |
| Qt Multimedia | 主动按键录音的麦克风采集 | LGPLv3 / GPLv3 / commercial | 只启用音频采集并审核平台/codec plugin；若实际插件许可不合适则改用平台录音 adapter |

禁止链接 Qt Quick 3D、WebEngine、Charts 或其他未列模块。Qt Svg 不用于领域 SVG 解析；SVG 由 maker-sdk 的选型处理。

分发采用动态链接，尽量不修改 Qt，并满足：

- 生成实际模块、动态库、QML import 和 plugin 清单，未列依赖使构建失败；
- 随包提供许可证/版权声明，以及所分发 Qt 精确版本对应源码和修改的合规获取方式；
- 给用户保留替换/重新链接 Qt 运行库并运行修改版本所需条件，文档说明 macOS 签名后的替换与重新签名路径；应用条款不得禁止这些权利；
- 用 `otool -L`（macOS）等平台检查证明 Qt 为动态链接；静态链接必须停止并重新评估；
- 构建期的 CMake、Ninja、Qt codegen 工具单独登记，不默认随应用分发，也不把构建期 GPL 工具错误等同于应用运行库采用 GPL；
- maker-sdk、mako-core、IoT SDK 及其动态库各自带版本、hash、许可证和 ABI compatibility 记录。

代码 review 必查：CMake allowlist、QML import 清单、bundle plugin 清单、动态链接结果、第三方 notices、对应源码获取方式，以及 Quick3D/WebEngine/GPL-only 模块为零。

## 8. 错误与真实状态

- community、照片、标定、maker-sdk、mako-core 和 IoT 错误保留稳定 code/domain/retryable，不靠解析提示文字分支。
- 未知时长显示真实进行中状态；只有 SDK/服务报告百分比时才显示 determinate progress。
- 断线后保留最后已确认快照并标为 stale；重连读取设备新快照，不在 QML 推演设备成功状态。
- 相机或标定缺口阻断照片定位主线，但不阻断离线工程编辑。
- AI 不可用不阻断点击编辑、CAM 和设备入口；设备不可用不阻断工程与 CAM 草稿。
- 社区打开失败不污染最近工程；发布失败保留本地产物及可重试状态，不伪装成已发布。

## 9. 验收

### 9.1 代表交互

1. 使用真实 community MCP 列出作品并打开一个有可验证 hash 的模板，本地工程显示来源但可独立保存。
2. 连接支持一期相机契约的虚拟设备，经真实 broker/云取得照片与有效标定；照片显示设备、时间、工作区和有效性。
3. 手工标记至少三块铭牌，分别放置文字、矢量图案和位图；移动、缩放、旋转后锁定布局。照片不进入加工对象。
4. 生成 CAM，预览 plan id、边界和加工顺序；修改任一对象或布局后旧 CAM 变为 stale，不能启动。
5. 对同一 plan 走上传、download、load、start，UI 只显示 IoT SDK 收到的真实 phase/progress/result；失败与断线可见。
6. 在 chat 中用文字/图片或主动录音修改工程，成功 refresh 后画布更新且可撤销；同时手动编辑造成 revision conflict 时不覆盖手动修改。
7. 发布当前已 check 的工程，社区详情引用与本地产物 hash 一致；本地保存和云发布状态不混淆。
8. light/dark、键盘焦点、tooltip/可访问名称和关键短标签可用；关键入口不会因窗口变窄而藏在无提示横向滚动区。

相机/标定协议未落地前，第 2-5 项不得以本地 mock UI 宣称通过。最终交互与视觉由用户验收；agent 不以截图、录屏或浏览器取证替代状态和契约检查。

### 9.2 代码阶段最小检查

- maker-sdk C ABI contract test：所有权、错误、revision、原子失败、取消和 buffer 边界。
- Qt 单元测试：ProjectSession、CAM stale、材料布局、状态 model 和错误映射。
- Scene Graph 代表工程：批次/节点数量不随路径点数退化为 QML 对象数，拖拽只在结束时提交一次。
- community MCP contract test：list/get/publish、身份、hash/格式错误和失败清理。
- mako-core 本地 fake model + host tool contract：check/refresh、撤销、冲突和取消；不调用付费模型。
- IoT 虚拟设备 + 真实 broker/云：照片/标定契约落地后跑完整作业状态链；无前端假进度。
- Qt 许可/分发检查：模块 allowlist、动态链接、QML/plugin inventory、notices 和对应源码入口。

只跑与当次实现相关的最小检查；用户验收交互前不把旧 Electron 全量/E2E 当成新版 Qt 的通过证据。

### 9.3 Desktop V2 外观实现记录（2026-11-18）

外观以 `docs/design/ui/prototype-v2.html`、`视觉与交互准则.md` 和 `设计输入包.md` 为共同输入，不另建色表规格。现已接入十套主题、浅深模式独立记忆、主题品牌字与选区颜色；工程标签标题独立于关闭按钮和未保存标记居中。字体沿用 Avenir Next / Bradley Hand 及既有中文回退，图标沿用 Lucide 并统一 1.7 描边。

真实模型加载与作业准备中的等待使用共享 V 呼吸标识，减少动态效果时静态显示；不推演进度或改变设备状态机。离屏实际 Main 检查 163 项通过、0 失败，包括主题语义色、最小窗口设置边界、工程标题居中、等待标识与零 QML 警告；外观偏好测试与 V2 原型静态契约通过。上述检查不等同于整页视觉验收，完整加载模糊遮罩及四个 Agent 场景不在本次通过结论内。

### 9.4 所选板面加字与Agent等待收口（2026-11-21）

活动盒盖新增经验证的top表面，前板继续使用bottom反向U坐标；绑定实际稳定实例，毫米范围取definition，保留SDK原子边界验证。表面编辑的实际Main现接真实cap网格轮廓（含榫齿与孔），辅助参照不生成业务对象或额外CAM；显示部件名、尺寸和范围，文字放于板面中部。选择恢复使用sceneSnapshotChanged，确保surface binding已同步，再兑现新增文字选中。返回三维保留原板件及真实文字纹理。

冻结选择排除残留2D排版对象；模型拿到所选表面能力／拒绝理由、进入表面的确认及写入后的板名／绑定／修订。无法编辑的真实错误结束该轮；成功写操作仍等模型自然回答，不提前done或自动重发。SDK提交／快照就绪仅追加关联ID与阶段元数据，不记录正文或Key。active surface上下文去掉重复的frame/objectIds，预算仍为7168。已集成Core `ea608a73120fdae2ff4c5171da8eaa79e7ac67b4` 的同run摘要失败降级修复；release／bundle／manifest SHA-256同为 `325a7165ea519a85e9373afb1900110ad199a8711e4ae60f8d3eb41be729151a`，28 ABI／schema6不变。

受影响生产host＋真实Core／SDK的localhost协议回归13 passed／0 failed：前板、盒盖、带孔前板均先2个工具加字，再自然回答，独立保存重开／表面CAM；不可编辑目标1次工具真实失败后停止；连续修改事实保留、写后切换、玻璃、桌盒两轮与手绘CAM通过。隐藏实际Main检查28项／0失败／0 QML warnings，覆盖轮廓、适配、尺寸、选中和返回3D。原有表面／图片、GLB导入与撤销持久化定向6 passed／0 failed。命令入口为 `build/tests/cavo-agent-scenario-tests` 的 `realCoreSelectedBoxLidTextSaveReopenAndCam`、`unsupportedSelectedSurfaceStopsWithoutChangingPart` 及四场景已有方法；UI探针在 `/private/tmp/cavo-history-work/surface_main_product.cpp`，始终visible=false、未截图。

现场耗时分项、调用ID、主案例操作和边界统一见 `docs/IoT演示验证步骤.md`。真实模型全链路没有重验，不承诺实际时延或工具次数；SDK孔／榫齿材料域仍有约束缺口，已提供孔内对象被接受的真实复现归SDK域，不能把矩形bounds拒绝误称完整裁剪。生成图片／3D复用现有资产导入，待架构任务契约，不自建Provider或把目录模型冒充Chat能力。

## 10. 实现任务

2026-11-21：共享 `StudioComboBox` 将长模型列表限制在窗口可用区域内，最多 320px；靠近底部时向上展开，显示滚动条，支持触控板、滚轮和键盘定位。Chat 与设置页复用同一修复。`cavo-studio-combo-tests` 使用实际 QML 组件、100 项模型名和 offscreen 窗口检查滚动、上下键、选中项重开定位及缩小窗口边界；3 passed / 0 failed，不访问网关或显示用户窗口。

- [ ] 冻结四个跨域契约：maker-sdk C ABI、mako host tools、IoT 相机/状态、community 产物引用；未决项由总架构统一。
- [ ] 建立 Qt 6.12.0 CMake 应用骨架、module allowlist、动态分发与许可清单，不修改或依赖 `past/v1`。
- [ ] 实现 ProjectSession、revision、原子 command、AI 候选区、check/refresh 和 CAM stale 规则。
- [ ] 实现自定义 QQuickItem、批量 Scene Graph、输入预览与对象摘要 model。
- [ ] 接 maker-sdk 的文字/图片/轮廓、布局、CAM、预览和归档能力；Qt 不实现算法。
- [ ] 接 community MCP 的浏览、打开和发布，复用现有身份/授权及真实产物引用。
- [ ] 接 IoT SDK 的设备能力、照片/标定、job 状态和真实 broker/云链路。
- [ ] 接 mako-core worker、chat 输入和 mako-tools；验证手动/AI 交替与 revision conflict。
- [ ] 按共享 UI 规范完成 light/dark、图标/标签、关键入口和错误/进度状态。
- [ ] 完成代表场景、相关 contract/unit/integration 检查和 Qt 分发审核，交用户验收交互。

这些任务属于同一份一期规格，不拆成多个版本门禁；总架构整份通过后按最短纵向链路实现。

## 11. 待总架构统一的跨域项

1. **maker-sdk**：精确 C ABI 符号、工程目录/归档格式、render batch、CAM plan/artifact、取消和 allocator 规则。maker-desktop 只消费，不冻结其内部库组合。
2. **mako-core**：宿主工具注册与异步结果回传方式、tool effect/权限语义、环境清理和 C ABI threading；不得退回 Electron adapter 特有方案。
3. **IoT**：相机 capability、拍照/照片引用、标定 transform/有效性/失效事件、Qt 可消费的 app SDK native boundary；当前缺口不能由 UI 补假实现。
4. **maker-cloud**：社区作品产物的上传/下载、hash、格式版本、预览引用和授权续期；确认现有 `work.list/get/publish` 的 additive 契约。
5. **Qt**：已确认 6.12.0 与当前构建机兼容；仍需审核 Qt Network、Qt Multimedia 的实际 TLS/audio plugins；若插件许可不满足则替换具体 adapter，不改变领域端口。
6. **设备/CAM**：由 maker-sdk 与 IoT 共同冻结设备能力快照如何进入 CAM，以及 capability revision 变化的失效语义。

以上未决项不阻止 Qt UI/application service 以 fake port 开始纵向实现，但任何跨域真实验收必须等待权威契约，且 fake 结果只能标为测试数据。
