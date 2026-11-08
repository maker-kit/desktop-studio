# V10 · 上游集成 — Requirements

> 本期只定义接缝与验收，不写集成实现。三个上游：mako（AI agent）、iot（设备）、maker-cloud（账号/社区）。

## 0. 结论先行

1. **一期只接 mako**。三个上游里，只有 mako 今天就有稳定可调用面（带头文件的 C ABI、可编 cdylib、有测试）；iot 只有 Rust 库、没有给非 Rust 宿主的可调用面；cloud 可达但不在主链路上。接哪个由"今天能不能被 Electron 调到"决定，不由优先级口号决定。
2. **三条接缝各自唯一，不许有第二条**：mako 只经 C ABI；iot 只经 SDK 的 `send(method, params)` / `recv`；cloud 只经 MCP/HTTP。三条都不 import 上游源码。
3. **本地优先是硬验收，不是口号**：任一上游缺席、启动失败、中途断线，desktop 仍能打开工程、编辑、CAM、导出。不白屏、不弹错误风暴、不阻塞主链路。
4. **本期不做云端**。账号/社区不进入一期，只登记契约与冻结判据，避免为一个没有产品入口的能力先建一套壳。

## 1. 摸排事实（作为设计的唯一依据）

| 上游 | 今天能被 Node/Electron 调用吗 | 证据 | 判定 |
|---|---|---|---|
| mako | **能**。`cdylib` + 纯 C 头，句柄 + 错误码 + 拉取式事件 | `mako-core/Cargo.toml` `crate-type=["rlib","cdylib"]`；`include/mako_core.h`（340 行，标注 "mako-core v8 C ABI"，承诺 v3 签名不动、v6/v8 只增函数）；`src/cabi/*` 有测试 | 一期接入 |
| iot | **不能**。`iot-app` 是 Rust crate，无 `cdylib`、无 `[[bin]]`、无 cbindgen | `iot-kit/sdk/crates/app-sdk/src/{device,dispatch,ipc}.rs`；`grep no_mangle/cdylib/cbindgen` 零命中 | 端口先立，实现等上游 |
| cloud | **能但不必**。MCP Streamable HTTP + 5 个 `account.*` tool | `maker-cloud/services/user/internal/facade/server.go`（`mcp.NewStreamableHTTPHandler`）、`tools.go` | 一期不接 |

**iot 的接缝形状已经存在，只是没有传输出口**：`AppIpcCommand { op: send|recv|close, handle, method, params }` + `iot_common::encode_packet`（u32 大端长度前缀 + JSON）。这条形状就是我们要的 `send/recv`，缺的是一个宿主进程或 C ABI 出口。所以 iot 一侧**不需要我们发明协议**，只需要等出口。

**desktop 现有端口是"有壳无线"**：`src/core/agent.ts`（`IAgentHost` + `StubAgentHost`）与 `src/core/device.ts`（`IDeviceDispatch` + `StubDispatch`）已存在，但既没从 `src/core/index.ts` 导出，也没有任何调用方。V10 的第一件事是把这两个端口接进依赖注入，而不是新造一套抽象。

## 2. 三条接缝的唯一性（硬要求）

### R1 mako：只经 C ABI

- 唯一入口：`include/mako_core.h` 导出的函数。禁止 import Rust 源码、禁止 fork mako-core、禁止自建私有 IPC 去读它的 taskdir/journal。
- **最小调用面（一期只用 v3 基线函数）**：`mako_engine_create` / `mako_submit` / `mako_continue_task` / `mako_poll_event` / `mako_decide` / `mako_cancel` / `mako_task_status` / `mako_resume` / `mako_export` / `mako_engine_destroy` / `mako_run_destroy` / `mako_last_error`。v6 的 `mako_steer`/`mako_enqueue`、v8 的图像入口不进一期——上游继续加函数不会波及我们，这是"最小面 = 事实冻结"。
- 只消费两种 JSON：`config_json`（文档化字段）与 `mako_poll_event` 返回的 `EventEnvelope`。未知事件类型必须被当作向前兼容丢弃，不许崩。
- 线程约束来自头文件：同一 handle 的所有调用 + `mako_last_error` 必须同一 OS 线程，core 不加跨线程锁。适配器必须自带"单线程所有权"，不许把句柄跨线程传。
- 密钥只从 `MAKO_API_KEY` 环境变量读，绝不写进 `config_json`、绝不落工程文件。

### R2 iot：只经 SDK 的 send/recv

