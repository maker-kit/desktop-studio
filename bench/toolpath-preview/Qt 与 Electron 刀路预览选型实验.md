# Qt 与 Electron 刀路预览选型实验

## 结论

**桌面主线选 Electron。** 桌面和浏览器能共用画布、刀路和助手界面，省去两套开发和维护。离屏测试按 60 次/秒更新，每次跨 10 层时，Electron WebGPU 和 Qt 都有 14/900 帧超期。首次加载多等约 0.2 秒，代价可接受。

每次跳 100 层（整件 400 层）是连续快拖的压力测试。实际使用频率未知。在 60 次/秒档，Electron 约 49%～60% 的帧超期，Qt 约 2%。降到 30 次/秒，Electron 仍有 3%～5% 超期，内存约为 Qt 的 4 倍。大件快拖、图形回退和内存仍需在 Windows 8 GB 生产窗口验收。

## 对比结果

在 M1 / 16 GiB 上离屏测同一份 506 万线段、400 层的测试文件。程序模拟来回拖动层滑块，画面只显示最近 40 层，缓冲区最多保留约 30% 的线段。快拖档每次跨 100 层，相当于一下跳过整件的四分之一。

| 指标 | 看什么 | Qt（Metal） | Electron（WebGPU） | Electron（WebGL2 回退） | 怎么看 |
|---|---|---:|---:|---:|---|
| 单帧快拖耗时（p95） | 一次跳过 100 层，要等多久画完 | 8.3 ms | 44.9 → 23.8 ms | 37.5 → 20.9 ms | 复用缓冲后，Electron 耗时约降 45%，Qt 仍更快 |
| 60 次/秒拖动，每次跨 10 层 | 晚于下一次更新才完成的帧数 | 14 / 900 | 14 / 900 | 44 / 900 | WebGPU 和 Qt 超期数相同，WebGL2 回退更容易落后 |
| 60 次/秒快拖，晚完成的帧 | 每 16.7 ms 更新一次，能否跟上 | 17 / 900 | 437 / 900 | 544 / 900 | 这档负载下，Electron 两个后端都频繁落后 |
| 30 次/秒快拖，晚完成的帧 | 放慢到每 33.3 ms 更新一次，还会落后多少 | 0 / 900 | 44 / 900 | 31 / 900 | Electron 明显好转，仍有约 3%～5% 的帧落后 |
| 输入响应（p95，30 次/秒档末尾探测） | 从发出测试输入到 GPU 完成要多久 | 11.2 ms | 37.4 ms | 45.6 ms | 本次都低于 50 ms，WebGL2 的余量最小 |
| 进程内存峰值（30 次/秒） | 连续快拖占用多少内存 | 187 MiB | 673 MiB | 731 MiB | Electron 约占 Qt 的 4 倍，8 GB 机器要实测 |
| 首帧耗时（p95） | 文件就绪后，多久能画完第一帧 | 185 ms | 376 ms | 321 ms | Electron 多等约 0.14～0.19 秒，三者都低于 0.4 秒 |

60 次/秒每隔约 16.7 ms 请求一个新画面。GPU 没赶上下次更新就记一帧超期。这里统计的是离屏 GPU 完成时间，实际屏幕帧率待测。p95 表示约 95% 的样本在这个时间内完成。

**手动体验。** 在同一台 M1 上，用 Electron WebGPU 的可见窗口拖动同一份 506 万线段样本，用户反馈“体感还不错，挺流畅的”。拖得比渲染快时，窗口会略过尚未绘制的中间位置，优先追到滑块的最新位置。

<details>
<summary>数据口径与复现方式</summary>

### 怎么测

- 环境为 Apple M1（8 核 GPU）、16 GiB、macOS 26.5.1。Qt 6.12.0 使用 QRhi / Metal，Electron 37.10.3 使用 three 0.187.0，分别跑 WebGPU 和 ANGLE Metal 上的 WebGL2。两边都用 1600 × 1000 离屏画面。
- Desktop 基线为 `aa4a738`，加上本地实验优化。两端输入是同一份合成刀路，共 5,055,182 段、400 层，资产 SHA-256 为 `ef7354c59b462b350fbad969ff7a4c4b3233614311bb5461fbb6a809224e59b4`。默认每块最多 65,536 段，常驻上限为 1,516,554 段。
- 单帧测试等 GPU 完成才发下一帧，每档共 1,800 帧。表里 Electron 优化值为 GPU 缓冲池加 CPU 槽复用。固定节拍测试对 Electron 再加方向预取，每行一次独立启动，共 900 帧。GPU 在下一次计划更新开始后才完成，就记一帧超期。
- 每次拖动测完后另注入 60 次事件，测量输入响应。Electron 从主进程发事件并等 GPU 完成回执，Qt 在同进程发事件并等 GPU 完成。可见窗口的实际显示延迟待测。首帧是进程内首次加载的 5 次样本，从模拟切片文件就绪计时，沿用系统文件缓存。
- 内存是 macOS 同一采样时刻整棵进程树的内存负担峰值，常规采样间隔约 400 ms。33.3 ms 档 WebGPU 预取曾有一次 180 秒超时，同配置复跑成功，失败记录已保留。历史运行出现过系统换页，来源未定。Windows 8 GB、生产窗口和软件回退仍待验证。

