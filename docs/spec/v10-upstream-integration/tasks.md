# V10 · 上游集成 — Tasks

> 实现期任务清单。**本期（spec 期）不执行**。
> 硬约束：桌面 UI 技术栈未拍板 → P4 的 UI 落地部分暂停在"端口/状态机"，等拍板；P0–P3、P5 与壳无关，可先做。

## 前置（已完成，作为基线）

- [x] 只读摸排：HEAD `a24123b`（核UI解耦 + 真2.5D），工作区仅 `semantic-review/` 未跟踪与一处 sample 时间戳。
- [x] 基线全绿：单测 169/169、`src/core` 独立 tsc、build、E2E 12/12（沙箱内 Electron 启动 `kill EPERM`，沙箱外通过）。

## P0 · 端口接线（不依赖上游，先做）

- [ ] `src/core/index.ts` 导出 `agent.ts` / `device.ts`（现在没有导出，等于死代码）。
- [ ] core 加注入点：端口实现由宿主传入，core 内不出现任何具体实现 import。
- [ ] 实现 `UnavailableAgentHost` / `UnavailableDeviceDispatch`（行为见 design §6）。
- [ ] 端口契约测试：同一套用例覆盖 `StubAgentHost` / `UnavailableAgentHost`（句柄合法、不抛、事件顺序、dispose 幂等）。
- [ ] `IAgentHost` 加法扩展：`cancel?`、`capabilities`（可选，不破坏既有实现）。

**验收**：`npm test` 全绿且新增用例覆盖四种状态（idle/unavailable/running/terminal 的端口侧）；`src/core` 独立 tsc 仍通过；`boundary.test.ts` 仍零命中（端口不得引 DOM/Node）。

## P1 · mako 适配器骨架

- [ ] 绑定落地：按架构裁决选 `koffi` 或 Node-API shim；**依赖未批准则本项停**。
- [ ] 函数表 loader 可注入（为测试替身留缝）：真实实现按平台解析 dylib，假实现由测试注入。
- [ ] 句柄表：`string` 会话 id ↔ `{engine, run}`，单线程所有权，destroy 顺序 run→engine。
- [ ] 纯映射：错误码 → 稳定错误枚举；`EventEnvelope` → `AgentEvent`（未知类型丢弃并计数）。
- [ ] `BUFFER_TOO_SMALL` 重取一次；`poll_event` 空轮询退避。

**验收**：假 C ABI 下跑通 create/submit/poll/终态/dispose；无 dylib 时构造即返回 `unavailable`，不抛。

## P2 · 生命周期、恢复、超时

- [ ] poison 检测（`POLL_CLOSED` 早于终态）→ destroy → `engine_create` → `mako_resume`，只重试 1 次。
- [ ] 取消：`mako_cancel` 后继续轮询到终态，UI 状态正确。
- [ ] 无事件长尾提示（不改 core 超时，不双层超时）。
- [ ] 事件洪峰：单次上限 64 条 + 让出，测主线程单帧开销。

**验收**：故障注入 6 条（删库、删 key、create 失败、中途 CLOSED、洪峰、慢调用）各一条测试；任一条都不得让应用不可用。

## P3 · 打包

- [ ] dylib 进包（asar 外置），按平台解析路径；懒加载。
- [ ] 缺库/架构不匹配 → `unavailable` 降级，无异常栈。
- [ ] 一台机器上验"装完即可用"（.app / 免安装目录）。

**验收**：删掉包内 dylib 后应用照常启动，本地功能 100%；放回 dylib 后 AI 可用。

## P4 · UI 接通（**等桌面 UI 技术栈拍板**）

- [ ] AI 面板状态机：`unavailable / idle / running / error`，只读端口数据，不直连适配器。
- [ ] 停止按钮走 `cancel`；错误展示走 i18n key（不写死文案）。
- [ ] **暂停条件**：UI 栈未定 → 只做状态机与端口，不写具体组件。

**验收**：无 dylib 启动，AI 入口标注不可用且不误报；有 dylib 时可提交并看到事件流。

## P5 · 上游冻结跟进（不主动改上游）

- [ ] 向上游提出两项请求：`mako_abi_version()`（或等价版本查询）、`EventEnvelope` 未知事件/未知字段的兼容承诺。
- [ ] 拿到版本函数后，用显式版本断言替换符号探测。
- [ ] iot 出口出现后（cdylib+C 头 或 宿主进程 bin），按 design §4 接 `send/recv`；此前只维护 `Unavailable`。
- [ ] cloud 不排期。

## 每项收口门禁

1. `npm test` 全绿（当前 169，只增不减）；
2. `npx tsc -p src/core/tsconfig.json --noEmit` 通过；
3. `npm run build` 通过；
4. `npm run e2e` 12/12（沙箱内会 `EPERM`，沙箱外跑）；
5. 无巨型文件、无重复抽象、不改 `.cavo` 格式、不动 `window.__cavoTest`。

## 停报点（遇到先停，不要自行决定）

- 需要新增运行时依赖（含 FFI 绑定、i18n 之外的库）；
- 需要改动 core 的几何/CAM/命令/渲染接口；
- 需要改 `.cavo` 格式或工程目录结构；
- 需要动 mako/iot/cloud 任一仓；
- 需要确定桌面 UI 技术栈相关实现；
- 上游出现破坏性变更（签名改动、事件 schema 变更）。
