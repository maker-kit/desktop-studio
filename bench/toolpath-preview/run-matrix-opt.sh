#!/bin/zsh
# 换入路径优化：逐项叠加（base → +pool → +reuse → +prefetch），预算 30% 档，Electron WebGPU/WebGL2，各 2 次独立启动；
# 再做分块大小扫描与 60 Hz 节拍对照。Qt 沿用 run-matrix.sh 的数据（不重跑、不改代码）。
set -eu
cd "$(dirname "$0")"
run() { node run.mjs --impl electron --scenario interact --tier budget --trace-gc "$@"; }
for i in 1 2; do
  for b in webgpu webgl2; do
    run --backend $b --opt "" --tag opt-base-$b-$i
    run --backend $b --opt pool --tag opt-pool-$b-$i
    run --backend $b --opt pool,reuse --tag opt-reuse-$b-$i
    run --backend $b --opt pool,reuse,prefetch --tag opt-prefetch-$b-$i
  done
done
for c in 262144 1048576; do
  for b in webgpu webgl2; do run --backend $b --opt pool,reuse,prefetch --chunk $c --tag opt-prefetch-c$c-$b-1; done
  run --backend webgpu --opt "" --chunk $c --tag opt-base-c$c-webgpu-1
done
run --backend webgpu --opt "" --pace 16.7 --tag opt-base-p17-webgpu-1
run --backend webgpu --opt pool,reuse,prefetch --pace 16.7 --tag opt-prefetch-p17-webgpu-1
echo OPT_DONE
