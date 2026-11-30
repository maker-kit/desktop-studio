# V10 · 上游集成（第 1.2 期：mako-core）— Design

> 对应 requirements.md。当前只起草接缝，不实现、不装依赖。

## 0. 推荐结构

~~~text
renderer Chat UI
  | typed preload IPC
Electron main: MakoSessionRegistry + ToolRouter + EngineCreateCoordinator
  | requestId / sessionId
MakoSessionWorker (Node worker_thread)
  | 同线程持有 engine / run，执行全部 C ABI
mako-core dylib
  | MCP JSON-RPC stdio: Content-Length frame
maker-mcp-adapter child
  | authenticated local socket / named pipe
Electron main ToolRouter
  | fixed preload IPC
renderer MakerToolHost
  | validate -> SceneStore.execute(Command)
真实 SceneStore -> 现有 Preview / Export / Dispatch
~~~

原则：

- C ABI 句柄只在 worker；Electron main 不轮询、不跑长任务。
- adapter 只翻译协议；maker 规则只在 renderer ToolHost。
- ActionRequest 只展示。真正执行和结果回传只走 MCP tools/call。
- SceneStore、selection 和 undo / redo 各只有现有一份。

src/core/agent.ts 当前无调用方。实现时把同步 IAgentHost / StubAgentHost 演进为纯数据 AgentCommand / AgentEvent / AgentSnapshot，不能保留平行 agent 抽象。

## 1. C ABI worker

### 1.1 所有权

每个活动 AI 会话一个 MakoSessionWorker：

~~~text
main registry:
sessionId -> worker + documentToken + webContentsId + phase

worker:
engine + activeRun + taskdir + lastEventSeq + phase
~~~

一个 worker 只持有一个 engine 和至多一个 activeRun。main / renderer 永不接触指针。

main -> worker：

| op | 关键字段 |
|---|---|
| init | sessionId、taskdir、dylib / adapter path、非秘密 config |
| submit / continue | requestId、text |
| decide | requestId、callId、approve |
| cancel / dispose | requestId |

worker -> main：

| type | 关键字段 |
|---|---|
| ready / response | requestId、ok、error? |
| event | sessionId、runId、seq、event |
| state / fatal / disposed | sessionId、phase / error |

requestId 关联命令应答；EventEnvelope.run_id + seq 关联事件并去重。

### 1.2 运行规则

- 首轮 submit，终态后 continue_task。
- poll_event 非阻塞；EMPTY 退避；BUFFER_TOO_SMALL 按返回长度重取。
- TextDelta 追加；StreamReset 清空；Text 固化；Done / Error 终止当前 run。
- 终态后 run_destroy，engine 留给下一轮。
- cancel 只调用一次并进入 cancelling；继续 poll 到终态 / CLOSED。
- 同步负码后在同一 worker 立即 last_error。
- 关闭时活动 run 未终止前不得 engine_destroy。

### 1.3 进程环境临界区

mako-core 通过原生 std::env 读取 MAKO_API_KEY 和 MCP child 变量，不能假设 worker 的 process.env 与原生环境隔离。

main 用一个 EngineCreateCoordinator 串行所有 create / recreate：

1. 保存进程环境旧值；
2. 临时设置 MAKO_API_KEY、ELECTRON_RUN_AS_NODE、bridge endpoint / token / session；
3. 命令目标 worker 执行 engine_create 并等待应答；
4. finally 恢复旧值；
5. 再允许下一会话创建。

C ABI 仍在 worker 调用；config_json 只写环境变量名称，不写值。

## 2. maker MCP adapter

### 2.1 为什么用 MCP

C ABI 没有宿主工具注册和结果提交函数。core 的顺序是 ActionRequest -> 内部工具查找 / 批准 / 执行 -> ActionResult；监听 ActionRequest 执行会造成无法回传或重复副作用。

现有 MCP 已完成工具注册和结果回传，因此最小桥是 maker-desktop 自带的 MCP stdio adapter。推荐启动：

