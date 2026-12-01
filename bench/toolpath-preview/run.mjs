#!/usr/bin/env node
// 单次运行器：启动一个原型进程，按"独占内存口径"（macOS phys_footprint，含图形内存）采样整棵进程树，
// 同时记录 swap 计数增量与（可选）V8 GC 暂停，把原型自己的 BENCH_RESULT 合并写入 results/<tag>.json。
// 用法：node run.mjs --impl electron|qt --scenario load|interact [--tier unlimited|budget] [--asset main] [--backend webgpu|webgl2] [--tag name] [--trace-gc]
import { spawn, execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, writeFileSync, readFileSync, unlinkSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { tmpdir } from 'node:os';

const root = dirname(fileURLToPath(import.meta.url)), args = process.argv.slice(2);
const arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : fallback; };
const impl = arg('--impl', 'electron'), scenario = arg('--scenario', 'load'), tier = arg('--tier', 'unlimited'), asset = arg('--asset', 'main'), backend = arg('--backend', 'webgpu');
const tag = arg('--tag', `${impl}-${scenario}-${scenario === 'interact' ? tier + '-' : ''}${asset}${impl === 'electron' ? '-' + backend : ''}`), traceGc = args.includes('--trace-gc');
const common = ['--scenario', scenario, '--tier', tier, '--asset', asset, '--loads', arg('--loads', '4'), '--opt', arg('--opt', ''), '--chunk', arg('--chunk', '65536'), '--pace', arg('--pace', '0'), '--step', arg('--step', '0')];
if (!/^[a-zA-Z0-9][a-zA-Z0-9_-]*$/.test(tag)) throw new Error('invalid run tag');
const resultPath = join(root, 'results', `${tag}.app.json`);
const resultFile = join(root, 'results', `${tag}.json`);
for (const file of [resultPath, resultFile]) {
  if (existsSync(file)) throw new Error(`refusing to overwrite ${file}; use a new --tag`);
}
const command = impl === 'electron'
  ? [resolve(root, '../../electron/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron'), [join(root, 'electron/main.cjs'), ...common, '--backend', backend, '--out', resultPath, ...(traceGc ? ['--trace-gc'] : [])]]
  : [join(root, 'qt/build/toolpath_bench_qt'), [...common, '--previews', join(root, 'results', 'tmp-qt', tag), '--out', resultPath]];

const vm = () => { const t = execFileSync('vm_stat', { encoding: 'utf8' }), n = k => +(t.match(new RegExp(`${k}:\\s+(\\d+)`))?.[1] ?? 0) * 16384;
  return { pageoutsBytes: n('Pageouts'), swapinsBytes: n('Swapins'), swapoutsBytes: n('Swapouts'), compressorBytes: n('Pages occupied by compressor') }; };
function descendants(rootPid) {
  const rows = execFileSync('ps', ['-axo', 'pid=,ppid='], { encoding: 'utf8' }).trim().split('\n').map(l => l.trim().split(/\s+/).map(Number));
  const kids = new Map(); for (const [pid, ppid] of rows) (kids.get(ppid) || kids.set(ppid, []).get(ppid)).push(pid);
  const out = [rootPid], queue = [rootPid]; while (queue.length) for (const k of kids.get(queue.shift()) || []) { out.push(k); queue.push(k); } return out;
}
const isGraphics = name => /graphics|IOAccelerator|IOSurface/i.test(name);
function snapshot(rootPid, label) {
  if (!Number.isInteger(rootPid)) return null;
  const pids = descendants(rootPid), file = join(tmpdir(), `fp-${process.pid}.json`);
  try { execFileSync('footprint', ['-j', file, ...pids.flatMap(p => ['-p', String(p)])], { stdio: 'ignore' }); } catch {}
  let json; try { json = JSON.parse(readFileSync(file, 'utf8')); unlinkSync(file); } catch { return null; }
  const processes = json.processes.map(p => ({ pid: p.pid, name: p.name, footprint: p.footprint ?? 0, peak: p.auxiliary?.phys_footprint_peak ?? null,
    graphics: Object.entries(p.categories).filter(([k]) => isGraphics(k)).reduce((s, [, v]) => s + v.dirty + v.swapped, 0) }));
  return { label, t: Date.now(), total: processes.reduce((s, p) => s + p.footprint, 0), graphics: processes.reduce((s, p) => s + p.graphics, 0), sumOfPeaks: processes.reduce((s, p) => s + (p.peak ?? p.footprint), 0), processes };
}

