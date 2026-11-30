#!/bin/zsh
# 内存压力：外部进程占住 4 GB（写满页）。主测机 16 GB，不等于 8 GB 机器；8 GB 机器未验。
cd "$(dirname "$0")"
run() { node run.mjs "$@" 2>&1 | tail -1; }
for tier in budget unlimited; do
  run --impl electron --backend webgpu --scenario interact --tier $tier --trace-gc --ballast-gb 4 --tag pressure-$tier-e-webgpu
  run --impl qt --scenario interact --tier $tier --ballast-gb 4 --tag pressure-$tier-qt
done
echo PRESSURE_DONE
