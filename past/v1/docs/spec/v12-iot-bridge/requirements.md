# V12 · iot 桥接与作业下发（演示 P0）— Requirements

> 目标：Studio 以**自己的 app 身份**经云居中链路连上设备，能发 jog / stop / get_status，能把当前工程的 job 文件（G-code）上传 OSS 后下发（download → load → start），并显示连接状态与每一步结果。三分钟内可演示。
> 基线：desktop-studio HEAD `de7da80`，工作区只多本目录。约束：不改 iot-kit 任何仓；本地 commit，不 push，不新建分支；不动画布；不引微前端。
> 依据：总架构 2026-11-04 裁决（见 §0）；`xt-line/docs/工程准则.md`；`iot-kit/sdk` 源码核实（session.rs / relay.go / postgres.go / panel model.rs）；`maker-cloud/deploy` 实测。
> 修订：2026-11-04 重写。初版 §0 的 B1 前提（“设备只回 client:A，所以不能并存”）经源码复核是**错的**，已撤销；随之把 download/load 纳入本期。

## 0. 裁决与更正

### 0.1 身份：Studio 是独立 app，不接管面板连接（原 B1 撤销）
- 事实：设备回复走 `Session::send_response` 的 `request.source`（`common-sdk/src/session.rs`），不是写死的 `client:A`。面板里的 `client:A` 只是设备 Session 的 **target**，用于设备主动发的 Event/请求（`iot_panel.rs` 第 56–75 行）。
- 云居中路由（`cloud-sdk/relay/relay.go`）：app 发 `app/{app_id}/send` → relay 按 `Frame.target` 转 `iot/{device_id}/down` → 设备；设备回复 `target=client:{app_id}` → relay 转 `app/{app_id}/recv`。
- 因此：**Studio 用自己的 app id（demo 用 `B`）即可与 8787 面板（app A）并存**；唯一会撞的是同一个 app id（MQTT client id 固定 `app-{id}`），本期不撞。不接管、不改 iot-kit。
- 授权前提：cloud 侧必须有 app 登记与 app↔device grant（`binding/postgres.go` `AuthorizeRelay`）。当前 DB 里 app A / device A 在 `owner-e2e` 下、**0 条 grant**，所以面板自己的请求也被 relay 拒（`iot-server` 日志 `relay denied ... code=forbidden`，即三次 download 超时的真因）。

### 0.2 作业文件：Studio 生成 → 上传 OSS → job.download（原 B2 变更）
- 任务文件就是 job 文件：当前工程经 CAM 生成的 G-code（与“加工/导出 G-code”同一条生成链）。
- 正确链路：生成 → 预签名上传 OSS → 预签名下载 URL → `device.job.download(file_url)` → `device.job.load` → `device.job.start`。
- 虚拟设备（面板内嵌 VirtualIo）的 download 只校验并记录 `file_url`，不取文件；真机才会 HTTP 取文件。本期验收以虚拟设备为准，不验证真机取文件。

### 0.3 依赖（B3，已批）
- Rust 新 crate `native/iot-bridge`（独立 Cargo.lock）：`napi =3.16.1`（`napi9`）、`napi-derive =3.7.0`、`napi-build =2.6.0`；path 依赖 `iot-app`、`iot-common`（feature `mqtt`）、`iot-proto-core`，指向 `../../../../iot-kit/sdk/...` 只读引用。
- npm devDependency：`@napi-rs/cli@3.10.12`。
- 版本已在 crates.io / npm 核实存在；本机 Rust 1.99.1、Node 24、Electron 37，N-API 无需 electron-rebuild。

### 0.4 端口层次（B4，已确认）
- v10 的 `src/core/device.ts` `IDeviceDispatch` 仍是唯一业务端口。
- 本期 `IotClient` 是**主进程传输适配器**（connect / send / disconnect / onEvent），不是第二个业务端口；四个基本动作与作业下发都不经过 `IDeviceDispatch`。将来“下发加工任务”在 `IDeviceDispatch` 内部基于 `IotClient` 实现。

### 0.5 G94 回归（已裁：撤回）
- `f804397` 在标准 G-code 头加了 `G94`，与 `core-contract`（锁 1.0.0、manifest 带 SHA-256、tablet 架构维护）的 fixtures 不一致。撤掉 `src/core/cam.ts` 里这一行；G94 是多数固件的默认进给模式，语义无损。fixture 不动。

