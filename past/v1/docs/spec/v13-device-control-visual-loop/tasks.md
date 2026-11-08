# V13 · 设备控制与虚拟状态可视闭环 — Tasks

## 1. 控制面

- [x] 1.1 定义并在 IPC 运行时校验严格 ControlCommand union
- [x] 1.2 增加 XYZ 双向 JogControls，覆盖 pointer、keyboard、blur、visibility、unmount 安全停止
- [x] 1.3 NativeIotClient 增加 bridge 调用串行队列与顺序测试
- [x] 1.4 设备身份与连接状态分开展示，补齐中英文文案

## 2. 权威事件

- [x] 2.1 定义 job state、progress、position 类型与严格 parser
- [x] 2.2 实现 job/position 独立 sequence 水位、runtime 切换、旧 runtime 抑制和 device reset
- [x] 2.3 connect/reconnect 自动 get_status；断线/dispose 清理 pending 与 waiter
- [x] 2.4 preload/renderer state snapshot 和推送类型接通

## 3. 作业闭环

- [x] 3.1 download Response 强制 job_id，并按同 job 等待 downloaded/loaded/running/terminal
- [x] 3.2 finished 唯一成功；failed/cancelled/legacy accepted-only 明确失败
- [x] 3.3 支持 Response 前早到 Event；禁止 sequence gap 猜测或业务重放
- [x] 3.4 renderer/main 双层并发 dispatch 锁
- [x] 3.5 FakeIotClient 发出完整 job/position 事件流

## 4. 可视化

- [x] 4.1 显示 XYZ、job_id、本地化 phase、精确 phase、simulated/time_scale 和 reason
- [x] 4.2 determinate/indeterminate 使用真实原生 progress 语义
- [x] 4.3 jobDone 与权威设备状态分离；busy 由 dispatch pending + 设备活动 phase 推导

## 5. 验证与交付

- [x] 5.1 定向单测覆盖命令、native 顺序、tracker、service 和 dispatch
- [x] 5.2 更新 Electron E2E 覆盖位置、终态、进度和模拟倍率
- [x] 5.3 全量 test/build/e2e 通过，恢复 v9 sample fixture
- [x] 5.4 自审改动范围、生成物和敏感信息
- [x] 5.5 写交换区交付报告并创建一个本地提交
- [x] 5.6 向 `codex.架构` / xt-总架构-gpt 汇报最终结果
- [x] 5.7 将真实链路 harness 固化为显式手动命令 `npm run acceptance:iot:v13:manual`，不接入普通 unit/E2E
- [x] 5.8 总架构亲验 app A 真实 `.node` + maker-cloud 授权/S3 + C 设备：Y 移动 2.7 后停止，5 条位置和 61 条作业状态与 WS 一致，六阶段 finished/100%，G91 failed，断连重连快照一致

> 5.8 不包含旧 Electron app B 真实 UI 操作，也不代表全量真机验收。轻量证据位于 `xt-line/docs/交换区-不提交/v13-iot-evidence/`。
