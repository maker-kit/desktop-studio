# V10 · 上游集成 — Design

> 对应 `requirements.md`。本文钉死端口位置、适配器边界、mako 接缝细节、降级行为、测试缝。
> **前提未定项**：桌面 UI 技术栈尚未拍板。因此本文把接缝定义在 core 端口上，宿主侧适配器可随壳替换；**不按任何特定壳（Electron/Qt/Flutter）写死实现细节**。

## 0. 结论先行

- **端口在 core，适配器在宿主侧**：`src/core/agent.ts` / `src/core/device.ts` 已存在但未接线；V10 把它们变成唯一接缝，不让 UI 直接认识 mako/iot。
- **core 零依赖**：端口只含类型与纯逻辑，不 import Node、Electron、DOM、任何上游 SDK。这条与 V9 的边界测试同源。
- **适配器是"可替换的壳"**：今天宿主是 Electron，未来若换 Qt/Flutter，重写的是适配器，不是端口、不是事件模型、不是 C ABI 调用面。
- **mako 用最小面接入**：只调 v3 基线函数，上游 v6/v8 继续加函数不影响我们。

## 1. 分层与依赖方向

```
        ┌──────────────────────────── UI（壳相关，可替换）────────────────────────────┐
        │  面板/状态展示  ← 只认 AgentEvent / DispatchResult 这类纯数据                 │
        └───────────────────────────────────┬───────────────────────────────────────┘
                                            │ 端口（core 定义，壳无关）
        ┌───────────────────────────────────▼───────────────────────────────────────┐
        │  src/core/agent.ts   IAgentHost      src/core/device.ts   IDeviceDispatch   │
        │  纯类型 + 纯逻辑，无 Node/DOM/上游 import                                     │
        └───────────────────────────────────┬───────────────────────────────────────┘
                                            │ 注入（构造时给实现）
        ┌───────────────────────────────────▼───────────────────────────────────────┐
        │  宿主侧适配器（壳相关，可替换）                                             │
        │  MakoAgentHost（C ABI 绑定） / UnavailableAgentHost                         │
        │  IotDeviceDispatch（今日仅 Unavailable）                                     │
        └───────────────────────────────────┬───────────────────────────────────────┘
                                            │ 唯一接缝
        ┌───────────────────────────────────▼───────────────────────────────────────┐
        │  mako-core.dylib（C ABI）        iot SDK（send/recv）      cloud（MCP/HTTP）  │
        └───────────────────────────────────────────────────────────────────────────┘
```

依赖方向单向：UI → 端口 → 适配器 → 上游。反向一律禁止（core 不认识适配器，适配器不认识 UI）。

## 2. 端口定义（在 core，向后兼容地补）

现有形状（已存在于代码，未导出、无调用方）：

```ts
// src/core/agent.ts
interface AgentEvent { type: 'status' | 'tool' | 'message' | 'done' | 'error'; payload: unknown }
interface IAgentHost {
  createSession(): string;
  submit(handle: string, goal: string): void;
  pollEvents(handle: string): AgentEvent[];
  dispose(handle: string): void;
}

// src/core/device.ts
interface IDeviceDispatch { dispatch(job: LaserJob, target: string): DispatchResult }
```

只做**加法**：

| 增补 | 原因 | 兼容性 |
|---|---|---|
| `cancel?(handle): void` | mako 有 `mako_cancel`，UI 需要停止按钮 | 可选方法，`StubAgentHost` 不实现也成立 |
| `pollEvents` 单次返回上限语义 | 一次轮询不能把主线程喂饱 | 调用方按批处理，签名不变 |
| `IAgentHost` 增加只读 `capabilities` | UI 需要区分"真实 agent"和"不可用/占位" | 可选字段 |

**不新增第二个 agent/device 抽象**。iot 的异步问题（见 §4）在 `IDeviceDispatch` 内部演进，不另起 `IDeviceSession`。

## 3. mako 接缝

### 3.1 函数映射（一期只用这些）