~~~text
command = process.execPath
args = [adapterScriptPath]
env names = [
  ELECTRON_RUN_AS_NODE,
  MAKER_TOOL_BRIDGE_ENDPOINT,
  MAKER_TOOL_BRIDGE_TOKEN,
  MAKER_TOOL_SESSION_ID
]
~~~

adapter 实现 initialize、notifications/initialized、tools/list、tools/call。framing 必须是：

~~~text
Content-Length: <UTF-8 JSON byte length>\r\n
\r\n
<exact JSON bytes>
~~~

不能换成 newline JSON；响应 id 必须匹配请求 id。

### 2.2 adapter 到 renderer

adapter 用 Node net 连接 main：

- macOS / Linux 用 userData 下 0600 Unix socket；Windows 用随机 named pipe；
- 每会话随机 256-bit token，首帧认证 sessionId + token；
- 后续有界 NDJSON 传 toolRequestId / tool / args / result；
- main 绑定 token + webContentsId + documentToken；
- renderer 回传时再次校验 sender 和 toolRequestId；
- 超时、断开、renderer reload 均返回 MCP isError=true；
- token、完整 args、路径和栈不进日志。

renderer -> main -> adapter -> MCP response 是唯一结果路径。

### 2.3 当前权限缺口

core 给 MCP 工具加 mcp__SERVER__ 前缀。配置同时：

- allowed_tools 只允许 maker 工具；
- skill_dir 使用随包的最小 mako skill.json，过滤 default registry 并加入画布说明；否则 shell / read_file / write_file / http_request 仍会出现在模型列表。

当前 effect 是 server 级，且 effect=write 强制校验 args.path。画布写没有文件路径，不能伪造。

无需改 core 的兼容方案：

- maker_read：scene_get / selection_get，effect=read_only；
- maker_write：八个写工具，effect=network + approval_mode=on-request。

MCP execution=InProcess，因此 network 不要求 URL 且仍需批准，但分类语义不准确。干净方案是 mako-core 新增 host_write / external_write，或支持 MCP 逐工具 effect。由 D3 决定。

### 2.4 当前环境继承缺口

StdioTransport 使用 Command.envs 但没有 env_clear，adapter 会继承 engine_create 临界区的全部进程环境，包括 MAKO_API_KEY。

maker-desktop 无法单边彻底规避，因为模型 client 和 MCP child 在同一次 engine_create 装配。由 D5 决定：

- 接受第一方 adapter 为同一信任边界：启动立即删除 key，禁止枚举 / 记录环境；
- 或由 mako-core env_clear，再显式传跨平台最小环境。

## 3. renderer MakerToolHost

MakerToolHost 由 App 创建，直接引用当前 SceneStore、selectionRef / setSelection、documentToken 和 revision。它不进入 src/core；preload 只暴露固定聊天和工具方法。

### 3.1 工具映射

| MCP 工具 | 当前代码 |
|---|---|
| scene_get / selection_get | 读取 canvas、有效 selection 和对象有界摘要 |
| rectangle_create | geometryFromRect + createObject + AddObjectsCommand |
| circle_create | geometryFromCircle(diameter / 2) + createObject + AddObjectsCommand |
| objects_move | TranslateObjectsCommand |
| objects_scale | 计算目标 scale，单个 TransformObjectsCommand |
| objects_delete | DeleteObjectsCommand |
| objects_set_laser | 合并、校验最终 LaserAttr，单个 SetLaserAttrCommand |
| history_undo / history_redo | SceneStore.undo / redo |

摘要只含 canvas、revision、对象 id / name / layer / bounds / transform / laser；不返回 asset bytes、完整高密度 geometry 或路径，超限返回 total + truncated。

### 3.2 校验与原子性

- 拒绝 NaN / Infinity、非正尺寸和比例、越界加工参数、空 / 重复 / 未知 ids。
- 先校验全部对象和参数，再执行一次；禁止部分成功。
- 每个成功写工具恰好一个 Command / undo step；多对象仍是一次。
- 错误、stale session 或 commit 前取消：零写入、零历史。
- commit 后取消：返回真实成功，不自动回滚；随后 run 可取消。
- 删除 / 撤销后过滤不存在的 selection id；selection 本身不伪装为 Command。

