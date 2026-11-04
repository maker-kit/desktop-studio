# V12 · iot 桥接与作业下发 — Tasks

## 0. 已裁决（2026-11-04）
- [x] 0.1 身份：Studio 独立 app `B`，与面板 app A 并存（原 B1 撤销）
- [x] 0.2 作业：补 download/load，job 文件 = 当前工程 G-code，上传 OSS 后下发
- [x] 0.3 依赖：napi 3.16.1 / napi-derive 3.7.0 / napi-build 2.6.0 / @napi-rs/cli 3.10.12
- [x] 0.4 端口层次：IotClient 传输适配器，IDeviceDispatch 仍是业务端口
- [x] 0.5 G94：撤回
- [x] 0.6 环境：owner 迁到 demo-owner；S3 endpoint 改 LAN IP（maker-cloud/deploy）

## 1. 前置（不属 v12 代码，先做）
- [x] 1.1 撤回 `src/core/cam.ts` 的 `G94`，`npm test`/`npm run e2e` 全绿后单独 commit
- [ ] 1.2 demo 数据迁移：删除 owner-e2e 遗留 app/device，登记 A、B、device A 到 demo-owner，补 A↔A、B↔A 双向 grant
- [ ] 1.3 `maker-cloud/deploy`：SeaweedFS 9000 绑 0.0.0.0、`IOT_S3_ENDPOINT` 用 LAN IP；重跑 demo-up；预签名 PUT/GET 从宿主机与容器各验一次
- [x] 1.4 `npm i -D @napi-rs/cli@3.10.12`、`package.json` 加 `build:iot`

## 2. 原生插件
- [x] 2.1 `native/iot-bridge`：Cargo.toml（锁定版本、path 依赖 iot-app/iot-common/iot-proto-core）、build.rs、.gitignore
- [x] 2.2 `config.rs`（URL→MqttConfig）与 `events.rs`（AppMessage→JSON），带单测
- [x] 2.3 `client.rs`：AsyncTask connect/send/disconnect + 轮询线程 + ThreadsafeFunction
- [x] 2.4 `lib.rs` napi 门面；`npm run build:iot` 产出 .node；`cargo test` 通过

## 3. 主进程
- [x] 3.1 `IotClient.ts` 接口、`nativeIotClient.ts`（唯一 require）、`FakeIotClient.ts`
- [x] 3.2 `IotService`：状态机、1/2/4/5 s 退避、request 超时与断线失败、动作表
- [x] 3.3 `settings.ts`：userData + safeStorage，密码不外泄；坏文件回退默认
- [x] 3.4 `CloudFiles.ts`：presign upload → PUT → presign download，owner 头，错误映射
- [x] 3.5 `JobDispatch.ts`：六步编排 + 逐步推送；失败即停
- [x] 3.6 `ipc.ts` + preload `window.cavoNative.iot`；main/index.ts 装配
- [x] 3.7 单测：状态机/退避/超时/动作表/JobDispatch/CloudFiles/settings

## 4. renderer
- [x] 4.1 `useIot` + `DevicePanel`（状态、四按钮、最近结果、作业四步）
- [x] 4.2 `IotSettingsDialog`（broker/app/device/cloud/owner/密码）
- [x] 4.3 i18n zh/en 键；未连接禁用；加工按钮不变

## 5. E2E
- [x] 5.1 `CAVO_E2E=1` 注入 Fake；已连接 → jog 成功 → 下发作业四步成功
- [x] 5.2 模拟断线 3 s 内显示未连接 → 自动恢复
- [x] 5.3 `npm run e2e` 全绿（≥26 项）

## 6. 验收与交付
- [ ] 6.1 真实链路验收 1–4：截图、`curl /api/state` 原文、断连时间戳日志、面板 app:A 仍在线
- [x] 6.2 `npm test`、`npm run e2e` 全绿（≥223 / 26）
- [x] 6.3 交付报告写 `docs/交换区-不提交/`；本地 commit（英文，正文含验收命令与真实结果）