| 端口动作 | C ABI | 备注 |
|---|---|---|
| 建会话 | `mako_engine_create(config_json)` | taskdir 指向应用数据目录下的工程子目录；密钥只从 `MAKO_API_KEY` |
| 首次提交 | `mako_submit(engine, goal)` | 返回 run 句柄 |
| 续作 | `mako_continue_task(engine, goal)` | 上一 run 到终态后 |
| 取事件 | `mako_poll_event(run, buf, cap, len)` | 非阻塞；`BUFFER_TOO_SMALL` 用返回的所需长度重取一次 |
| 审批 | `mako_decide(run, call_id, code)` | 仅在事件要求确认时 |
| 取消 | `mako_cancel(run)` | 只发信号，继续轮询到终态 |
| 状态 | `mako_task_status(engine)` | 崩溃恢复时用于判定 |
| 恢复 | `mako_resume(engine)` | poisoned 后重建 engine 再调 |
| 导出 | `mako_export(engine, upto_seq)` | 原样存 envelope，不解析内部结构 |
| 释放 | `mako_run_destroy` → `mako_engine_destroy` | 顺序固定：先 run 后 engine |
| 诊断 | `mako_last_error()` | 失败后取一次，转成稳定错误枚举 + 文案 |

一期不调：`mako_steer`、`mako_enqueue`、`mako_cancel_queued`、`mako_queue_snapshot`、`mako_next_run`、`mako_submit_input`、`mako_continue_task_input`。

### 3.2 绑定方式（待裁决）

两个选项，必须由架构定，不许实现期自己选：

1. **`koffi`（Node FFI）**：只加一个运行时依赖，头文件可直接映射，无需改 mako 仓。代价=新增依赖 + 需要打包时带上 dylib 与 koffi 的预编译二进制。
2. **mako 侧出 Node-API shim**：无第三方 FFI，类型更硬。代价=跨仓改动，且 shim 的 ABI/发布矩阵要 mako 维护。

本文按 ① 写设计（因为不需要动别的仓），但**落地前必须拿到依赖批准**；未批准则整期停在 §5 的降级形态。

### 3.3 线程与进程归属

头文件写明：同一 handle 的所有调用 + `mako_last_error` 必须同一 OS 线程，core 不加锁。因此：

- 适配器持有"单线程所有权"：句柄表与调用点固定在宿主的一个线程上，句柄不跨线程传递；
- 一期把适配器放在**宿主主线程**：Node/单线程宿主天然满足约束，且少一层进程管理；
- 轮询用非阻塞 `poll_event` + 定时器（空闲 200ms / 活跃 100ms），单次最多取 64 条事件，取完让出；
- 升级到独立进程的**触发条件写死**：出现非错误码的进程级崩溃；或单次调用阻塞主线程 > 50ms；或需要多工程并发。未触发不提前做（奥卡姆）。

### 3.4 事件映射

- `EventEnvelope` JSON → `AgentEvent`：已知类型直映；**未知类型丢弃并计数**（不许抛、不许把未知 payload 塞进 UI）；
- 终态：`done` / `error` 各映射一次，随后 `dispose` 释放 run；
- `POLL_CLOSED` 早于终态 = 异常终止 → poisoned 路径（§3.5）；
- 事件里的路径/大字段不原样进渲染层，只传展示所需最小字段。

### 3.5 恢复与超时

```
create ──ok──▶ idle ──submit──▶ running ──终态──▶ idle ──continue──▶ running
  │                                │
  │                                └─ POLL_CLOSED 无终态 ─▶ poison
  │                                                            │
  └─ 失败 ─▶ unavailable                          destroy → engine_create → resume
                                                             │失败（只重试 1 次）
                                                             ▼
                                                        unavailable
```

- 超时由 core 内的 `model_timeout_ms` / `tool_timeout_ms` 管；宿主只做"长时间无事件"的 UI 提示，**不重复实现超时**，避免双层超时互相打架；
- 重试上限：poison 恢复 1 次；恢复失败即降级，不进入重启循环。

### 3.6 打包

- dylib 随包携带，放在 asar 外（`extraResources` 或 `asarUnpack`），路径由适配器按平台解析；
- 加载是**懒加载**：应用启动不加载、不校验、不阻塞；首次使用 AI 才加载；
- 缺库/架构不匹配/签名拒绝 → 统一走 `unavailable` 降级，不弹异常栈；
- 签名与公证随壳进行；dylib 的签名属于发布流水线，不在本期实现范围。

