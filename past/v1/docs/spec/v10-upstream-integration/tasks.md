# V10 · 上游集成（第 1.2 期：mako-core）— Tasks

> 当前只起草规格，未放行实现。以下是实现顺序，不是多层阶段门禁。
> 不调用付费模型；真实 C ABI 集成统一使用本地 fake OpenAI-compatible endpoint。

## 0. 总架构先裁决

- [ ] D1：批准 koffi 2.16.3 精确依赖，或选择 mako-core Node-API shim。
- [ ] D2：批准现有 MCP stdio adapter，或要求 mako-core 新增宿主工具 C ABI。
- [ ] D3：接受 maker_write 临时映射为 network，或要求 mako-core 增加 host_write / external_write；禁止伪造 path 或标 read_only。
- [ ] D4：确认 adapter 用 process.execPath + ELECTRON_RUN_AS_NODE，或另带 helper。
- [ ] D5：接受第一方 adapter 短暂继承 API key，或要求 mako-core 对 MCP child 执行 env_clear + 环境白名单。
- [ ] 未完成以上裁决前，不安装依赖、不改 mako-core、不进入业务实现。

## 1. 先完成创建矩形并可撤销的纵向通路

- [ ] 定义 main <-> MakoSessionWorker 的 typed message union，requestId / sessionId 全链路关联。
- [ ] 将无调用方的 src/core/agent.ts 演进为纯数据 command / event / snapshot 类型，移除同步 Stub，不保留第二套 agent 抽象。
- [ ] 建 worker_thread；C ABI binding、engine / run / last_error 全部只存在于 worker。
- [ ] 按 D1 实现最小函数表：create、submit、continue、poll、decide、cancel、status、run destroy、engine destroy、last_error。
- [ ] 建 maker MCP adapter，严格实现 Content-Length stdio framing 和 initialize / tools/list / tools/call。
- [ ] main 增加 EngineCreateCoordinator，串行设置 / 恢复原生 std::env 所需的 key 与 bridge 变量；不得依赖 worker process.env 隔离假设。
- [ ] 建 main ToolRouter 与 renderer MakerToolHost；session token / webContents / document token 校验。
- [ ] 只开放 rectangle_create；renderer 使用 geometryFromRect + createObject + AddObjectsCommand。
- [ ] 跑通：自然语言 -> fake model -> mako-core -> rectangle_create -> SceneStore -> 画布 -> Undo。
- [ ] 证明 ActionRequest 仅展示，没有第二次执行。

## 2. 补齐聊天生命周期

- [ ] TextDelta / StreamReset / Text / Done / Error reducer。
- [ ] 首轮 submit、终态后 continue_task，多轮共用同 engine。
- [ ] NeedConfirm -> decide(approve / reject)，不静默批准写工具。
- [ ] cancel 后继续 poll 到终态；run_destroy 后回 idle。
- [ ] unavailable / idle / running / awaiting-confirmation / cancelling / error UI。
- [ ] 同一会话禁止并发 run；本期不接 enqueue / steer。

## 3. 扩展 maker 工具

- [ ] scene_get：有界画布 / 对象摘要。
- [ ] selection_get：当前 selectionRef 的有效对象。
- [ ] circle_create：diameter / 2 传 geometryFromCircle。
- [ ] objects_move：TranslateObjectsCommand。
- [ ] objects_scale：正比例校验后单个 TransformObjectsCommand。
- [ ] objects_delete：DeleteObjectsCommand。
- [ ] objects_set_laser：合并、校验最终 LaserAttr 后单个 SetLaserAttrCommand。
- [ ] history_undo / history_redo：复用 SceneStore 同一历史。
- [ ] 每个写工具完整预校验、一次 Command、一次 revision；错误零写入。
- [ ] 删除 / 撤销后过滤不存在的 selection id。

## 4. 隔离、关闭与失败

- [ ] sessionId 唯一绑定 worker、taskdir、webContentsId、documentToken。
- [ ] 打开 / 替换工程或 renderer reload 后旧工具调用返回 stale_session。
- [ ] toolRequestId 在会话存活期内幂等；超时重试不重复执行 Command。
- [ ] renderer / adapter / socket 断开时失败所有 pending request。
- [ ] 关闭按 cancel -> poll terminal / CLOSED -> run destroy -> engine destroy -> disposed ACK。
- [ ] 清理超时进入 quarantined，不提前 destroy 活动 handle。
- [ ] 缺 dylib / key / adapter 时 AI unavailable，编辑、预览、导出和设备功能仍可用。
- [ ] API key、bridge token、完整 args 和路径不进 renderer / 日志 / config_json。
- [ ] 按 D5 验证 adapter 环境：接受方案必须启动即删除 key 且测试不泄漏；env_clear 方案必须由 mako-core owner 提交并冻结跨平台白名单。

## 5. 打包与现有入口

- [ ] dylib、worker bundle、adapter 放入可解析的包内位置；dylib 在 asar 外。
- [ ] 按 D4 验证 macOS / Windows / Linux adapter 启动形态。
- [ ] allowed_tools 只列 maker MCP 工具，并提供最小 mako skill_dir 过滤 ToolRegistry；模型不得看到 shell / read_file / write_file / http_request。
- [ ] agent 修改后，现有 Preview 可读取同一 SceneStore。
- [ ] 现有 Export 可生成 G-code。
- [ ] 现有 Dispatch 保持用户手动触发；不得新增自动加工 tool。

## 6. 验收用例

- [ ] 创建 100 x 60 mm 矩形。
- [ ] 创建直径 20 mm 圆。
- [ ] 圆向右移动 10 mm。
- [ ] Undo 恢复移动前位置，Redo 再次右移。
- [ ] 现有 Preview 显示两对象。
- [ ] 现有 Export 生成 G-code。
- [ ] 参数错误、未知 id、stale session、取消、adapter 断开均不产生部分写入。
- [ ] 真实 dylib 集成只连本地 fake endpoint，不调用付费模型。

## 7. 最小必要验收命令

实现期新增对应测试文件后，最小收口命令为：

~~~bash
npm test -- src/main/mako src/renderer/src/mako src/core
npm run build
env -u ELECTRON_RUN_AS_NODE npm run e2e:only -- e2e/mako.spec.ts
~~~

另提供一个显式手动命令，使用真实 libmako_core + 本地 fake endpoint 跑 C ABI / MCP adapter 纵向通路；该命令不得进入普通 unit / E2E，也不得读取真实付费模型凭据。命令名在实现时统一落到 package.json，不在 spec 期先造空脚本。

## 8. 实现约束

- 只改 maker-desktop；mako-core 与 mako-desktop 只读。
- 不搬 mako-desktop 整套 runtime / renderer。
- 不修改 .cavo，不新增 preview / export / dispatch agent tool。
- 不加第二套画布状态、命令历史或 selection 真相。
- 不新建平行规格或交付报告。
