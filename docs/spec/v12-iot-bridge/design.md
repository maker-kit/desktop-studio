# V12 · iot 桥接与作业下发 — Design

## 1. 分层

```
renderer (React)
  JobActions / DevicePanel / IotSettingsDialog
      │ IPC (invoke + push)
      ▼
main: IotService（连接状态机、动作表、请求超时、退避重连）
      ├── IotClient（接口）
      │     └── NativeIotClient（唯一 require .node 的文件）──▶ native/iot-bridge (napi-rs)
      │                                                          └── iot_app::AppSdk + iot_common::MqttTransport
      └── CloudFiles（预签名上传 / PUT / 预签名下载）
            └── iot-server HTTP /v1/files/*
```

- 依赖单向：renderer → preload → main/IotService → IotClient / CloudFiles。
- `IotClient` 是传输适配器，不是业务端口；`IDeviceDispatch`（v10）不动（B4）。
- 测试注入 `FakeIotClient` 与 `FakeCloudFiles`（同一接口），E2E 不碰网络。

## 2. 身份、路由与授权

- Studio 身份 `app:B`：`MqttConfig::app("B", ..)` → client id `app-B`、principal `app:B`、发布 `app/B/send`、订阅 `app/B/recv`、本地地址 `client:B`。
- 请求 Frame：`source=client:B, target=device:A`；relay 校验 topic 与 source 一致性、查 grant 后转 `iot/A/down`。
- 设备回复：`source=device:A, target=client:B`（`Session::send_response` 回 `request.source`），relay 转 `app/B/recv`。
- 面板 app:A 与设备 device:A 同时在线，互不影响；设备主动 Event 仍发往面板（Session target `client:A`），本期不消费。
- 授权：`app:B ↔ device:A` 双向 grant；面板自身 `app:A ↔ device:A` 双向 grant。

## 3. 作业下发时序

```
renderer: 生成 job bytes（runCam + renderGcode，沿用画布方言，文件名 job-<ts>.<ext>）
   │ invoke cavo:iot-dispatch-job(bytes, name)
   ▼
main/JobDispatch:
  1. CloudFiles.presignUpload("text/plain")  → {object_key, method, url, headers}
  2. PUT url（带 headers）                    → 文件进 OSS
  3. CloudFiles.presignDownload(object_key)   → file_url（预签名 GET）
  4. IotService.request("device.job.download", {file_url})  ≤60s
  5. IotService.request("device.job.load", {})               ≤15s
  6. IotService.request("device.job.start", {})              ≤15s
  每步结束向 renderer 推 job-progress{step, ok, ms, code?, message?}；失败即停。
```

- 上传/预签名走 `main`（Node fetch），renderer 不直连云。
- 预签名 URL 的 Host 必须是 Studio/设备可达地址（见 §8 部署前提）。

## 4. TS 接口（`src/main/iot/IotClient.ts`）

```ts
export interface IotConnectOptions {
  brokerUrl: string; appId: string; password: string; deviceId: string;
}
export type IotEvent =
  | { type: 'connection'; state: 'connecting' | 'connected' | 'disconnected'; error?: string }
  | { type: 'response'; requestId: number; ok: boolean; result: unknown }
  | { type: 'failed'; requestId: number; reason: string }
  | { type: 'event'; method: string; params: unknown };
export interface IotClient {
  connect(options: IotConnectOptions): Promise<void>;
  disconnect(): Promise<void>;
  send(method: string, params: unknown): Promise<{ requestId: number }>;
  onEvent(listener: (event: IotEvent) => void): () => void;
}
export interface CloudFiles {
  upload(bytes: Uint8Array, filename: string, contentType: string): Promise<{ url: string; objectKey: string }>;
}
```

## 5. Rust 插件（`native/iot-bridge`）

- 结构（按职责拆文件，不写巨石）：
  - `lib.rs`：`#[napi]` 门面（connect / send / disconnect / subscribe）。
  - `client.rs`：`Inner { app: AppSdk, handle: Option<DeviceHandle>, tsfn }` 与轮询线程；`Arc<Mutex<Inner>>`。
  - `config.rs`：broker URL → `MqttConfig`（mqtt/mqtts、host、port），纯函数 + 单测。
  - `events.rs`：`AppMessage` → JSON（纯函数 + 单测）。
- `connect(optionsJson)`：AsyncTask（libuv 线程池）内构造 `MqttConfig::app(id, host, port).with_credentials(app_principal(id), password).with_tls(url 以 mqtts:// 开头)`，`AppSdk::connect(Addr("device", deviceId), MqttTransport)`；成功后存 handle。
- `send(method, paramsJson)`：AsyncTask 调 `AppSdk::send`，返回 request_id。
- `disconnect()`：AsyncTask 调 `AppSdk::close`，清 handle；未完成请求由 SDK 以 `Failed` 推出。
- `subscribe(callback)`：建 `ThreadsafeFunction<String>`，启动轮询线程（每 10 ms 一次，单次持锁只做一次非阻塞 `recv`）；`Err` → 推 `{type:'connection', state:'disconnected', error}` 并清 handle。
- 事件 JSON 与 TS `IotEvent` 一一对应；`Response {request_id, ok|err}` 保留原始值供 UI 摘要。
- 构建：`napi build --platform --release` → `native/iot-bridge/iot-bridge.<triple>.node`；`npm run build:iot`。`.node` 与 `target/` 不入库。

## 6. 主进程

