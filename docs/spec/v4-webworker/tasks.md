# V4 · 计算下沉 Web Worker — Tasks

> 依据 requirements.md + design.md。不改算法、只换"在哪跑"。整包一个事务。
> 前置：v2 React 迁移已落地（调用点在 React 层）。

## 阶段 1：Worker 基建（R1/R2）
- [ ] 1.1 `src/worker/protocol.ts`：WorkerTask（cam/trace/boolean/offset）+ Request/Response 类型（纯数据）。
- [ ] 1.2 `src/worker/computeWorker.ts`：Worker 入口 + onmessage dispatch；clipper2-wasm 在 Worker 内懒加载 `ensureGeom()`。
- [ ] 1.3 `src/worker/workerClient.ts`：自增 id + Map 配对、`run(task):Promise`；创建失败标记 degraded。

## 阶段 2：core 薄数据入口（不改算法）
- [ ] 2.1 `cam.ts`：加 `generateLaserJobFromData(SceneDataForCam)`；抽"生成 job 所需最小数据集"的 extractor（主线程用）。
- [ ] 2.2 `geometryOps.ts`：加 `booleanFromData(objGeomData[], op)` 纯数据入口（内部复用现算法）。offset 已是纯数据可直接用。
- [ ] 2.3 `loaders/bitmap.ts`：把 imagetracer 部分抽成 `traceBitmap({bytes,mime,name})` 可在 Worker 跑；主线程 parseBitmap 保留为 fallback。

## 阶段 3：A 档下沉（CAM + 描摹，低风险）
- [ ] 3.1 预览/导出 G-code：改为 `await workerClient.run({type:'cam'})` 拿 LaserJob 再渲染/导出。
- [ ] 3.2 导入位图：`await workerClient.run({type:'trace'})` 拿 fragment 数据 → 重建 → ImportCommand。
- [ ] 3.3 等价性校验：同输入 Worker 输出 == 旧主线程输出（gcode 逐字节 / fragment 几何）。

## 阶段 4：B 档下沉（布尔/偏移，异步算+同步落库）
- [ ] 4.1 布尔动作：抽 objGeom 纯数据 → await Worker → 结果几何走"传入已算几何"的 Boolean 落库命令（apply 仍同步、可撤销）。
- [ ] 4.2 偏移动作：await Worker → 结果走 ReplaceGeometryCommand 落库。
- [ ] 4.3 撤销/重做对布尔/偏移仍正确（Command 语义不变）。

## 阶段 5：Fallback + UI 反馈（R4/R5）
- [ ] 5.1 workerClient degraded 时回退主线程同步算（现有函数不删），不崩。
- [ ] 5.2 顶层 busy 态：长任务 disabled+转圈，结束/出错恢复；无进度条。

## 阶段 6：收口（R6）
- [ ] 6.1 `workerClient.spec`：id 配对、degraded fallback、错误 reject。
- [ ] 6.2 等价性单测：布尔/偏移/CAM 各一条 Worker==本地。
- [ ] 6.3 `npm test` 全绿（单测默认走 fallback，不受 worker 影响）。
- [ ] 6.4 `npm run e2e` 9/9（导出 G-code、导入 SVG 链路不回归）。
- [ ] 6.5 `npm run build` 过。

**产出**：计算 Worker + async 任务接口 + 瘦客户端；CAM/描摹/布尔/偏移在 Worker 跑、主线程不阻塞、输出等价、可撤销；Worker 不可用回退主线程；长任务有 busy 反馈；单测/E2E 全绿、build 过（验收 1–6）。

## 不在本 spec
utility process / 本地后端 / 原生 C++ 内核；进度条 / 任务取消 / 优先级队列；改算法 / 改 SceneState·Command 语义 / 改画布渲染。
