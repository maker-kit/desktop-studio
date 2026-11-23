# Electron 实现交接

开发交接状态：已停止写入，可接手。

2026-11-23：当前是一批原生桥和服务、渲染模块草稿，**不是可启动应用，也未达到 Qt 功能进度**。`main/app.cjs`、preload、utility process、RPC router、HTML/CSS 和 renderer 应用入口尚未实现；`npm start` 当前不能启动。交回现有 `maker-desktop-electron-gpt` 会话（`01a2068e-4dca-7ee2-82b2-8627c8b9cd8b`）继续，原执行方及两个内部子 agent 已停止写入。

## 范围与依赖

同一 Desktop Git 仓内只写 `electron/`；Qt 正式入口是 `../qt/`，共享设计和例子使用 `../docs/`、`../example/`，不复制第二份。遵循共享设计输入包与视觉准则。

固定开发依赖 Electron **37.10.3**（MIT，本机既有版本）；尚未安装依赖或生成 lockfile。此前提到的 45.1.0 未核实，不作为选型。当前渲染模块使用原生 ESM、Canvas2D、WebGL2，没有新增渲染依赖。Node >=22；实际原生构建与测试用本机 Node 24。原生构建脚本支持 macOS/Linux 工具链，运行时默认路径目前仅配置本机 macOS，其他平台尚未接线。Electron 内实际载入与打包未验证。

## 已落文件及验证

- `native/`：Node-API v8 薄桥，动态加载 Maker SDK、Mako Core、IoT App 正式 C ABI，句柄归属同一线程。Maker 工程/事务/任务/reader，Core 会话/执行/事件/工具/取消，IoT 基本通信调用已映射。底层 Core/IoT 调用尚未做真实服务集成。
- `services/native-runtime.mjs`：动态库路径和调用包装。
- `services/workspace/`：任务取消与终态排空、板面 frame/精确旧 frame 识别、工程上下文、历史、文字与图片服务草稿。**缺 WorkspaceService 总编排；这些服务尚未整体验证。**
- `services/agent/`：模型目录与能力/窗口配置、manifest、Core run 轮询、冻结范围、连续会话、Stop 草稿。3 项替身测试通过，未真实 Core 联调。
- `renderer/`：7 个模块覆盖 CAVOMSH1/点资产解析、层级矩阵、2D 绘制和拖动、WebGL2 mesh/板面投影、13 主题、紧凑 Chat/Stop/错误记录及 Apply/拒绝卡片。没有应用壳和属性面板，未浏览器/GPU 验证。
- `services/device/` **不存在**；账户、设备、OSS 和权威作业链尚未实现。

以下命令从本目录执行，最后一次均通过：

```sh
node scripts/build-native.mjs
node scripts/check.mjs
node --test tests/*.test.mjs
```

原生构建读取三个正式头文件及当前 release 动态库；可通过 `CAVO_NODE_INCLUDE` 指定 Node headers。测试动态库可分别通过 `CAVO_MAKER_SDK_LIBRARY` / `CAVO_MAKO_CORE_LIBRARY` / `CAVO_IOT_APP_LIBRARY` 指定。`NativeRuntime` 构造器也支持显式路径。测试共 9 项（含子测试）：真实 Maker capabilities、独立候选生成且 source 不变、过期 revision 拒绝、SDK undo/redo、保存重开；另 3 项 Agent 替身验证窗口/能力、异常取消排空、Stop 保留已确认 revision。真实测试只写系统临时工程并清理，没有模型请求或设备作业。几何模块另做过解码/坏索引/CSV/矩阵/层级循环断言；不是完整渲染验收。

## 待接接口

主进程/preload 计划公开最小接口，尚未实现：

```js
window.cavo.request(method, params = {}) // Promise<result>
window.cavo.onEvent(callback)            // unsubscribe
// event: { type, payload }
```

`app.bootstrap` 返回 `{workspace,settings,examples,recent,capabilities}`。`workspace` 事件传完整快照：

