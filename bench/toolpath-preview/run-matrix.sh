#!/bin/zsh
# 全矩阵（顺序执行，约 1 小时）。主测机 16 GB；结果在 results/*.json，汇总见 summarize.mjs。
cd "$(dirname "$0")"
run() { node run.mjs "$@" 2>&1 | tail -1; }
# 指标 3：就绪→首帧（每实现 5 次独立启动，第 1 次加载为冷，其余为热）
for i in 1 2 3 4 5; do
  run --impl electron --backend webgpu --scenario load --loads 3 --tag load-e-webgpu-$i
  run --impl electron --backend webgl2 --scenario load --loads 3 --tag load-e-webgl2-$i
  run --impl qt --scenario load --loads 3 --tag load-qt-$i
done
# 指标 1+2：主资产，两档预算，每实现 2 次独立启动
for i in 1 2; do
  for tier in unlimited budget; do
    run --impl electron --backend webgpu --scenario interact --tier $tier --trace-gc --tag interact-$tier-e-webgpu-$i
    run --impl electron --backend webgl2 --scenario interact --tier $tier --trace-gc --tag interact-$tier-e-webgl2-$i
    run --impl qt --scenario interact --tier $tier --tag interact-$tier-qt-$i
  done
done
# 规模扫描（全常驻）：常驻上限与长帧起点
for a in main-80 main-200 main-800 main-1600 main-3200; do
  run --impl electron --backend webgpu --scenario interact --tier unlimited --asset $a --trace-gc --tag scale-$a-e-webgpu
  run --impl qt --scenario interact --tier unlimited --asset $a --tag scale-$a-qt
done
for a in main-80 main-200 main-800; do run --impl electron --backend webgl2 --scenario interact --tier unlimited --asset $a --tag scale-$a-e-webgl2; done
# 辅助资产
for a in benchy vase; do
  run --impl electron --backend webgpu --scenario interact --tier unlimited --asset $a --tag aux-$a-e-webgpu
  run --impl qt --scenario interact --tier unlimited --asset $a --tag aux-$a-qt
done
echo MATRIX_DONE
