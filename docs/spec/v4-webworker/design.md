# V4 · 计算下沉 Web Worker — Design

> 依据 requirements.md。本质：**不改算法，只换"在哪跑"**。主线程发任务、Worker 算、Promise 收结果。
> 核心难点只有一个：布尔/偏移卡在"Command.apply 同步"上——拆成"异步算几何 + 同步落库"解决。

## 0. 架构图
```
renderer 主线程(UI)                         计算 Worker(renderer 内线程)
  workerClient.run(type,payload) ──post──▶   onmessage → runTask
        │  Promise<result>         ◀──post──   initGeometryOps(本线程)/cam/trace
        ▼                                      各 handler 纯数据进出
  用结果：渲染预览 / 入场景 / 走 Command
```
- Worker 内是现有 core 纯函数的"搬运"，不改逻辑。
- 主线程不再直接 import 这些重函数做实时计算（保留为 fallback，见 §4）。

## 1. Worker 契约（R1/R2）
```ts
// 任务类型与载荷（纯数据，可结构化克隆/Transferable）
type WorkerTask =
  | { type: 'cam';     payload: SceneDataForCam }              // → LaserJob
  | { type: 'trace';   payload: { bytes: ArrayBuffer; mime: string; name: string } } // → SceneFragment 数据
  | { type: 'boolean'; payload: { objects: ObjGeomData[]; op: BooleanOp } }           // → Geometry2D
  | { type: 'offset';  payload: { geometry: Geometry2D; delta: number } };            // → Geometry2D

interface WorkerRequest  { id: number; task: WorkerTask; }
interface WorkerResponse { id: number; ok: true; result: unknown } | { id: number; ok: false; error: string };
```
- **主线程瘦客户端** `workerClient`：维护自增 id + `Map<id, {resolve,reject}>`，`run(task): Promise<result>`，onmessage 按 id 配对回执后 resolve/reject。
- **Transferable**：`trace` 的 `bytes`（ArrayBuffer）用第二参 transfer 零拷贝；几何 Point[] 量级小，普通结构化克隆即可（避免过度优化）。
- **序列化边界**：只传纯数据。SceneState 里的 `Map`、类实例不直接传——`cam` 传一份抽好的 `SceneDataForCam`（objects 的 geometry+transform+laser+layer 可见性，足够生成 job 的最小集）；布尔/偏移传对象的世界几何数据。

## 2. Worker 内部（R3/R4）
```ts
// worker.ts
import { generateLaserJobFromData } from '../core/cam';      // 接受纯数据版
import { booleanFromData, offsetGeometry, initGeometryOps } from '../core/geometryOps';
import { traceBitmap } from '../core/loaders/bitmap';

let geomReady: Promise<void> | null = null;
const ensureGeom = () => (geomReady ??= initGeometryOps());

self.onmessage = async (e: MessageEvent<WorkerRequest>) => {
  const { id, task } = e.data;
  try {
    let result: unknown;
    switch (task.type) {
      case 'cam':     result = generateLaserJobFromData(task.payload); break;
      case 'trace':   result = await traceBitmap(task.payload); break;
      case 'boolean': await ensureGeom(); result = booleanFromData(task.payload.objects, task.payload.op); break;
      case 'offset':  await ensureGeom(); result = offsetGeometry(task.payload.geometry, task.payload.delta); break;
    }
    self.postMessage({ id, ok: true, result });
  } catch (err) {
    self.postMessage({ id, ok: false, error: String(err) });
  }
};
```
- clipper2-wasm 在 Worker 里**独立初始化**（wasm 实例不跨线程）；首个 boolean/offset 任务触发 `ensureGeom()` 懒加载，之后复用。
- 需要把现有 `booleanGeometry(objects: SceneObject[])` 等**按数据边界**拆出纯数据入口（如 `booleanFromData(objGeomData[])`），避免传整个 SceneObject 类。CAM 同理提供 `generateLaserJobFromData`。**这是薄封装，不改内部算法。**

## 3. 调用方改造（R4 核心：异步算 + 同步落库）
现状（同步，卡 UI）：
```
BooleanCommand(ids, op) 内部 apply() → booleanGeometry(objects) 同步算 → set 结果对象
```
改造后（React 动作层）：
```ts
async function doBoolean(ids: string[], op: BooleanOp) {
  setBusy(true);                                   // R5 计算中
  const data = extractObjGeom(store.scene, ids);   // 主线程抽纯数据
  const geometry = await workerClient.run({ type:'boolean', payload:{ objects:data, op } });
  store.execute(new BooleanResultCommand(ids, geometry, op));  // 同步落库、可撤销
  setBusy(false);
}
```
- 新增一个"结果落库"命令变体（或给现有 `BooleanCommand` 增加"传入已算好几何"的构造路径）：**Command.apply 仍同步**，只是不再在 apply 里算几何，而是直接写入传入的结果。撤销/重做语义完全不变（仍是整树快照回滚）。
- 偏移同理：await worker → `ReplaceGeometryCommand`（已有）落库。**注意**：v3 现有的 `OffsetCommand` 内部是主线程同步调 `offsetGeometry`——下沉后这条路作废，偏移动作改走"Worker 算 + ReplaceGeometryCommand 落库"，`OffsetCommand` 仅作 fallback 保留（Worker 不可用时用）。布尔的 `BooleanCommand` 同理：新增"传入已算几何"的落库路径，原内部算几何路径降级为 fallback。
- CAM：预览/导出前 `await workerClient.run({type:'cam',...})` 拿 LaserJob，再渲染/导出。
- 描摹：导入链路本就 async，`await workerClient.run({type:'trace',...})` 拿 fragment 数据 → 重建 SceneFragment → ImportCommand。

## 4. Fallback（R4，稳健）
- `workerClient.run` 若 Worker 创建失败/环境不支持（如单测 jsdom、无 worker），**回退主线程同步调现有函数**（`booleanGeometry`/`offsetGeometry`/`generateLaserJob`/`parseBitmap` 原样保留，不删）。
- 判定：try 创建 Worker，失败则 client 标记 `degraded=true`，run 直接本地算并 resolve。保证测试与异常环境不崩。

## 5. UI 反馈（R5）
- 一个顶层 `busy` 态（React state）：长任务开始 setBusy(true)、结束/出错 setBusy(false)。相关按钮 disabled + 轻量转圈。不做进度条。

## 6. 代码组织（防巨型）
- `src/worker/computeWorker.ts`（Worker 入口 + dispatch）、`src/worker/workerClient.ts`（主线程客户端）、`src/worker/protocol.ts`（WorkerTask/Request/Response 类型）。
- core 侧增薄数据入口（`*FromData`），不改算法；按职责分文件，不堆巨型。

## 7. 测试策略
- `workerClient.spec`：id 配对、degraded fallback 走本地算、错误回执 reject。
- 等价性：同输入下 Worker 结果 == 主线程旧函数结果（布尔/偏移/CAM 各一条）。
- 单测环境默认走 fallback（jsdom 无 worker），保证既有 core 单测不受影响。

## 8. 边界（不碰）
- 不改算法、不改 SceneState/Command 撤销语义、不改画布渲染。
- 不做 utility process/本地后端/原生内核；不做进度条/任务取消/优先级队列。
- Worker 只承载计算；文件 IO、原生能力仍在主/preload，不塞进计算 Worker。