## 4. iot 接缝（本期只立端口）

现有 `IDeviceDispatch.dispatch(job, target): DispatchResult` 是同步布尔，和真实设备语义不符（真实下发是异步 + 事件流）。演进方式：

- 保留同步签名不动（不破坏现有调用与测试）；
- 增补可选异步面：`dispatchAsync?(job, target): Promise<DispatchResult>` 与 `onEvent?(cb)`；
- 一期**只实现 `UnavailableDeviceDispatch`**：不假装成功、不显示"已连接"，导出 G-code 到文件仍可用。

目标形状（等 iot 出可调用面后按此接）：`send(method, params)` ↔ `AppIpcCommand{op:"send"}`、`recv` ↔ `{op:"recv"}`、长度前缀 JSON（u32 大端）。传输未定（stdin/stdout 还是本地 socket），**不自造**。

## 5. cloud（本期不接）

只记录事实：MCP Streamable HTTP + `account.*` 五个 tool（`server.go`）。没有产品入口前**不建端口**——没有消费者的抽象是负债。

## 6. 降级实现（`Unavailable*`）

`UnavailableAgentHost` 的行为必须可判定：

- `createSession()` 返回合法句柄（UI 不必分支）；
- `submit()` 不抛异常，产出一条 `{type:'error', payload:{code:'unavailable'}}`；
- `pollEvents()` 首次返回该事件，之后空数组；
- `dispose()` 幂等；
- `capabilities = { available: false }`。

`UnavailableDeviceDispatch`：`dispatch()` 返回 `{ok:false, message:'device integration unavailable'}`（i18n key，不写死文案），不伪造成功。

## 7. 安全

- 密钥：`MAKO_API_KEY`（环境变量）→ 壳的钥匙串；**永不**进 `config_json`、工程文件、日志；
- 日志：错误文案可记，事件 payload 里的路径与用户内容不落盘；
- 边界：mako 的读写白名单由 `read_paths`/`write_paths` 显式给到工程目录，不给全盘；
- 网络：上游出网失败不得影响本地功能（见 §8）。

## 8. 降级矩阵（实现口径）

| 场景 | 适配器状态 | UI | 主链路 |
|---|---|---|---|
| 无 dylib | `unavailable` | AI 入口可见但标注不可用 | 全可用 |
| 有 dylib 无 key | `unavailable`（附配置提示） | 同上 | 全可用 |
| create 失败 | `unavailable` + 错误码 | 展示一次错误，可手动重试 | 全可用 |
| 运行中断线/异常关闭 | `poison → resume`（1 次） | 显示"重连中"，失败转不可用 | 全可用 |
| 事件洪峰 | 批量 + 定时让出 | 不卡画布 | 全可用 |
| iot 未接 | `unavailable` | 设备入口禁用态 | 导出仍可用 |

## 9. 测试缝

- **端口契约测试**：同一套用例跑 `StubAgentHost` 与 `UnavailableAgentHost`（句柄合法性、异常不抛、事件顺序、幂等 dispose）；
- **纯映射单测**：错误码→枚举、事件→`AgentEvent`、句柄表增删；
- **假 C ABI 替身**：适配器通过可注入的 loader 取函数表；测试注入 fake 实现，覆盖状态机、poison、恢复失败、`BUFFER_TOO_SMALL` 重取；
- **e2e**：不依赖真实 dylib；新增一条"无 dylib 启动仍可用"；
- **故障注入清单**：删库、删 key、create 失败、中途 CLOSED、事件洪峰、单次调用慢。

## 10. 版本与兼容

- 无 `mako_abi_version()` → 用**符号探测**（缺函数即视为不可用，不猜）；
- 未知事件类型、未知 `config_json` 字段：忽略，不报错；
- 兼容承诺以头文件为准（v3 签名不动、v6/v8 只增）；
- 一旦上游提供版本函数，改为显式版本断言，删掉符号探测（记录在 tasks 的 P5）。

## 11. 边界（不碰）

- 不改 core 的几何/CAM/命令/渲染；
- 不改 `.cavo` 格式；
- 不改画布交互与视觉体系；
- 不动 `window.__cavoTest`（e2e 缝）；
- 不引入第二个 agent/device 抽象，不建 cloud 抽象。