- 唯一入口：`send(method, params)` 下发、`recv` 取事件、`connect/close` 管生命周期。禁止 desktop 直连 MQTT、禁止自拼 topic、禁止解析 classical 协议帧。
- 方法名与参数保持"数据"，desktop 不感知 job/jog/device 的 schema 细节；设备能力差异由 iot 侧解释。
- 设备句柄由 iot 分配，desktop 只持有不透明值；断线由 iot 声明语义（失败/重连/事件），desktop 不自行重连。

### R3 cloud：只经 MCP/HTTP

- 唯一入口：MCP Streamable HTTP + `account.*` tool。禁止 import Go、禁止直连数据库、禁止复制业务规则到前端。
- 鉴权凭据只存系统钥匙串或环境变量，不进工程文件、不进日志。

## 3. 本地优先（硬验收）

上游是**可选增强**，不是启动前置条件。下表每一行都是验收项，不是设计意图：

| 故障 | 要求行为 |
|---|---|
| mako dylib 不存在 | 正常启动；AI 面板显示"不可用"；编辑/CAM/导出/保存全部可用；不弹模态框、不无限重试 |
| `MAKO_API_KEY` 缺失 | 同上，提示指向配置入口，不抛栈 |
| `mako_engine_create` 失败 | 返回错误码 + `mako_last_error` 文案；单次失败不自动重试，允许用户手动重试 |
| 运行中引擎异常关闭（`POLL_CLOSED` 早于终态） | 视为 poisoned：销毁 run/engine，重建并 `mako_resume`；失败则降级为不可用，工程不受影响 |
| iot 不可用 | 不显示"已连接"；导出 G-code 到文件仍可用；不伪造设备成功回执 |
| cloud 不可用 | 一期无入口，不影响任何本地功能 |
| 任一上游调用超过超时 | 主链路不受阻；超时上报为状态事件，不阻塞 UI 线程 |

**验收口径**：断网/删库/删 dylib 后重启，应用可用性 = 100% 本地功能，且 e2e 12 条不回归。

## 4. 一期范围（mako）

- 把 `IAgentHost` 接进核心注入与 UI 状态（现在是死代码）；
- 新增 mako 适配器（C ABI 绑定 + 生命周期 + 事件映射 + 降级实现）；
- 打包：dylib 随包携带并能被加载（asar 外置），缺库时降级；
- 与会话相关的一切仍以工程/任务目录为界，不新增工程格式字段。

## 5. 不做（明确排除）

- 不做 iot 实现，只留端口与 `Unavailable` 实现；不自建 iot 侧车进程（那是 iot 仓的事）。
- 不做 cloud、不做账号登录、不做社区。
- 不改 `.cavo` 格式，不写入 `agent/` 段（架构文档里的设想留到有真实需求时再说）。
- 不做多会话并发、不做队列/steer（v6 能力）、不做图像输入（v8 能力）。
- 不做 utility process 隔离（见 design §6 的触发条件）。

## 6. 必须等上游冻结的清单

不是"等上游一句话"，是四条可判定的判据：

| 上游 | 缺什么 | 冻结判据 |
|---|---|---|
| mako | **无 ABI 版本查询函数**（头文件里没有 `mako_abi_version()` 之类） | 上游提供版本查询，或书面承诺"只增不改 + 事件 schema 版本化"；在拿到之前，desktop 用符号探测 + 最小面规避 |
| mako | 事件 `EventEnvelope` 的 schema 版本与兼容承诺未成文 | 头文件或 spec 写明未知事件/未知字段的处理契约 |
| mako | 发布产物形态（平台矩阵、库名、依赖的动态库）未定 | 给定 macOS/Windows/Linux 产物清单，desktop 才敢写打包规则 |
| iot | 没有非 Rust 宿主可调用面 | 出现以下任一：① `cdylib` + C 头（含版本函数）；② 宿主进程 bin，走长度前缀 JSON 的 stdin/stdout 或本地 socket。且 `AppIpcCommand` 字段语义冻结、`recv` 的空/错语义写明 |
| cloud | MCP endpoint 路径、鉴权、tool schema 版本未定稿 | 三者成文，才谈接入 |

## 7. 验收（本 spec 的通过条件）

- 三份文档（requirements/design/tasks）自包含，不依赖口头上下文；
- 三条接缝的"唯一入口"可被代码审查判定（能指出该进哪个文件、不该出现什么）；
- 本地优先矩阵每一行都有对应测试手段（单测或故障注入）；
- 一期范围与不做项无歧义，实现期不需要再问"这个算不算范围内"。