### 0.6 环境（已裁）
- **owner 迁移**：删掉 `owner-e2e` 下遗留的 1 行 app / 1 行 device，把 app A、device A、app B 重新登记到固定 owner `demo-owner`（第一期不接 user service，用固定角色）。补 `A↔A`、`B↔A` 双向 grant（面板自身也要能控制）。
- **S3 可达**：`iot-server` 的 `IOT_S3_ENDPOINT` 现在是容器内部名 `http://seaweedfs:8333`，SeaweedFS 的 9000 只绑 `127.0.0.1`；预签名 PUT/GET 对宿主机 Studio 和局域网真机都不可达。
  改 `maker-cloud/deploy`（dev-only）：9000 绑 `0.0.0.0`，`demo-up.sh` 把 `IOT_S3_ENDPOINT` 设为 `http://<LAN_IP>:9000`（compose 用 `${IOT_S3_ENDPOINT:-http://seaweedfs:8333}` 兜底）。容器经宿主机 LAN IP 可达（已用 55432 端口实测），预签名 Host 与客户端一致。
  局域网暴露 S3 仅限 dev；LAN IP 变化后需重跑 `demo-up.sh`。

## 1. 环境前提（验收前必须成立）

| 项 | 值 |
|---|---|
| broker | `mqtt://127.0.0.1:1883`（容器 iot-broker） |
| cloud HTTP | `http://127.0.0.1:8080`（容器 iot-server） |
| 固定 owner | `demo-owner`（Studio 配置项；第一期直接发 `X-Iot-Owner-Id`，dev-only） |
| Studio app | `B`（broker principal `app:B` 已存在） |
| 设备 | `A`（8787 面板内嵌 VirtualIo） |
| grant | `A↔A`、`B↔A`，`app_to_device` 与 `device_to_app` 都 true |
| 密码 | `app:A` / `app:B` / `device:A` 由 `maker-cloud/deploy/.demo-env` 提供；不进仓库、不进日志 |

## 2. 功能需求

### R1 主进程 iot 桥
- R1.1 `native/iot-bridge`：napi-rs 插件，包装 `iot_app::AppSdk` + `iot_common::MqttTransport`，运行在 Electron 主进程。
- R1.2 导出方法一律返回 Promise（napi `AsyncTask` 跑在 libuv 线程池），JS 线程无同步 FFI：`connect` / `send` / `disconnect`。
- R1.3 `subscribe(callback)` 启动一个后台线程，每 10 ms 锁一次 `Inner` 调 `app.recv(handle)`，经 `ThreadsafeFunction`（NonBlocking）推回 JS；不占 JS 线程。
- R1.4 `src/main/iot/` 只对外暴露一个 TS 接口 `IotClient { connect, disconnect, send, onEvent }`；只有 `nativeIotClient.ts` 加载 `.node`。

### R2 连接与重连
- R2.1 状态：`disconnected` / `connecting` / `connected`，附最近一次错误文本；未配置密码时状态为“未配置密码”，不发起连接。
- R2.2 传输错误时关闭旧 handle，按 1 s → 2 s → 4 s → 5 s（上限）退避重连；成功后重置退避。用户手动断开或改配置后停止重连。
- R2.3 断线检测：broker 停止时 TCP 断开，3 s 内状态变 `disconnected`（keepalive 30 s 的静默挂起不在本期范围）。
- R2.4 不重试业务请求、不去重（iot-kit D19）；断线时未完成请求标记失败并显示。

### R3 动作
| 动作 | method | params | 响应超时 |
|---|---|---|---|
| jog | `device.jog.start` | `{"axis":"x","direction":"+","feedrate":1200.0}` | 5 s |
| stop | `device.jog.stop` | `{"axis":"x"}` | 5 s |
| get_status | `device.device.get_status` | `{}` | 5 s |
| download | `device.job.download` | `{"file_url":"<预签名 GET URL>"}` | 60 s |
| load | `device.job.load` | `{}` | 15 s |
| start | `device.job.start` | `{}` | 15 s |

