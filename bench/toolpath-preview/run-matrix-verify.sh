#!/bin/zsh
# 在独立 bench 副本中串行运行，避免共享 GPU 和结果目录。
set -eu
cd "$(dirname "$0")"
failed=0
run() { node run.mjs "$@" || failed=1; }
run --impl qt --scenario interact --tier budget --pace 16.7 --tag verify-paced-qt-1
for pair in webgpu:reuse webgpu:prefetch webgl2:prefetch webgl2:reuse; do
  backend="${pair%:*}"
  mode="${pair#*:}"
  opt=pool,reuse
  if [[ "$mode" = prefetch ]]; then opt+=,prefetch; fi
  run --impl electron --scenario interact --tier budget --backend "$backend" \
    --opt "$opt" --pace 16.7 --trace-gc --tag "verify-paced-$mode-$backend-1"
done

run --impl qt --scenario interact --tier budget --step 100 --pace 33.3 --tag verify-30hz-qt-1
for backend in webgpu webgl2; do
  run --impl electron --scenario interact --tier budget --backend "$backend" \
    --opt pool,reuse --step 100 --pace 33.3 --trace-gc --tag "verify-30hz-reuse-$backend-1"
done
for backend in webgl2 webgpu; do
  run --impl electron --scenario interact --tier budget --backend "$backend" \
    --opt pool,reuse,prefetch --step 100 --pace 33.3 --trace-gc --tag "verify-30hz-prefetch-$backend-1"
done
exit "$failed"
