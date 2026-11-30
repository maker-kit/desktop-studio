# V10 · 上游集成（第 1.2 期：mako-core）— Requirements

> 本次只修订既有规格，供总架构审核。暂不实现、不安装依赖、不调用模型。
> 本文取代本目录里旧的“三个上游摸排”和“C ABI 放 Electron 主线程”假设；第 1.2 期只处理 maker-desktop 与 mako-core。

## 0. 目标与边界

目标主线：

~~~text
自然语言 -> mako-core -> maker 工具 -> renderer 真实 SceneStore
         -> 现有预览 / G-code 导出 / 作业下发入口
~~~

本期交付：

- 聊天输入、流式文本、多轮继续、停止、错误状态；
- 读取当前画布和选区；
- 创建矩形与圆；
- 移动、缩放、删除对象；
- 修改对象加工属性；
- 所有画布写操作进入现有 Command / SceneStore，支持撤销与重做；
- 加工预览、导出和下发继续由用户使用现有入口触发。

明确不做：

- 长任务自治、上下文压缩实现、图片重建、多 agent；
- agent 自动预览、自动导出或自动启动加工；
- 修改 mako-core、复制 mako-desktop 整套 UI/会话实现；
- 新建平行规格、修改 .cavo 文件格式、把 SceneStore 移到 Electron main；
- 本期同时接入 iot 或 maker-cloud 的新能力。

## 1. 当前代码事实

### 1.1 maker-desktop

- SceneStore 由 src/renderer/src/App.tsx 创建并只存在于 renderer；Electron main 没有画布真相。
- SceneStore.execute(command) 是写入唯一入口，维护 undoStack / redoStack 并通知订阅者。
- 已有 AddObjectsCommand、DeleteObjectsCommand、TranslateObjectsCommand、TransformObjectsCommand、SetLaserAttrCommand；矩形和圆由 geometryFromRect / geometryFromCircle 创建。
- 选区是 App.tsx 内的 renderer 状态 selection / selectionRef，不属于 SceneStore。
- 现有预览走 App.tsx 的 togglePreview；导出和下发走 useProjectIO.exportGcode / dispatchJob。它们都直接读取同一 SceneStore。
- src/core/agent.ts 目前只是未接线的同步 StubAgentHost，不能表达 worker、流式事件、跨层工具调用或异步生命周期，不得把它的现状当作已完成集成契约。
- 该文件当前没有调用方；实现时必须把它演进为本期纯数据 command / event / snapshot 类型并移除同步 Stub，不能并存第二套 agent 抽象。

### 1.2 mako-core C ABI

- include/mako_core.h 当前为 v8；engine / run 是不透明句柄。
- 同一 engine 或 run 的全部调用，以及对应失败后的 mako_last_error，必须在同一 OS 线程。
- core 不回调宿主；事件只通过 mako_poll_event 拉取。
- 第 1.2 期需要的函数是 engine_create、submit、continue_task、poll_event、decide、cancel、task_status、run_destroy、engine_destroy、last_error。
- TextDelta / StreamReset 提供流式文本；Done / Error 是终态；cancel 只发信号，宿主仍须继续 poll 到终态或 CLOSED。
- ActionRequest 是 core 在执行其已注册工具前发出的观察事件。C ABI 没有宿主工具注册函数，也没有“提交工具结果”函数，因此 ActionRequest 不能被 maker-desktop 当作通用外部工具协议。

### 1.3 mako-core 已有 MCP

- C ABI config_json 支持 mcp_servers，每项是 name / command / args / env 变量名 / effect / timeout_ms。
- core 自己启动 command 指定的 stdio 子进程，完成 initialize、notifications/initialized、tools/list、tools/call。
- 当前实现不是换行 JSON：双向都使用 Content-Length: N\r\n\r\n + N 字节 JSON。
- MCP tools/call 的结果回到 core，core 再记录工具结果并发出 ActionResult；这才是现成的工具执行闭环。
- effect 当前按整个 MCP server 配置，不是逐工具配置。

### 1.4 mako-desktop 可复用经验

只参考以下已验证经验：

- koffi 对 opaque pointer、二级 out pointer 和 size_t / uint64_t 的声明方式；
- BUFFER_TOO_SMALL 两段式取缓冲；
- 同线程立即读取 mako_last_error；
- run 先销毁、engine 后销毁；
- dylib 平台路径解析与缺库诊断。