```js
{ id, epoch, root, title, revision, dirty, scene,
  selection: { objectId, nodeId, surfaceBindingId },
  view: { mode, explosion, assemblyStep }, proposal, cam }
```

`scene` 必须解包正式 SceneResult 的 `.scene`。`studio.startFromPrompt({text})` 应立即进入工作区并沿同一 Chat 执行；首页不循环对话。`asset.read({hash,proposalId?})` 必须支持候选自己的资产命名空间。拖动/手绘等请求携带 `expectedRevision` 并由宿主做 CAS。

Agent 已实现的构造接口为 `new AgentService({native,workspace,storageRoot,emit,settings,fetchImpl?})`，提供 `configure/models/send/stop/newConversation/shutdown`。依赖 WorkspaceService：

```js
snapshot()
executeTool(name, args, scope, signal) // 写成功返回 confirmedRevision
prepareArtifact(signal) // 待实现
setWorkflowLock(boolean) // 待实现
```

`executeTool` 必须检查冻结的 id/epoch/revision/selection/view 和取消租约；只凭该调用的 `confirmedRevision` 更新本轮 revision，不能读取当前 snapshot 冒领其他写入。Agent 发送 `emit({type:'agent',payload})`。

原生调用为 `native.invoke(domain,method,handle,request,data,extra)`。Core submit/continue 使用 4-byte zero image payload，goal 放 extra；load 的 TaskMemo 放 extra；complete 的 request_id 放 extra；conversation 的 afterCursor 放 extra。IoT send 的 extra 是 `${logicalHandle}\n${method}`，recv/close 的 extra 是 logicalHandle。

## 必须继续处理的缺口

1. 主入口、安全 IPC、sandbox/contextIsolation、utility process 隔离和退出排空全部接线。当前原生 Runtime 强引用防普通 GC 提前卸载；有未终态任务时保留库映射。尚缺可靠的进程关闭协议，不可把这一保底当生产资源管理完成。
2. WorkspaceService、独立候选生命周期、Apply/拒绝、文件/归档、手工编辑/选择、四场景、CAM 和 Agent 工具路由未完成。`history.mjs` 全量对象恢复、checkpoint redo、语义版本检查及点设置删除边界未实测；不能据草稿声明正式撤销完成。Artwork 的 trace 请求/结果与失败回滚需对照 SDK 联调。
3. Core manifest、submit/continue、export/load、异常和重启恢复需真实 localhost 验证；Stop 初始化竞态、释放失败句柄留存、中断恢复轮询异常还要补齐。
4. renderer readonly 候选的 2D pan 被 down 早退挡住；板面异步资源需更细 generation guard；模型设置持久化、历史恢复、玻璃材质、完整属性面板和实际 GPU 验证尚缺。
5. Device/account/OSS、冻结 plan/sourceRevision/hash/device/runtime/job、权威 download/loaded/homed/加工事件，以及唯一显式启动确认均未实现。整盒 sheet-layout 是既有设备切割链；板面文字雕刻仅软件预览。ACK 不能当运行成功，不复制原型时钟或隐式重发有副作用操作。
6. Qt 对齐以 `../qt/` 实际能力和共享差异表为准，不以模块文件数或测试数当完成。尚无用户体验验收、签名、打包或多平台构建。

板面必须沿已纠偏的 Qt y-down 正式 binding：front world U=+X/V=-Z、lid U=+X/V=-Y，外法线独立保留；不额外镜像纹理。旧 frame 只精确匹配迁移，不改自定义绑定，不自动保存。`surfaces.mjs` 尚需正式回归。

正式可分发字体尚未复制进本实现，可复用 Maker SDK 已批准 NotoSansCJKsc-Regular.otf（SHA256 `2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b`）及 NOTO-OFL-1.1.txt（SHA256 `6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2`）。来源为 Maker SDK `target/mobile/ios-simulator-arm64/assets/` 与 `licenses/`；接手时核路径及 hash，不使用未授权字体。