### 哪些优化有效

GPU 缓冲池贡献最大。100 层快拖时，两种 Electron 后端每轮约 8,800 到 11,000 次缓冲创建调用降到 0，几何写入仍约 1.55 GB/轮。CPU 槽复用再省去换块时的临时大数组和一次复制。预取在固定节拍下减少超期，也带来更多换入和内存开销。大块设置有一档把常驻上限抬到 62.2%，该档单列在明细中。

全常驻时展示从第 0 层到当前层，预算档只展示最近 40 层，两档的可见几何量有差别。全常驻、每帧跨 10 层的 506 万段样本，Qt / WebGPU / WebGL2 的 p95 分别为 35.6 / 42.4 / 41.1 ms，都超过 33.3 ms。全常驻拖动的采样内存峰值分别为 432–433 / 1,103–1,165 / 1,335–1,337 MiB。

### 原始结果与复跑

原始 JSON 留在本机的 `results/` 和 `results/review-20261201/`。仓库随附由两组 JSON 生成的汇总，其中保留了超时排除项及同配置复跑结果。[查看实验明细](evidence/2026-12-01.md)

在实验目录从原始 JSON 生成明细。

```sh
node summarize.mjs --results results --results results/review-20261201 \
  --out results/review-20261201/summary.md
```

从当前实验目录复制到新目录，使用已安装的 Electron、three 和本机 Qt。macOS 进程采样依赖 `ps` 与 `footprint`。单项补跑用新的 `--tag` 保留原始结果。

```sh
bench_copy=$(mktemp -d /private/tmp/xt-toolpath-repro.XXXXXX)
mkdir -p "$bench_copy/bench/toolpath-preview" "$bench_copy/electron/renderer"
rsync -a --exclude=/results --exclude=/qt/build --exclude=/producer/target \
  --exclude=/assets/out ./ "$bench_copy/bench/toolpath-preview/"
cp -R ../../electron/renderer/rendering "$bench_copy/electron/renderer/"
ln -s "$(cd ../../electron && pwd)/node_modules" "$bench_copy/electron/node_modules"
cd "$bench_copy/bench/toolpath-preview"
node assets/gen-assets.mjs --only main
(cd producer && cargo build --release --offline)
cmake -S qt -B qt/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build qt/build -j2
./run-matrix-verify.sh
node summarize.mjs
```

单独复跑 33.3 ms WebGPU 预取可用以下命令。

```sh
node run.mjs --impl electron --scenario interact --tier budget --backend webgpu \
  --opt pool,reuse,prefetch --step 100 --pace 33.3 --trace-gc --tag verify-30hz-prefetch-webgpu-retry
```

串行消融和分块扫描由 `./run-matrix-opt.sh` 执行。完整历史矩阵还用到 `run-matrix.sh`、`run-matrix-webgl2.sh` 和 `run-matrix-pressure.sh`，规模扫需先生成 `main-80`、`main-200`、`main-800`、`main-1600`、`main-3200`（`node assets/gen-assets.mjs --only main --main-layers N --name main-N`）以及 `benchy,vase` 资产。此次没有重复全矩阵。

### 手动拖动

在实验目录完成上述 Rust 和 Qt Release 构建后，任选一个入口。Qt 手动窗口使用本机 Qt Widgets。三个入口都会在独立临时目录生成并打包同一份 506 万段、400 层刀路，启动后可拖动“切片层”滑块。

```sh
node preview.mjs webgpu
node preview.mjs webgl2
node preview.mjs qt
```

在任一命令后加 `--smoke`，会隐藏窗口，检查连续滑块值变化后能否画到第 140 层并退出。Qt 的 smoke 使用离屏渲染目标。

### 预览文件格式（小端）

`.xtpv`（刀路）：头 64 B（`XTPV`、版本、层数、记录字节 12、总线段 u64、量化步长 f32=0.01 mm、包围盒 f32×6）｜层表 16 B×层数（原点 x f32、原点 y f32、z f32、线段数 u32）｜线段区，每段 12 B = 3 个 u32：`w0 = x0 | y0<<16`、`w1 = x1 | y1<<16`、`w2 = meta | layer<<16`；`meta = 类型(3b) | 线宽(5b，宽度 mm = 0.2 + 0.02·w) | 速度(8b)`；坐标 = 层原点 + q·步长。

`.xtpt`（点云）：头 64 B + 16 B/点（f32 xyz + u32 rgba）。`.xtms`（网格）：头 64 B + f32 xyz + u32 索引，布局对应 `cavomesh-v1`。后两种本次未渲染。

</details>
