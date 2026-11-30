#!/bin/zsh
# WebGL2 回退重测（栅栏改为 fenceSync 后）。
cd "$(dirname "$0")"
run() { node run.mjs "$@" 2>&1 | tail -1; }
for i in 1 2 3 4 5; do run --impl electron --backend webgl2 --scenario load --loads 3 --tag load-e-webgl2-$i; done
for i in 1 2; do for tier in unlimited budget; do run --impl electron --backend webgl2 --scenario interact --tier $tier --trace-gc --tag interact-$tier-e-webgl2-$i; done; done
for a in main-80 main-200 main-800; do run --impl electron --backend webgl2 --scenario interact --tier unlimited --asset $a --tag scale-$a-e-webgl2; done
echo WEBGL2_DONE