不复制 mako-desktop 的 renderer、会话管理和主线程放置方式。maker 业务工具必须留在 maker-desktop。

## 2. 功能要求

### R1 聊天与运行状态

1. renderer 提交非空自然语言；第一次调用 submit，后续终态后调用 continue_task。
2. TextDelta 只更新当前流式草稿；StreamReset 清空该草稿；Text / Done 固化最终内容。
3. 停止调用 cancel，状态进入 cancelling；继续 poll，直到 Done / Error / CLOSED 后才释放 run。
4. NeedConfirm 必须映射成明确的批准 / 拒绝动作并调用 decide；不能默认静默批准写工具。
5. 同一会话一次只允许一个活动 run；运行中重复提交必须拒绝或显式排队，本期不实现 mako enqueue / steer。
6. 同步 C ABI 错误、终态 Error、工具 isError、worker 异常和 renderer 不可用必须是可区分状态，不能都折成一句“失败”。

### R2 C ABI worker_thread

1. 每个活动 maker AI 会话拥有一个专用 Node worker_thread。
2. engine_create、submit / continue、poll、decide、cancel、run_destroy、engine_destroy 和 last_error 全部在该 worker 内执行；句柄永不传给 main 或 renderer。
3. Electron main 只传递带 requestId / sessionId 的纯数据命令和事件，不能执行长轮询或持有原生句柄。
4. API key 不能进入 renderer、日志或 config_json。由于 mako-core 用原生 std::env 读取进程环境，main 必须串行化所有 engine_create / recreate：在一个短临界区临时设置 MAKO_API_KEY 和 bridge 环境，令目标 worker 完成 engine_create 后立即恢复；不能假设 worker 内 process.env 与原生环境天然隔离。
5. worker 关闭前必须完成安全释放；不能在活动 run 上直接 destroy engine。

### R3 maker 工具桥

1. 推荐实现一个 maker-desktop 自带的 MCP stdio adapter 子进程，由 mako-core 通过现有 mcp_servers 启动。
2. adapter 按 mako-core 当前 Content-Length framing 实现 MCP；不得自行假定 newline-delimited MCP。
3. adapter 通过本地受认证通道把 tools/call 转给 Electron main；main 再把请求路由到拥有真实 SceneStore 的 renderer。
4. renderer 是参数校验和业务执行的最终边界；main 和 adapter 不复制画布规则。
5. 每个请求必须携带独立 toolRequestId，并由 session token / webContents / document token 三重绑定，防止跨会话或跨工程写入。
6. 工具结果沿 renderer -> main -> adapter -> MCP tools/call response -> mako-core 原路返回。ActionRequest 只用于展示和诊断，不能触发第二次执行。
7. 当前 StdioTransport 用 Command.envs 追加变量但没有 env_clear；adapter 会继承 engine_create 临界区里的进程环境，包括 MAKO_API_KEY。只有总架构明确接受 maker 自有 adapter 属于同一信任边界时才能沿用；否则须由 mako-core 增加子进程环境清理契约。

### R4 工具清单

只实现以下工具；所有长度单位均为 mm：

| 工具 | 输入要点 | 结果要点 |
|---|---|---|
| scene_get | 无 | 画布尺寸、revision、对象摘要 |
| selection_get | 无 | 当前选中对象 id 与摘要 |
| rectangle_create | x、y、width、height，可选加工属性 | 新对象 id、bounds、revision |
| circle_create | center_x、center_y、diameter，可选加工属性 | 新对象 id、bounds、revision |
| objects_move | ids、dx、dy | 受影响 ids、bounds、revision |
| objects_scale | ids、scale_x、scale_y | 受影响 ids、bounds、revision |
| objects_delete | ids | 删除 ids、revision |
| objects_set_laser | ids、mode / power / speed / repeat / airAssist 的合法子集 | 受影响 ids、最终属性、revision |
| history_undo | 无 | 是否执行、revision |
| history_redo | 无 | 是否执行、revision |

写工具必须：

- 拒绝 NaN、Infinity、非正尺寸 / 比例、越界加工参数、空 ids、未知 / 重复 ids；
- 先完整校验，再执行一次；部分成功禁止；
- 只使用当前已有 geometry / Command / SceneStore API；
- 不接受模型传入任意 class 名、任意代码、任意文件路径或任意 IPC channel。