### R4 作业下发（job 文件链路）
- R4.1 生成：renderer 用现有 CAM 生成链（与导出一致的 `runCam` + `renderGcode`，沿用当前画布方言）产出 job 文件 bytes；文件名为 `job-<timestamp>.nc`，前缀沿用当前方言扩展名。
- R4.2 上传：主进程 `POST /v1/files/uploads`（`content_type: "text/plain"`，带固定 owner 头）→ 按返回的 method/url/headers PUT 文件 → `POST /v1/files/downloads`（`object_key`）拿预签名 GET URL。
- R4.3 下发：按下表顺序逐条发送并等同一 `request_id` 的响应；任一步失败即停止，保留已完成步骤的结果。
- R4.4 UI 逐步显示：`upload → download → load → start`，每步 ✓/✗ 与耗时；成功后设备 `job_phase` 变 `running`。
- R4.5 导出预检（`preflight` + `confirmExport`）与“加工”共用；用户取消则不生成、不上传。

### R5 配置（主进程设置文件 `userData/iot.json`）
- 字段：`brokerUrl`（默认 `mqtt://127.0.0.1:1883`）、`appId`（默认 `B`）、`deviceId`（默认 `A`）、`cloudUrl`（默认 `http://127.0.0.1:8080`）、`ownerId`（默认 `demo-owner`）、密码（`safeStorage` 加密，只返回 `hasPassword`）。
- 密码不写日志、不发给 renderer、不进交换区/仓库。
- E2E / 集成测试可用环境变量注入：`CAVO_IOT_BROKER_URL`、`CAVO_IOT_APP_ID`、`CAVO_IOT_APP_PASSWORD`、`CAVO_IOT_DEVICE_ID`、`CAVO_IOT_CLOUD_URL`、`CAVO_IOT_OWNER_ID`。
- `CAVO_E2E=1` 且未设 `CAVO_IOT_IT=1` 时注入 `FakeIotClient` 与 `FakeCloudJob`；`CAVO_IOT_IT=1` 时走真实插件与真实云。

### R6 renderer
- 经 preload（`window.cavoNative.iot`）与 IPC 取状态、发动作；renderer 不加载插件、不连 broker、不调云 HTTP。
- 只在右侧底部 `JobActions` 现有“未连接设备”一行扩展：状态点 + 文本、四个按钮（jog / stop / 状态 / 下发作业）、最近一条结果（动作、成功/失败、设备返回摘要、耗时；作业下发为四步列表）+ 齿轮打开最小设置弹窗。
- 未连接时四个按钮禁用；“加工”按钮行为不变（导出）。

## 3. 验收（逐条取证）
1. 启动 broker、iot-server、8787 面板后启动 Studio：Studio 显示“已连接”（截图 + `__cavoTest` 读到的状态），面板 app:A 仍在线、按钮可用（证明并存）。
2. 点 jog：面板 `/api/state` 出现 `device handled request`（method `device.jog.start`），Studio 显示成功；`curl /api/state` 原文 + 截图。
3. 点“下发作业”：Studio 依次显示 upload / download / load / start 成功；`/api/state` 出现 `device.job.download`、`device.job.load`、`device.job.start` 三条 handled，`device.job_phase=running`；截图 + 原文。
4. `docker stop iot-broker`：3 s 内显示“未连接”；`docker start iot-broker`：自动恢复“已连接”。证据：带时间戳的状态日志。
5. `npm test`、`npm run e2e` 全绿，不少于现有 223 项单测 / 26 项 E2E（任务单 211 是旧基线）。
   E2E 不依赖真实 broker/云：Fake 客户端跑 UI 链路；真实链路只由 `CAVO_IOT_IT=1` 的集成路径覆盖。

## 4. 不做
设备管理页、多设备、设备发现、真实上传的进度条/断点续传、事件订阅 UI、局域网直连、TLS 证书界面、打包分发、真机取文件验证、user service 接入。

## 5. 已知限制与风险
- 设备主动发的 Event 仍发到设备 Session 的 target（面板 `client:A`），Studio 本期收不到、也不显示事件；不影响 Response。
- 预签名 URL 依赖当次 LAN IP；IP 变化需重跑 `demo-up.sh` 并重连。
- 固定 owner + `X-Iot-Owner-Id` 是 dev-only 信任模型；接 user service 前不得对外暴露。
- 局域网暴露 SeaweedFS 9000 是 dev-only；生产由部署层提供 mqtts/S3 访问控制。
- 虚拟设备不取文件，`file_url` 的真实可达性未经真机验证。
- `.node` 为构建产物，不入库；开发/验收前需 `npm run build:iot`。