成功结果：

~~~json
{"ok":true,"revision":12,"affected_ids":["obj_x"],"summary":"created rectangle 100 x 60 mm"}
~~~

失败结果：

~~~json
{"ok":false,"code":"invalid_args | stale_session | object_not_found | cancelled | unavailable | internal","message":"bounded text"}
~~~

adapter 映射为 MCP content + structuredContent；失败设置 isError=true。

## 4. 隔离、取消和关闭

- sessionId 唯一绑定 worker、taskdir、BrowserWindow 和 documentToken。
- editor 挂载或加载替换工程时更新 documentToken；旧请求返回 stale_session。
- 同会话 toolRequest 串行；toolRequestId 在会话存活期内缓存完成结果，bridge 重试不重复执行。
- 不同会话不共享 engine、run、taskdir 或 pending result。
- tool 未 commit 时取消 / 关闭 -> cancelled；已 commit -> 成功结果 + run 后续取消。
- NeedConfirm 等待中取消后不再接受 decide。
- renderer / adapter 断开立即失败 pending tool。

关闭顺序：

~~~text
block new calls
 -> reject pending not committed
 -> mako_cancel(activeRun)
 -> poll terminal / CLOSED
 -> run_destroy
 -> engine_destroy
 -> close bridge
 -> worker disposed ACK
 -> terminate worker
~~~

清理超时则 quarantined，不提前 destroy 活动 handle，不复用 taskdir。

## 5. UI 与现有加工入口

最小状态：unavailable / idle / running / awaiting-confirmation / cancelling / error。

事件：

- TextDelta / StreamReset / Text：流式草稿和完整消息；
- ActionRequest：只显示准备调用，不执行；
- NeedConfirm：批准 / 拒绝；
- ActionResult：展示结果；
- Done：回 idle；
- Error：按 reason / retryable / http_status 展示，不解析 message 猜原因。

agent 修改真实 SceneStore 后，用户继续使用：

- App.togglePreview；
- useProjectIO.exportGcode；
- useProjectIO.dispatchJob。

本期不注册 preview / export / dispatch tool，不自动启动加工。

## 6. 依赖、打包与裁决

唯一建议的新依赖：

| 依赖 | 建议 | 用途 |
|---|---|---|
| koffi | 精确锁 2.16.3 | worker 内绑定 C ABI |

worker_threads / net / crypto / path 均为内置模块。dylib 放 asar 外；worker、adapter、skill 作为随包资源。缺任何资源只让 AI unavailable，不阻断本地编辑与加工入口。

待总架构裁决：

- D1 绑定：A（推荐）koffi 2.16.3；B mako-core Node-API shim。
- D2 回传：A（推荐）现有 MCP adapter；B 新增宿主工具 C ABI。
- D3 effect：A maker_write 临时映射 network；B mako-core 新增 host_write；C 再加逐工具 effect。
- D4 adapter 宿主：A（推荐）process.execPath + ELECTRON_RUN_AS_NODE；B 独立 helper。
- D5 child env：A 接受第一方 adapter 短暂继承 key 并启动即删除；B mako-core env_clear + 显式环境白名单。

## 7. 验收

先打通唯一纵向切片：

~~~text
“创建 100 x 60 mm 矩形”
 -> worker submit
 -> fake model tool call
 -> core MCP
 -> adapter / bridge / ToolHost
 -> SceneStore.execute(AddObjectsCommand)
 -> 真实画布出现
 -> Undo 后消失
 -> core 收到结果并 Done
~~~

再扩展：直径 20 mm 圆 -> 右移 10 mm -> Undo / Redo -> 现有 Preview -> 现有 Export。

测试：

- 单测：schema、边界、Command 原子性、selection、事件 reducer；
- worker：fake binding 验证 requestId、生命周期、cancel / dispose；
- adapter：Content-Length、initialize / list / call、超时 / isError；
- 集成：真实 dylib + 本地 fake OpenAI-compatible endpoint；
- Electron E2E：真实 SceneStore、聊天、Undo、Preview、Export；不调用付费模型。
