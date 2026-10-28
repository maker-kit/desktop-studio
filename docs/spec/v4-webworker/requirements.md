# V4 · 计算下沉 Web Worker — Requirements

> 范围：把 renderer 主线程（UI 线程）上的重计算下沉到 **Web Worker**，避免重操作卡画布/卡 UI。
> 依据：现状核实——clipper2-wasm（布尔/偏移）、cam.ts（路径生成/hatch/排序）、imagetracerjs（描摹）全在 renderer 主线程跑。
> 口径：**行为等价 + 不卡 UI**。下沉后结果与现在一致，只是算在 Worker、不阻塞主线程。不改算法本身、不改 SceneState/Command 语义。
> 定位：排在 React 迁移（v2）、功能追平四件（v3）之后。**前置依赖 v2 React 迁移已落地**（UI 调用点在 React 组件/hook 里）。

## 0. 为什么做（本质）
重计算全在 UI 线程 → 布尔/偏移/描摹/大图 CAM 预览时画布卡顿。Worker 把计算搬到 renderer 内的独立线程，主线程只负责发任务/收结果，UI 不再被算力阻塞。我们的重计算都是**纯 JS/WASM**（clipper 是 wasm、cam/imagetracer 是 JS），Worker 几乎零算法改动即可承载；几何数据是 Point 数组/ArrayBuffer，可用 Transferable 零拷贝传输。

## 1. 下沉范围（按"是否卡在 Command 同步路径"分两档）

### A 档：天然适合下沉（优先，低风险）
不在 Command 的同步 `apply` 路径上，本就是"预览/导入"时异步算：
- **CAM 生成** `generateLaserJob`（cam.ts）：预览/导出 G-code 时算，纯 JS 读 SceneState。
- **位图描摹** `parseBitmap`（loaders/bitmap.ts）：导入时算（导入链路已是 async），imagetracerjs。

### B 档：需调整调用时序（本期做，中等风险）
布尔/偏移是同步函数，但被 `BooleanCommand`/`OffsetCommand` 在**同步 `apply`** 里调用——而 Worker 通信是异步的，不能让同步 apply 等 Worker。
- **布尔** `booleanGeometry`、**偏移** `offsetGeometry`（geometryOps.ts，依赖 clipper2-wasm）。
- 下沉办法：把"算几何"与"改 SceneState"拆开——UI 层先 `await` Worker 算出结果 Geometry，再走一个**同步**的 ReplaceGeometry/Boolean Command 落库。Command.apply 不变（仍同步），只是入参已是算好的几何。

## 2. 功能需求

### R1 Worker 基建
- 建一个计算 Worker（Vite worker 导入），内含一套 **async 任务接口**：`runTask(type, payload) → Promise<result>`，type 覆盖 cam/trace/boolean/offset。
- Worker 内各自按需初始化：clipper2-wasm 在 Worker 里独立 `initGeometryOps`（wasm 不跨线程共享）。
- 主线程侧一个瘦客户端（`workerClient`）：发任务、配对回执（id 关联请求/响应）、返回 Promise。

### R2 数据传输
- 几何（Point[]）与位图（ArrayBuffer/ImageData）走 postMessage；**大块二进制用 Transferable 零拷贝**（如位图 bytes、结果路径的 typed array，视实现）。
- 不传不可序列化对象（函数/Map 里的类实例）；传纯数据，Worker 内重建。

### R3 A 档下沉（CAM + 描摹）
- CAM：预览/导出前，把 SceneState 需要的数据传入 Worker 算 `LaserJob`，主线程拿结果渲染/导出。保持输出与现在逐字节等价（同参数同输入→同 G-code）。
- 描摹：`parseBitmap` 的 imagetracer 部分移入 Worker；导入链路 await Worker 结果再入场景。

### R4 B 档下沉（布尔/偏移）
- `booleanGeometry`/`offsetGeometry` 计算移入 Worker。
- 调用方（React 层的布尔/偏移动作）改为：await Worker 结果 → 用结果几何走 `ReplaceGeometryCommand`/`BooleanCommand` 落库（可撤销，Command 语义不变）。
- **保留同步降级**：若 Worker 不可用（测试环境/异常），可回退到主线程同步算（现有函数不删，作 fallback），保证不崩。

### R5 UI 反馈（最小）
- 长任务（如大图描摹、复杂布尔）期间给一个"计算中"态（禁用相关按钮/转圈），结束恢复。不做进度条（算法不分块，无法精确进度）。

### R6 不回归
- 布尔/偏移/描摹/CAM 导出结果与下沉前一致（同输入同输出）。
- 现有 Vitest 单测继续全绿；9 个 E2E 全绿（导出 G-code、导入 SVG 等用例覆盖到的链路）。
- 撤销/重做对布尔/偏移仍有效（Command 语义不变）。

## 3. 验收（全满足）
1. 存在计算 Worker + async 任务接口 + 主线程瘦客户端；clipper 在 Worker 内独立初始化。
2. CAM 生成、位图描摹在 Worker 跑，主线程不被阻塞；输出与下沉前等价。
3. 布尔/偏移在 Worker 算，结果经 Command 落库，可撤销；Worker 不可用时回退主线程同步算不崩。
4. 长任务期间 UI 有"计算中"反馈。
5. Vitest 全绿 + 9 E2E 全绿；布尔/偏移/描摹/CAM 输出不回归。
6. `npm run build` 过。

## 4. 砍掉 / 推后
- 不做 utility process / 本地后端（那是"需要原生模块或本地/云共用后端"时才升级的下一档，本期不碰）。
- 不做原生 C++ 内核接入（2D/2.5D 用 wasm 够，真 3D CAD 是另话）。
- 不做任务进度条、任务取消/优先级队列（最小可用先不堆）。
- 不改算法逻辑、不改 SceneState/Command 语义、不改画布渲染。
