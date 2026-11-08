# V9 · 核平台无关化 + 真 2.5D — Tasks

> 依据 requirements.md + design.md。供 code agent 执行。
> 排序：先解耦（行为等价、低风险），再真 2.5D（新功能、依赖解耦后的 decodeImage）。整份一个事务，审过整份执行。
> **前置：design 经总架构审核通过后才开工。**

## 阶段 A：平台 service 接口 + 核独立边界（先立骨架）

- [x] A1 新增 `src/core/platform.ts`：定义 `CorePlatform` / `RasterImage` / `SvgNode`（见 design 1.2）+ `setCorePlatform`/`corePlatform` 注入入口。纯接口，零 DOM 类型。
- [x] A2 新增 `src/core/package.json`（依赖子集 clipper2-wasm/fflate/opentype.js，不含 pixi/react/electron）+ `src/core/tsconfig.json`（`lib:["ES2022"]`，无 DOM）。此刻先建、暂不要求通过（通过是阶段 B 的收口判据）。
- [x] A3 `geometryOps.ts` 去 Vite 耦合：`initGeometryOps(wasmBinary?)` 接收二进制，移除 `?inline` import；`*.wasm?inline` 的 `declare module` 移出核 tsconfig 范围。

**阶段产出**：核有了平台门面和独立编译配置（此时核还编不过——DOM 用法还在 4 文件里，下阶段清）。

## 阶段 B：四文件改依赖注入（行为等价，清掉全局 DOM）

- [x] B1 `loaders/svg.ts`：`walkSvg` 参数 `Element`→`SvgNode`，解析入口改 `corePlatform().parseSvg`；路径数学/矩阵不动。
- [x] B2 `loaders/bitmap.ts`：描摹→`traceBitmap`、解码→`decodeImage`、`removeLightPaths`→`parseSvg`+`SvgNode` 遍历+`serializeSvg`；imagetracerjs 回退逻辑移到平台实现。纯函数不动。
- [x] B3 `loaders/text.ts`：`fontPaths/readFile`→`corePlatform()`；opentype/字形→几何不动。
- [x] B4 `project.ts`：`downloadBytes`→`corePlatform().download`；fflate 存读不动。
- [x] B5 收口校验：`tsc -p src/core/tsconfig.json --noEmit` 通过（无 DOM lib 下核编译干净）——R4/验收2 的门禁。

**阶段产出**：核不再摸任何全局 DOM，独立 tsc 通过。

## 阶段 C：UI/测试侧注入实现（恢复功能等价）

- [x] C1 新增 `src/renderer/src/platform/RendererPlatform.ts`：实现 `CorePlatform`（DOMParser→SvgNode、decodeImage=原 imageDataFromBytes、traceBitmap=原 traceToSvg 含 vtracer+imagetracerjs 回退、readFile/fontPaths/download 包 cavoNative+anchor）。
- [x] C2 启动注入：`main.tsx`/`App` 在任何导入/CAM 前 `setCorePlatform(new RendererPlatform())`。
- [x] C3 测试注入：vitest setup（jsdom）注入一个测试实现，令现有 loaders/text/bitmap/project 单测不改断言即通过。
- [x] C4 geometryOps wasm：UI 侧/测试侧按各自打包器加载 clipper2 wasm 二进制并传入 `initGeometryOps`。

**阶段产出**：导入/描摹/文字/存读/下载功能与改造前等价，现有单测+e2e 全绿。

## 阶段 D：依赖方向防回退

- [x] D1 加可执行校验（script 或 test）：grep `src/core`（排除 `*.test.ts`）命中 `window.|document.|DOMParser|XMLSerializer|createImageBitmap|new Blob|URL.createObjectURL` 或 import `pixi|electron|react|../render|../renderer|../shell` → 失败。挂进 `npm test`。

## 阶段 E：真 2.5D — 数据与算法核（纯函数先行）

- [x] E1 `SceneObject` 加可选 `sourceAssetId`；位图导入时回填（供 CAM 取栅格）。向后兼容。
- [x] E2 新增 `src/core/raster.ts`：`RasterSource`/`RasterMap`/`grayToPower`（纯函数，见 design 2.3）+ 扫描段合并 `rasterScan(source, map, lineInterval, scanMode) → RasterRow[]`（见 design 2.4）。
- [x] E3 `src/core/raster.test.ts`：黑→白渐变图 → 段功率随 x 单调递减、白端跳过、段合并正确（验收 5）。

## 阶段 F：真 2.5D — CAM 集成 + G-code

- [x] F1 `LaserMode` 加 `raster`；`LaserPass` 加可选 `rasterRows`；`CamUnit` 加可选 `raster`。现有模式结构不动。
- [x] F2 `extractCamUnits`：位图对象经 `decodeImage`+灰度解码填 `raster`（走 platform，非位图不填）。
- [x] F3 `buildPass`：`mode==='raster'` 分支调 `rasterScan` 产 `rasterRows`；其余模式分支不动。
- [x] F4 `laserJobToGcode`：`rasterRows` 存在走栅格分支（段级变 `S`）；矢量分支不变。
- [x] F5 G-code 样例测试 + 落 `sample-raster.gcode`：一行内 S 随 X 变化（验收 6）。现有 CAM 单测不退化（验收 7）。

## 阶段 G：UI 最小接通 + 收口

- [x] G1 LaserPanel mode 下拉加 `raster` + i18n；暴露 `lineInterval`（其余映射参数给默认）。选中位图→raster→预览/导出走同一 `extractCamUnitsWithRaster → runCam` 链路跑通（验收 9 的 UI 面）；Pixi 预览绘制 `rasterRows`。
- [x] G2 全量收口：`build`（含 tsc）+ `vitest` 全绿；`e2e` 不退化；核独立 tsc 通过；grep 校验零命中。产出自查报告（改了哪些文件、各验收项证据、样例 G-code）。

**阶段产出**：给一张灰度图能产出逐像素功率调制的 G-code；核平台无关可独立编译。汇报总架构自查。

---

## 执行纪律（准则落地）

- 奥卡姆：只做上述任务，不顺手重构无关代码；diff 自证只动 `src/core` + 必要 UI 注入点 + 新增边界文件。
- 行为等价：阶段 B 不改任何算法，只换取能力的来源；任一现有断言需改即停等上报。
- 上报点（遇到即停）：解耦超出 4 文件、真 2.5D 需引新依赖、scene 扩字段需单独批、与架构决策有疑问 → 回报总架构。