mkdirSync(join(root, 'results'), { recursive: true });
// 内存占用：--ballast-gb N 在被测进程外另起一个进程占住 N GB（写满页），运行前检查系统空闲比例，不足则拒绝。
let ballast = null; const ballastGb = +arg('--ballast-gb', 0);
if (ballastGb > 0) {
  const free = +execFileSync('memory_pressure', { encoding: 'utf8' }).match(/free percentage: (\d+)%/)[1];
  if (free < 30) { console.error(`refuse ballast: system free ${free}% < 30%`); process.exit(2); }
  ballast = spawn(process.execPath, ['-e', `const b=Buffer.allocUnsafe(${ballastGb}*2**30);for(let i=0;i<b.length;i+=4096)b[i]=1;console.log('ballast ready');setInterval(()=>{},1e6)`], { stdio: ['ignore', 'pipe', 'inherit'] });
  await new Promise(r => ballast.stdout.once('data', r)); process.on('exit', () => ballast.kill('SIGKILL'));
}
const vmBefore = vm(), child = spawn(command[0], command[1], { stdio: ['ignore', 'pipe', 'pipe'] });
const samples = [], marks = [], timer = setInterval(() => { const s = snapshot(child.pid, 'tick'); if (s) samples.push(s); }, 400);
let appResult = null, parseError = null; const childErrors = [];
const scan = line => {
  if (line.startsWith('BENCH_MARK ')) { const s = snapshot(child.pid, line.slice(11).trim()); if (s) marks.push(s); return; }
  if (line.startsWith('BENCH_RESULT ')) {
    try { appResult = JSON.parse(line.slice(13)); } catch (error) { parseError = String(error); }
    return;
  }
  if (/BENCH_FAILED|GPU device lost|CONTEXT_LOST_WEBGL|render-process-gone|Validation Error|QRhi.*failed/i.test(line)) childErrors.push(line);
};
createInterface({ input: child.stdout }).on('line', scan); createInterface({ input: child.stderr }).on('line', scan);
process.on('exit', () => { try { process.kill(child.pid, 'SIGKILL'); } catch {} });
const timeout = setTimeout(() => {
  childErrors.push('bench timed out after 180 seconds');
  child.kill('SIGKILL');
}, 180000);
const { code, signal } = await new Promise(resolveExit => {
  child.on('error', error => childErrors.push(String(error)));
  child.on('close', (code, signal) => resolveExit({ code, signal }));
});
clearTimeout(timeout); clearInterval(timer); ballast?.kill('SIGKILL');
const result = appResult?.result;
const success = code === 0 && !signal && !parseError && !childErrors.length && !!result &&
  !result.error && !result.loads?.some(load => load.error) &&
  result.init?.backend === (impl === 'electron' ? backend : 'Metal');
const vmAfter = vm(), all = [...samples, ...marks];
const mem = { sampleCount: all.length, intervalMs: 400,
  peakSimultaneousBytes: Math.max(0, ...all.map(s => s.total)), peakGraphicsBytes: Math.max(0, ...all.map(s => s.graphics)),
  sumOfProcessPeaksBytes: Math.max(0, ...all.map(s => s.sumOfPeaks)),
  marks: Object.fromEntries(marks.map(s => [s.label, { total: s.total, graphics: s.graphics, sumOfPeaks: s.sumOfPeaks, processes: s.processes.map(p => ({ name: p.name, pid: p.pid, footprint: p.footprint, graphics: p.graphics })) }])) };
const out = { tag, exitCode: code, exitSignal: signal, success, errors: [...childErrors, ...[parseError, result?.error].filter(Boolean)], ballastGb, hardware: { os: execFileSync('sw_vers', ['-productVersion'], { encoding: 'utf8' }).trim(), cpu: execFileSync('sysctl', ['-n', 'machdep.cpu.brand_string'], { encoding: 'utf8' }).trim(), memBytes: +execFileSync('sysctl', ['-n', 'hw.memsize'], { encoding: 'utf8' }) },
  vm: { before: vmBefore, after: vmAfter, swapoutDeltaBytes: vmAfter.swapoutsBytes - vmBefore.swapoutsBytes, swapinDeltaBytes: vmAfter.swapinsBytes - vmBefore.swapinsBytes, pageoutDeltaBytes: vmAfter.pageoutsBytes - vmBefore.pageoutsBytes },
  mem, gc: traceGc ? { fromTrace: appResult?.result?.gc ?? null } : null, app: appResult };
writeFileSync(resultFile, JSON.stringify(out), { flag: 'wx' });
console.log(`${tag}: exit=${code} valid=${success} peakFootprint=${(mem.peakSimultaneousBytes / 1048576).toFixed(0)}MB graphics=${(mem.peakGraphicsBytes / 1048576).toFixed(0)}MB swapout=${(out.vm.swapoutDeltaBytes / 1048576).toFixed(0)}MB`);
if (!success && out.errors.length) console.error(out.errors.join('\n'));
process.exit(success ? 0 : 1);
