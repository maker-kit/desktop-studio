'use strict';
// utilityProcess：切片宿主。真实架构里这里加载 maker-sdk N-API addon；本 bench 用同一个独立
// slicer-sim 进程代替切片，utility 只负责启动它并把"结果文件已写好"回报给主进程。
const { spawn } = require('node:child_process');
process.parentPort.on('message', ({ data }) => {
  const child = spawn(data.producer, [data.kind, data.input, data.output], { stdio: ['ignore', 'pipe', 'inherit'] });
  let out = '';
  child.stdout.on('data', chunk => { out += chunk; });
  child.on('exit', code => {
    if (code !== 0) { process.parentPort.postMessage({ id: data.id, error: `slicer-sim exit ${code}` }); return; }
    process.parentPort.postMessage({ id: data.id, summary: JSON.parse(out.trim().split('\n').pop()) });
  });
});
