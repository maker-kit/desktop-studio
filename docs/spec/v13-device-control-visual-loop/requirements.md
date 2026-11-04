# V13 · 设备控制与虚拟状态可视闭环 — Requirements

> 目标：maker-desktop 通过既有云居中业务链路提供安全的 XYZ 点动控制，并以虚拟设备主动事件作为作业进度、终态和坐标的唯一权威来源。
> 基线：maker-desktop v12 commit `89cb4587f368fdd8c6b56f9aa25856afda56a4a5`。
> 边界：本事务只改 `desktop-studio`；不改 maker-cloud、iot-kit SDK/协议、ESP32，不连接或控制 8787 本地面板进程。

## 1. 架构约束

- R1.1 业务路径保持 `renderer -> preload/IPC -> main/IotService -> napi -> iot-app -> MQTT -> maker-cloud 授权 -> virtual device`。
- R1.2 8787 的 HTTP/SSE/未来 WebSocket 仅服务浏览器本地面板；maker-desktop 禁止连接 8787。
- R1.3 renderer 不直连 MQTT、云 HTTP 或原生插件；插件仍只由 `nativeIotClient.ts` 加载。
- R1.4 不增加依赖，不改变云授权、设备协议或部署配置。

## 2. 点动控制

- R2.1 IPC 只接受三种严格结构命令：`jog-start {axis, direction, feedrate}`、`jog-stop {axis}`、`status`。
- R2.2 `axis` 只能是 `x|y|z`，`direction` 只能是 `+|-`，`feedrate` 必须是有限正数；拒绝原始 method/params 和额外字段。
- R2.3 UI 提供 X+/X-/Y+/Y-/Z+/Z-。pointer 或 Space/Enter 按下只发一次 start；释放、取消、丢失捕获、窗口失焦、页面隐藏和卸载均汇合到幂等 stop。
- R2.4 stop 不等待设备 Response，但必须保证 start 已进入原生命令队列；NativeIotClient 串行调用 bridge，避免独立 napi AsyncTask 乱序入 Rust worker。
- R2.5 未连接、作业下发或设备处于活动作业 phase 时禁用点动；状态查询不伪造设备状态。

## 3. 权威设备事件

### R3.1 `device.job.state`

```ts
{
  runtime_id: string;
  device_seq: number;
  job_id: string | null;
  phase: "empty" | "downloading" | "downloaded" | "loading" |
         "loaded" | "running" | "finished" | "failed" | "cancelled";
  progress: {
    mode: "determinate" | "indeterminate";
    percent?: number;
    bytes_received?: number;
    bytes_total?: number;
    segment?: number;
    eta_seconds?: number;
  };
  reason: string | null;
  simulated: true;
  time_scale: number;
}
```

- determinate 的 percent 若存在必须为 0–100；indeterminate 不允许携带 percent。
- `finished` 是唯一成功终态；`failed`、`cancelled` 均为失败。

### R3.2 `device.jog.position`

```ts
{
  runtime_id: string;
  device_seq: number;
  x: number;
  y: number;
  z: number;
  simulated: true;
}
```

### R3.3 顺序、重启与恢复

- job 与 position 是独立稀疏流，各自维护 `device_seq` 水位；相同序号可在两个流中各应用一次。
- runtime_id 变化时重置两个水位和缓存；已经退役的 runtime 迟到事件不得切回旧状态。
- 选择其他 deviceId 时清空设备状态。
- connect/reconnect 后自动发 `device.device.get_status`；设备重放当前 job、position 并注册观察者。序号缺口不触发额外刷新。
- 断线、显式 disconnect、service dispose 必须立即拒绝未完成 Response 和 job-state waiter；业务命令不自动重放。

## 4. 作业下发

- R4.1 upload 是 maker-desktop 的真实云上传步骤；只可显示本地 indeterminate 状态，不得伪造设备百分比。
- R4.2 main 与 renderer 均阻止并发 dispatch，覆盖上传尚未产生设备事件的窗口。
- R4.3 `device.job.download` Response 必须返回非空 `job_id`；Response 只表示接受，不表示步骤完成。
- R4.4 同一 job_id 依次等待设备事件：downloaded -> loaded -> running -> terminal。允许已经越过目标 phase 的同 job 事件满足前序等待。
- R4.5 只有收到 `finished` 才推送 `job-done ok=true`；failed/cancelled、断线、超时或 legacy accepted-only 均失败。legacy 错误必须明确为“不支持作业状态确认”。
- R4.6 download Response 之前到达的 downloading/downloaded 事件必须被缓存并可满足后续 waiter。

## 5. 状态可视化

- R5.1 设备身份与连接状态分开显示；显示真实 XYZ 坐标。
- R5.2 显示 job_id、精确英文 phase 值及本地化说明、simulated、time_scale 和终态 reason。
- R5.3 determinate 使用原生 `<progress value>` 和设备 percent；indeterminate 使用不带 value 的 `<progress>`。
- R5.4 忙碌状态由本地 dispatch pending 锁与权威设备活动 phase 共同决定，不使用计时器猜测。
- R5.5 FakeIotClient 必须发出与正式契约一致的状态/坐标事件；E2E 不得用 accepted-only Response 判成功。

## 6. 验收

1. 严格命令解析、native 排序、状态 tracker、生命周期清理、JobDispatch 和并发锁单测通过。
2. TypeScript 与生产构建通过。
3. Electron E2E 验证连接、pointer/keyboard 点动、XYZ 更新、download/load/run/finished、100% 原生进度、模拟倍率及断线自动恢复。
4. 全量 `npm test`、`npm run build`、`npm run e2e` 通过；v9 sample fixture 与 HEAD 一致。

## 7. 不做

不修改共享协议或设备实现；不接 8787；不做真实硬件验收、作业取消、多设备并行、上传百分比、断点续传、业务请求重放、截图或录屏取证。