- `src/main/iot/IotService.ts`：状态机（含退避 1/2/4/5 s）、`request(method, params, timeoutMs)`（按 request_id 关联 Promise、超时、断线失败）、动作表、向 renderer 推状态。
- `src/main/iot/actions.ts`：jog / stop / get_status 的 method+params+timeout（与面板 `model.rs` 对齐，表单测）。
- `src/main/iot/JobDispatch.ts`：§3 的六步编排；只依赖 `IotService` 与 `CloudFiles` 接口。
- `src/main/iot/CloudFiles.ts`：`POST /v1/files/uploads` → PUT → `POST /v1/files/downloads`；固定 `X-Iot-Owner-Id`；错误统一为 `{code, message}`。
- `src/main/iot/settings.ts`：`userData/iot.json` + `safeStorage`；`get()` 不含密码、只返回 `hasPassword`。
- `src/main/iot/ipc.ts`：注册 IPC 与推送；`src/main/index.ts` 只做装配。
- 状态推送频道 `cavo:iot-event`：`{type:'state'|'action-result'|'job-progress'|'job-done', ...}`。

## 7. 配置与安全

- 默认：`mqtt://127.0.0.1:1883`、app `B`、device `A`、cloud `http://127.0.0.1:8080`、owner `demo-owner`。
- 密码只存 `safeStorage` 密文；不进日志、不进 IPC 到 renderer；错误信息脱敏。
- 环境变量覆盖用于 E2E/集成：见 requirements §R5。
- 固定 owner + 明文 dev HTTP 仅限本机演示；接 user service 前不得外露。

## 8. 环境准备（一次性，验收前必须成立）

1. **owner 迁移**（已裁）：备份后删除 `owner-e2e` 遗留的 app A / device A（`app_device_grants` 为空），用 `X-Iot-Owner-Id: demo-owner` 重新登记：
   - `POST /v1/apps {"app_id":"A"}`、`POST /v1/devices {"device_id":"A"}`、`POST /v1/apps {"app_id":"B"}`
   - `PUT /v1/grants/A/A {"app_to_device":true,"device_to_app":true}`
   - `PUT /v1/grants/B/A {"app_to_device":true,"device_to_app":true}`
2. **S3 可达**（已裁，改 `maker-cloud/deploy`，dev-only）：
   - `docker-compose.yml`：SeaweedFS 端口 `0.0.0.0:9000:8333`；`IOT_S3_ENDPOINT: "${IOT_S3_ENDPOINT:-http://seaweedfs:8333}"`。
   - `demo-up.sh`：探测到 LAN IP 时 `export IOT_S3_ENDPOINT="http://$IOT_DEMO_LAN_IP:9000"`，再 `compose up -d`。
   - 验证：`curl` 预签名 PUT/GET 从宿主机可达；iot-server 容器经 LAN IP 可达（已用 55432 实测同模式）。
3. **插件构建**：`npm install`（加 `@napi-rs/cli`）→ `npm run build:iot`。
4. 启动顺序：`demo-up.sh` → 8787 面板 → Studio（`npm run dev`）。

## 9. IPC / preload

`window.cavoNative.iot`：
- `state()`、`run(action)`、`dispatchJob(bytes, name)`、`settingsGet()`、`settingsSet(patch)`、`onEvent(cb)`。
- 频道：`cavo:iot-state`、`cavo:iot-run`、`cavo:iot-dispatch-job`、`cavo:iot-settings-get/set`；推送 `cavo:iot-event`。

## 10. renderer

- `hooks/useIot.ts`：订阅推送、动作调用、本地“最近结果/作业步骤”状态。
- `components/DevicePanel.tsx`：替换 `JobActions` 里“未连接设备”一行（状态点 + 文本 + 四按钮 + 最近结果 + 齿轮）；`JobActions` 仍负责“预览/加工”。
- `components/IotSettingsDialog.tsx`：broker / app id / device id / cloud / owner / 密码（留空表示不改）。
- i18n：zh/en 两份新增键；无硬编码文案。

## 11. 测试

- 单测（vitest）：
  - `IotService`：连接→connected、传输错误→disconnected+退避序列、请求超时、断线时 pending 失败、动作表与面板一致、request_id 关联。
  - `JobDispatch`：六步顺序、任一步失败即停且保留前序结果、上传失败不发送设备请求。
  - `CloudFiles`：用本地 http server 假云验证 presign→PUT→presign 顺序与错误映射。
  - `settings`：密码加密存储、get 不泄露密码、坏 JSON 回退默认。
- E2E（Playwright，`CAVO_E2E=1`）：Fake 客户端/Fake 云 → 显示已连接 → jog 成功 → 下发作业四步成功 → 模拟断线后 3 s 内显示未连接 → 自动恢复。
- 集成（`CAVO_IOT_IT=1` + 真实密码，默认跳过）：真实 broker + iot-server + 面板，覆盖验收 1–4，输出带时间戳日志。

## 12. 风险与取舍

- 轮询 10 ms 的 CPU 开销可接受（单设备）；不做事件驱动，因为 `AppSdk` 只暴露 `recv`。
- 请求超时在 TS 层；SDK 不提供取消，超时后迟到响应按“未知 request_id”丢弃并记日志。
- 上传失败/云不可达时作业下发在第一步失败，不进入设备请求。
- 预签名 URL 依赖 LAN IP，属 demo 部署约束，不进 Studio 代码。
