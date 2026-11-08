# V13 · 设备控制与虚拟状态可视闭环 — Design

## 1. 分层与数据流

```text
DevicePanel / JogControls / useIot
          | typed IPC
          v
IotService ---- JobDispatch ---- CloudFiles
    |               |
    | request       | waitForJobState(job_id, phases)
    v               v
NativeIotClient serial queue
    | napi Promise
    v
iot-bridge -> iot-app -> MQTT -> maker-cloud auth -> virtual device
                                                  |
                    device.job.state / jog.position
                                                  v
                  DeviceStateTracker -> push -> renderer
```

8787 不在图中，也不是 maker-desktop 的依赖。其 HTTP/SSE/未来 WS 只属于浏览器本地面板。

## 2. 控制输入与安全停止

- `parseControlCommand(unknown)` 在 IPC 边界完成白名单校验；renderer 类型只改善开发体验，不能替代运行时校验。
- JogControls 用 `activeRef` 保证一次按压只发一次 start；所有释放路径调用同一个 `stopActive()`，先清 ref 再发送，天然幂等。
- stop 无需等待 start 的设备 Response。NativeIotClient 的 Promise 链只序列化 bridge 调用，确保 start 的 `bridge.send()` 完成并进入 Rust worker 后才调用 stop；不同动作的设备 Response 仍可异步到达。

## 3. 状态跟踪器

`DeviceStateTracker` 是纯内存边界，先严格解析事件，再应用 runtime/sequence 规则：

- `jobSeq` 与 `positionSeq` 分离；
- 新 runtime 首次出现时清空两个缓存和水位，并把旧 runtime 加入 retired set；
- retired runtime 的迟到事件直接丢弃；
- deviceId 改变时 `reset()`，包括 retired set；
- parser 不补齐或推测任何字段，尤其不为 indeterminate progress 发明 percent。

IotService 每次 connect 成功后发送 get_status。该 Response 仅结束请求；真正的快照仍由随后收到的两个 Event 更新。连接中断不清空最后快照，以便重连期间显示最近状态；新 deviceId 必须清空。

## 4. 作业状态机

```text
cloud upload (local indeterminate)
  -> download Response(job_id)
  -> wait downloaded/loading/loaded/running
  -> load Response -> wait loaded/running
  -> start Response -> wait running
  -> wait finished | failed | cancelled
```

- Response 与 Event 是两条独立通道。JobDispatch 只把 Response 当作命令接受；步骤成功由同 job_id 的权威 Event 决定。
- tracker 保存最新事件，因此 Event 先于 Response 到达时，后注册 waiter 仍会立即命中。
- waiter 遇到同 job 的任一终态即返回，由 JobDispatch 将 failed/cancelled 转为失败。
- transport disconnect、manual disconnect、dispose 统一拒绝 waiter。另有 state/disposed 前置检查，封住“清理刚完成、waiter 才注册”的微任务竞态。
- `jobDispatchInFlight` 在 main 阻止所有并发入口；renderer 的 `dispatchPending` 立即禁用重复点击。锁不依赖设备事件，覆盖云上传窗口。

## 5. renderer 模型

`useIot` 首先读取包含 job/position 的 state snapshot，再增量合并五类推送。连接状态事件不会覆盖设备快照；deviceId 变化会清空旧 job/position。

- `deviceBusy` 仅由 downloading/downloaded/loading/loaded/running 推导；
- `busy = dispatchPending || deviceBusy`；
- 上传阶段使用无 value 的本地 progress；
- 设备 determinate progress 直接使用 percent 作为 `<progress value>`；indeterminate 不设置 value；
- `job-done` 显示编排结果，但不能覆盖或伪造设备 phase。

## 6. Fake 与测试

FakeIotClient 用同一 schema 发事件：get_status 重放 job/position；jog 更新坐标；download 故意先发 downloading 再回 Response；随后发 downloaded/loading/loaded/running/finished。这样 E2E 对早到事件缓存、权威终态和坐标更新都有真实约束。

单测分别覆盖解析/水位、native 调用顺序、IotService 生命周期竞态、并发 dispatch 和 JobDispatch phase 等待；Electron E2E 覆盖 renderer 到 Fake 的完整闭环。

## 7. 真实链路手动验收

真实链路验收脚本固化在 `scripts/iot/v13-native-acceptance.{ts,sh}`，在共享身份和服务空闲时显式执行：

```bash
npm run acceptance:iot:v13:manual
```

runner 从仓库相对位置定位源码、native binding 和相邻 maker-cloud 的被忽略 `.demo-env`；也可通过 `CAVO_IOT_DEMO_ENV`、`CAVO_IOT_*` 显式传入环境。凭据、预签名 URL、bundle 和完整 trace 均不进入 Git。该命令固定使用 app A，会与同身份连接冲突；执行前必须确认共享身份和服务空闲。该命令不属于普通 `test` / `e2e`，不会在日常测试中连接共享 MQTT、app A/B 或 8787。

2026-11-05 总架构亲验覆盖真实 `.node`、`NativeIotClient`、`IotService`、`JobDispatch`、maker-cloud 授权/S3 和 C 虚拟设备，身份为 app A：Y 连续移动 2.7 后停止，5 条 MQTT position 与 WebSocket 一致；作业经历 downloading、downloaded、loading、loaded、running、finished 六阶段并到达 100%，61 条 MQTT job state 与 WebSocket 一致；G91 非法作业明确 failed；原生断连重连后收到 job/position 完整快照，并与同一 WebSocket state 的序号、进度和 XYZ 严格一致。重连允许 position sequence 从最后运动事件单调前进到当前完整快照 sequence，job/position 水位仍独立。

本次亲验没有操作旧 Electron app B 真实 UI，因此结论只覆盖上述 app A 原生链路，不外推为全量真机或 Electron UI 亲验。轻量证据保存在 `xt-line/docs/交换区-不提交/v13-iot-evidence/`，不把运行 trace 复制进正式规格。

## 8. 回滚

产品事务对应本地提交 `bc74f4c4be390795d32fb14caefba6d97e8656f6`；回滚产品时 revert 该提交，v12 `89cb4587f368fdd8c6b56f9aa25856afda56a4a5` 仍是完整可构建基线。验收脚本与记录由后续独立提交固化，可单独 revert，不需要回滚 maker-cloud、iot-kit 或设备仓库。