### R5 Command 与撤销语义

1. 每个成功的写工具恰好执行一个 Command，因此对应一个 undo step。
2. 多对象 move / scale / delete / set_laser 仍是一个原子 Command。
3. 参数错误、对象不存在、会话过期或取消发生在 commit 前时，不写 SceneStore、不增加 undo step。
4. commit 已完成后才收到取消时，不自动回滚；返回真实成功结果，run 随后取消。用户可从现有 Undo 或 history_undo 撤销。
5. 工具执行后更新 renderer selection 时，selection 仍是 UI 状态，不伪装成 Command；撤销后必须清理不存在的 selection id。
6. 用户与 agent 共用同一 undo / redo 栈，不能维护第二套 agent 历史。

### R6 会话、工程和关闭隔离

1. sessionId 映射唯一 worker、engine、taskdir、document token 和目标 BrowserWindow。
2. document token 在打开 / 替换工程或 renderer 重载时变化；旧 token 的工具请求全部失败关闭。
3. 同一会话的 toolRequest 串行处理；不同会话不得共享 engine、run、taskdir 或待处理结果。
4. 关闭顺序：停止接收新工具 -> 拒绝尚未 commit 的请求 -> cancel 活动 run -> poll 到终态 / CLOSED -> run_destroy -> engine_destroy -> 等 worker disposed ACK -> 终止 worker。
5. 若清理超时，worker 进入 quarantined，不再接收调用，也不提前 destroy 活动句柄；应用退出时由进程整体回收。
6. renderer 崩溃 / reload 时 main 立即失败所有待处理工具，不允许 adapter 永久等待。

### R7 加工流程保持现状

1. agent 只修改真实 SceneStore。
2. 预览、导出 G-code、下发作业仍由用户点击现有入口，继续走当前 preflight / CAM / renderGcode / IoT 路径。
3. 本期不注册 preview、export 或 dispatch MCP tool，也不允许模型自动启动加工。

## 3. 依赖与契约约束

- maker-desktop 当前没有 C ABI FFI 依赖。若选 koffi，必须由总架构批准并精确锁版本。
- worker_threads、net、crypto、path 使用 Node / Electron 内置模块，不需要新依赖。
- MCP 传输本身不要求修改 mako-core，但当前权限契约没有“非文件宿主写”：MCP server 声明 effect=write 时会强制校验 args.path，画布工具不能伪造路径；声明 network 可执行并保留确认，却会错误分类。总架构必须在“接受兼容映射”与“让 mako-core 增加 host_write / external_write 效果”之间裁决。
- 当前 MCP 子进程继承整个父进程环境；若不接受第一方 adapter 短暂继承 MAKO_API_KEY，mako-core 还需 env_clear + 显式环境白名单变更。
- 若拒绝 adapter 进程，则必须由 mako-core 新增宿主工具注册与异步结果回传 C ABI，本期不能自行实现。
- dylib 和 MCP adapter 的打包路径必须可探测；缺失时 AI 入口降级，不影响编辑、预览、导出或设备功能。

## 4. 验收主线

验收场景必须作用于 renderer 的真实 SceneStore：

1. 自然语言创建 100 x 60 mm 矩形。
2. 创建直径 20 mm 圆。
3. 圆向右移动 10 mm。
4. 执行一次撤销，圆恢复到移动前位置；重做可再次右移。
5. 用户使用现有预览入口看到两对象进入 CAM 预览。
6. 用户使用现有导出入口得到 G-code；不由 agent 自动导出或下发。

实现顺序先完成“自然语言创建一个矩形并可撤销”的纵向通路，再扩展其余工具；这是开发顺序，不是额外阶段门禁。

## 5. 通过条件

- C ABI 调用不在 Electron main 或 renderer；
- ActionRequest 不被误用为宿主工具回传协议；
- 工具调用真实修改 SceneStore，且每次修改进入现有 Command 历史；
- 参数错误、取消、关闭和跨工程请求均 fail closed；
- 本地功能在 dylib / key / adapter 缺失时仍可使用；
- 真实集成测试只使用本地 fake OpenAI-compatible endpoint，不调用付费模型；
- 旧 Electron app、IoT、maker-cloud 与现有预览 / 导出 / 下发测试不回归。
