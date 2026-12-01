#!/usr/bin/env node
// 把 results/*.json 汇总成 results/summary.md 的表格（报告引用的数字都来自这里）。多轮聚合规则：
// 帧时间 = 各轮（每轮 300 帧）已算好的 p50/p95/p99 取中位数；长帧次数 = 各轮求和；输入延迟 = 所有样本合并后取分位。
import { readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const defaultDir = join(dirname(fileURLToPath(import.meta.url)), 'results');
const args = process.argv.slice(2);
const dirs = [];
let output;
for (let i = 0; i < args.length; i += 2) {
  if (!args[i + 1]) throw new Error('use --results DIR (repeatable) or --out FILE');
  if (args[i] === '--results') dirs.push(resolve(args[i + 1]));
  else if (args[i] === '--out') output = resolve(args[i + 1]);
  else throw new Error(`unknown option: ${args[i]}`);
}
if (!dirs.length) dirs.push(defaultDir);
output ??= join(dirs.at(-1), 'summary.md');
const candidates = {}, rejected = [], invalidInputs = [];
const statsValid = stats => stats && stats.n === 300 &&
  ['p50', 'p95', 'p99', 'max'].every((key, i, keys) => Number.isFinite(stats[key]) &&
    stats[key] >= (i ? stats[keys[i - 1]] : 0));
function rejectReason(run, tag) {
  const a = run.app, r = a?.result, init = r?.init;
  if (run.errors?.includes('bench timed out after 180 seconds')) return '180 秒超时；无有效帧样本';
  if (run.exitCode !== 0 || run.exitSignal || run.success === false || run.errors?.length) return '退出或运行错误';
  if (!r || r.error || r.loads?.some(l => l.error)) return '缺有效结果或嵌套错误';
  const expected = a.electron ? a.options.backend : a.qt ? 'Metal' : null;
  const actual = init?.backend;
  const adapter = actual === 'webgpu' ? init.adapter?.vendor === 'apple' && init.adapter?.architecture?.startsWith('metal') :
    actual === 'webgl2' ? /ANGLE Metal Renderer: Apple M1/.test(init.adapter?.renderer ?? '') : /Apple M1/.test(init?.device ?? '');
  if (!expected || expected !== actual || !adapter) return '没有目标硬件后端';
  if (init.canvas?.join('x') !== '1600x1000' || (a.electron && init.dpr !== 1)) return '画布或DPR不一致';
  if (r.loads && (!r.loads.length || r.loads.some(l => !Number.isFinite(l.load?.t0ToFirstFrameMs) ||
      l.load.t0ToFirstFrameMs < 0 || l.load.t0ToCommandMs < 0))) return '首帧时钟或记录无效';
  if (a.options.scenario === 'interact') {
    const steps = a.options.step ? [String(a.options.step)] : ['1', '10', '100'];
    if (!steps.every(step => r.speeds?.[step]?.length === 3 &&
      r.speeds[step].every(round => statsValid(round.frame ?? round.done)))) return '交互轮次或分位数不完整';
    if (a.options.asset === 'main' && r.load?.segments !== 5055182) return '主资产线段数不一致';
    const expectedCoverage = a.options.tier === 'budget' ? 0.2025175 : tag.startsWith('interact-unlimited-') ? 0.187369375 : null;
    if (!Number.isFinite(r.coverage) || r.coverage <= 0 ||
      (expectedCoverage != null && Math.abs(r.coverage - expectedCoverage) > 0.00005)) return '末状态覆盖率不一致';
  }
  return null;
}
function inputOf(run) {
  const samples = run.app.result.latency ?? [];
  const isValid = l => Number.isFinite(l.latencyMs) && l.latencyMs >= 0 && (
    l.latencyClock === 'main-send-to-fence-reply' ||
    (Number.isFinite(l.sendToArrived) && l.sendToArrived >= 0 && l.sendToArrived <= l.latencyMs)
  );
  return samples.every(isValid) ? samples : [];
}
for (const dir of dirs) for (const file of readdirSync(dir).sort()) {
  if (!file.endsWith('.json') || file.endsWith('.app.json') || file === 'summary.json') continue;
  const tag = file.slice(0, -5);
  if (tag in candidates) throw new Error(`duplicate result tag: ${tag}`);
  let run; try { run = JSON.parse(readFileSync(join(dir, file), 'utf8')); }
  catch { rejected.push([tag, 'JSON无效']); continue; }
  candidates[tag] = run;
  const error = rejectReason(run, tag);
  if (error) rejected.push([tag, error]);
  else if (run.app.result.latency?.length && !inputOf(run).length) invalidInputs.push(tag);
}
const missing = new Set(rejected.map(([tag]) => tag));
const runs = Object.fromEntries(Object.entries(candidates).filter(([tag]) => !missing.has(tag)));
const group = re => Object.entries(runs).filter(([k]) => re.test(k)).map(([, v]) => v);
const sorted = a => [...a].filter(Number.isFinite).sort((x, y) => x - y);
const pct = (a, p) => { const s = sorted(a); return s.length ? s[Math.min(s.length - 1, Math.floor(s.length * p))] : null; };
const med = a => {
  const s = sorted(a), mid = Math.floor(s.length / 2);
  return s.length ? (s[Math.floor((s.length - 1) / 2)] + s[mid]) / 2 : null;
};
const sum = a => a.reduce((x, y) => x + y, 0);
const f = (v, d = 1) => Number.isFinite(v) ? v.toFixed(d) : '–';
const mb = v => Number.isFinite(v) ? (v / 1048576).toFixed(0) : '–';
const table = (head, rows) => `| ${head.join(' | ')} |\n|${head.map(() => '---').join('|')}|\n${rows.map(r => `| ${r.join(' | ')} |`).join('\n')}\n`;
const IMPLS = [['Electron WebGPU', 'e-webgpu'], ['Electron WebGL2', 'e-webgl2'], ['Qt6 QRhi/Metal', 'qt']];
let out = '';
out += '帧分位数取各轮分位数的中位数，偶数轮取中间两值平均。计数求和。输入样本按场景合并取 p95，不能把两种计时口径合并。MiB = 2^20 B，上传 MB = 10^6 B。\n\n';
out += `有效 ${Object.keys(runs).length} 组。排除 ${rejected.length} 组：${rejected.map(([tag, why]) => tag + '（' + why + '）').join('、') || '无'}。\n\n`;
out += `保留帧数据、整组排除输入时间戳：${invalidInputs.join('、') || '无'}。\n\n`;
const hw = Object.values(runs)[0]?.hardware; out += `硬件：${hw?.cpu}，${(hw?.memBytes / 2 ** 30).toFixed(0)} GB，macOS ${hw?.os}\n\n`;

// 指标 3：首帧
out += '## 指标 3：切片结果就绪 → 首帧完成（ms）\n\n';
out += table(['实现', '冷 p50', '冷 p95', '冷 n', '热 p50', '热 p95', '热 n', '热·阶段中位数'], IMPLS.map(([name, key]) => {
  const rs = group(new RegExp(`^load-${key}-\\d+$`)), cold = rs.map(r => r.app.result.loads[0].load.t0ToFirstFrameMs);
  const warm = rs.flatMap(r => r.app.result.loads.slice(1).map(l => l.load.t0ToFirstFrameMs)), w = rs.flatMap(r => r.app.result.loads.slice(1).map(l => l.load));
  const stage = key === 'qt' ? `open ${f(med(w.map(l => l.openMs)))} / upload ${f(med(w.map(l => l.uploadMs)))} / 首帧 ${f(med(w.map(l => l.firstFrameMs)))}`
    : `stream+建对象 ${f(med(w.map(l => l.commandToLoadedMs)))} / 首帧(含上传) ${f(med(w.map(l => l.loadedToFirstFrameMs)))}`;
  return [name, f(pct(cold, .5), 0), f(pct(cold, .95), 0), cold.length, f(pct(warm, .5), 0), f(pct(warm, .95), 0), warm.length, stage];
}));

// 内存
out += '\n## 指标 2：独占内存（phys_footprint，含图形内存），主资产 5.06 M 线段，MiB\n\n';
out += table(['实现', '空闲基线(整棵进程树)', '进程数', '首次载入后常驻', '其中图形', '峰值(同时刻采样)', '峰值(各进程峰值之和)', 'swapout 增量'], IMPLS.map(([name, key]) => {
  const rs = group(new RegExp(`^load-${key}-\\d+$`)), r0 = rs[0];
  return [name, mb(med(rs.map(r => r.mem.marks.idle?.total))), r0?.mem.marks.idle?.processes.length, mb(med(rs.map(r => r.mem.marks.plateau?.total))), mb(med(rs.map(r => r.mem.marks.plateau?.graphics))),
    `${mb(Math.min(...rs.map(r => r.mem.peakSimultaneousBytes)))}–${mb(Math.max(...rs.map(r => r.mem.peakSimultaneousBytes)))}`,
    `${mb(Math.min(...rs.map(r => r.mem.sumOfProcessPeaksBytes)))}–${mb(Math.max(...rs.map(r => r.mem.sumOfProcessPeaksBytes)))}`, mb(Math.max(...rs.map(r => r.vm.swapoutDeltaBytes)))];
}));
const idleDetail = key => { const r = group(new RegExp(`^load-${key}-\\d+$`))[0]; return r ? r.mem.marks.idle.processes.map(p => `${p.name.replace('Electron Helper', 'Helper')} ${mb(p.footprint)}`).join('；') : ''; };
out += `\n空闲基线进程明细：Electron ${idleDetail('e-webgpu')}；Qt ${idleDetail('qt')}\n`;

// 指标 1
const speedRows = (tier, key, steps = ['1', '10', '100']) => {
  const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)); if (!rs.length) return [];
  return steps.map(step => {
    const rounds = rs.flatMap(r => r.app.result.speeds[step]), fr = rounds.map(x => x.frame || x.done), si = rounds.map(x => x.swapIn).filter(Boolean);
    const frames = sum(fr.map(x => x.n));
    return { step, p50: med(fr.map(x => x.p50)), p95: med(fr.map(x => x.p95)), p99: med(fr.map(x => x.p99)), max: Math.max(...fr.map(x => x.max)), over50: sum(fr.map(x => x.over50)), over16: sum(fr.map(x => x.over16)), frames,
      swap50: med(si.map(x => x.p50)), swap95: med(si.map(x => x.p95)), swapMax: si.length ? Math.max(...si.map(x => x.max)) : null, swaps: sum(rounds.map(x => x.swapIns ?? 0)), upMB: sum(rounds.map(x => x.uploadBytes ?? 0)) / 1e6 };
  });
};
const latencyOf = (tier, key) => { const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)), l = rs.flatMap(r => inputOf(r).map(x => x.latencyMs)); return l.length ? { p50: pct(l, .5), p95: pct(l, .95), max: Math.max(...l), n: l.length } : null; };
for (const [tier, title] of [['unlimited', '指标 1a：常驻预算不限（数据全部常驻 GPU，只改 uniform；显示 0..L 层）'], ['budget', '指标 1b：预算 = 30% 线段（窗口 40 层，按层换入）']]) {
  out += `\n## ${title}\n\n`;
  const head = ['实现', '每帧层数', '帧 p50', '帧 p95', '帧 p99', '最大', '>16.7ms', '>50ms', '总帧', ...(tier === 'budget' ? ['换入 p50', '换入 p95', '换入 max', '换入次数', '上传 MB'] : [])];
  const rows = []; for (const [name, key] of IMPLS) for (const r of speedRows(tier, key)) rows.push([name, r.step, f(r.p50), f(r.p95), f(r.p99), f(r.max), r.over16, r.over50, r.frames, ...(tier === 'budget' ? [f(r.swap50), f(r.swap95), f(r.swapMax), r.swaps, f(r.upMB, 0)] : [])]);
  out += table(head, rows);
  out += '\n应用内注入鼠标事件至 GPU 完成（ms）。旧 Electron 样本跨进程计时。\n\n' + table(['实现', 'p50', 'p95', 'max', 'n'], IMPLS.map(([name, key]) => { const l = latencyOf(tier, key); return l ? [name, f(l.p50), f(l.p95), f(l.max), l.n] : null; }).filter(Boolean));
  out += '\n本档内存（MiB，phys_footprint）：\n\n' + table(['实现', '空闲', '拖动中最高(各标记点)', '收尾常驻', '同刻采样峰值范围', '峰值之和', '图形', 'swapout 增量'], IMPLS.map(([name, key]) => {
    const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)); if (!rs.length) return null;
    const marks = r => Object.entries(r.mem.marks).filter(([k]) => /^speed/.test(k)).map(([, v]) => v.total);
    const peaks = rs.map(r => r.mem.peakSimultaneousBytes);
    return [name, mb(med(rs.map(r => r.mem.marks.idle?.total))), mb(Math.max(...rs.flatMap(marks))), mb(med(rs.map(r => r.mem.marks.plateau?.total))), `${mb(Math.min(...peaks))}–${mb(Math.max(...peaks))}`, mb(Math.max(...rs.map(r => r.mem.sumOfProcessPeaksBytes))), mb(Math.max(...rs.map(r => r.mem.peakGraphicsBytes))), mb(Math.max(...rs.map(r => r.vm.swapoutDeltaBytes)))];
  }).filter(Boolean));
  const gcRows = IMPLS.filter(([, k]) => k !== 'qt').map(([name, key]) => { const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)).filter(r => r.app?.result?.gc); if (!rs.length) return null; const g = rs.map(r => r.app.result.gc);
    return [name, sum(g.map(x => x.pauses)), f(sum(g.map(x => x.totalMs))), f(Math.max(...g.map(x => x.max ?? 0)), 2), Math.max(...g.map(x => x.over5)), Math.max(...g.map(x => x.over16))]; }).filter(Boolean);
  if (gcRows.length) out += '\nElectron GC 暂停（追踪 v8.gc；全程，含主进程与 renderer）：\n\n' + table(['实现', '暂停次数', '总计 ms', '最长 ms', '>5ms 次数(单次运行最大)', '>16.7ms 次数(单次运行最大)'], gcRows);
  const lt = IMPLS.filter(([, k]) => k !== 'qt').map(([name, key]) => { const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)); if (!rs.length) return null;
    const rounds = rs.flatMap(r => Object.values(r.app.result.speeds).flat()); const l = rounds.map(x => x.longTasks).filter(Boolean); return [name, sum(l.map(x => x.n)), f(Math.max(0, ...l.map(x => x.max ?? 0)))]; }).filter(Boolean);
  if (lt.length) out += '\nElectron renderer 主线程 >50 ms 长任务（PerformanceObserver longtask）：\n\n' + table(['实现', '次数', '最长 ms'], lt);
}

// 规模扫描
out += '\n## 规模扫描（全常驻，每帧 10 层档）\n\n';
const SCALES = ['main-80', 'main-200', 'main', 'main-800', 'main-1600', 'main-3200'];
const scaleRun = (impl, a) => runs[`scale-${a}-${impl}`] || (a === 'main' ? runs[`interact-unlimited-${impl}-1`] : null);
const srows = [];
for (const [name, key] of [['Electron WebGPU', 'e-webgpu'], ['Electron WebGL2', 'e-webgl2'], ['Qt6 QRhi/Metal', 'qt']]) for (const a of SCALES) {
  const r = scaleRun(key, a); if (!r?.app?.result?.speeds) continue; const rounds = r.app.result.speeds['10'], fr = rounds.map(x => x.done);
  const ld = r.app.result.load; srows.push([name, a, f(ld.segments / 1e6, 2), f(med(fr.map(x => x.p50))), f(med(fr.map(x => x.p95))), f(med(fr.map(x => x.p99))), sum(fr.map(x => x.over50)), mb(r.mem.marks.plateau?.total), mb(r.mem.marks.plateau?.graphics), mb(r.mem.sumOfProcessPeaksBytes), f(ld.t0ToFirstFrameMs, 0)]);
}
out += table(['实现', '资产', '线段(百万)', '帧 p50', '帧 p95', '帧 p99', '>50ms', '常驻内存 MiB', '图形 MiB', '峰值和 MiB', '就绪→首帧 ms'], srows);

// 只列已测规模，渲染时延和内存均不可据此线性外推。
const limitRows = [];
for (const [name, key] of IMPLS) {
  const pts = SCALES.flatMap(asset => {
    const r = scaleRun(key, asset);
    return r ? [{ asset, seg: r.app.result.load.segments / 1e6, p95: med(r.app.result.speeds['10'].map(x => x.done.p95)) }] : [];
  });
  if (!pts.length) continue;
  const best = threshold => pts.filter(point => point.p95 <= threshold).at(-1);
  const scale = point => point ? `${f(point.seg, 2)} M（${point.asset}）` : '无';
  limitRows.push([name, scale(best(16.7)), scale(best(33.3)), scale(pts.find(point => point.p95 > 50))]);
}
if (limitRows.length) out += '\n## 全常驻已测规模（每帧 10 层档，p95）\n\n' + table(['实现', '≤16.7 ms 最大档', '≤33.3 ms 最大档', '>50 ms 首个已测档'], limitRows);

// 辅助资产
out += '\n## 辅助资产（全常驻，每帧 10 层档）\n\n';
out += table(['实现', '资产', '线段', '帧 p50', '帧 p95', '帧 p99', '就绪→首帧 ms'], ['benchy', 'vase'].flatMap(a => [['Electron WebGPU', 'e-webgpu'], ['Qt6 QRhi/Metal', 'qt']].map(([name, key]) => {
  const r = runs[`aux-${a}-${key}`]; if (!r?.app?.result?.speeds) return null; const fr = r.app.result.speeds['10'].map(x => x.done);
  return [name, a, r.app.result.load.segments, f(med(fr.map(x => x.p50))), f(med(fr.map(x => x.p95))), f(med(fr.map(x => x.p99))), f(r.app.result.load.t0ToFirstFrameMs, 0)]; }).filter(Boolean)));

// 内存压力
const pressure = Object.entries(runs).filter(([k]) => /^pressure-/.test(k));
if (pressure.length) {
  out += '\n## 内存压力（外部占用 4 GB，16 GB 机器）\n\n';
  out += table(['运行', '占用', 'swapout 增量 MiB', 'swapin 增量 MiB', 'pageout 增量 MiB', '峰值和 MiB', '帧 p95(1/10/100)', '>50ms(1/10/100)', '输入延迟 p50/p95/max'], pressure.map(([k, r]) => {
    const sp = r.app?.result?.speeds || {}, fr = s => (sp[s] || []).map(x => x.frame || x.done); const l = inputOf(r).map(x => x.latencyMs);
    return [k, `${r.ballastGb} GB`, mb(r.vm.swapoutDeltaBytes), mb(r.vm.swapinDeltaBytes), mb(r.vm.pageoutDeltaBytes), mb(r.mem.sumOfProcessPeaksBytes), ['1', '10', '100'].map(s => f(med(fr(s).map(x => x.p95)))).join('/'), ['1', '10', '100'].map(s => sum(fr(s).map(x => x.over50))).join('/'), `${f(pct(l, .5))}/${f(pct(l, .95))}/${f(Math.max(...l))}`];
  }));
}

// ===== 换入路径优化（预算 30% 档，Electron）=====
const CFGS = [['base', '基线（无优化）'], ['pool', '+ GPU 缓冲池'], ['reuse', '+ CPU 缓冲复用'], ['prefetch', '+ 方向预取']];
const optRuns = (cfg, backend, extra = '') => group(new RegExp(`^opt-${cfg}-${extra}${backend}-\\d+$`));
const stepStat = (rs, step) => { const rounds = rs.flatMap(r => r.app.result.speeds[step]), fr = rounds.map(x => x.frame ?? x.done);
  return { p50: med(fr.map(x => x.p50)), p95: med(fr.map(x => x.p95)), p99: med(fr.map(x => x.p99)), max: Math.max(...fr.map(x => x.max)), over50: sum(fr.map(x => x.over50)), n: sum(fr.map(x => x.n)), rounds }; };
const lat = rs => { const l = rs.flatMap(r => inputOf(r).map(x => x.latencyMs)); return l.length ? [pct(l, .5), pct(l, .95), Math.max(...l)] : [null, null, null]; };
const gcOf = rs => { const g = rs.map(r => r.app.result.gc).filter(Boolean); return g.length ? { pauses: sum(g.map(x => x.pauses)) / g.length, total: sum(g.map(x => x.totalMs)) / g.length, max: Math.max(...g.map(x => x.max ?? 0)) } : null; };
const qtBudget = group(/^interact-budget-qt-\d+$/);
if (qtBudget.length && group(/^opt-/).length) {
  out += '\n\n## 换入路径优化（预算 30%，窗口 40 层，分块 65,536；Electron 逐项叠加，Qt 沿用 §1b 数据）\n\n';
  for (const [bname, backend] of [['WebGPU', 'webgpu'], ['WebGL2', 'webgl2']]) {
    out += `\n### Electron ${bname}\n\n`;
    const rows = [];
    for (const step of ['1', '10', '100']) {
      const q = stepStat(qtBudget, step);
      for (const [cfg, label] of CFGS) { const rs = optRuns(cfg, backend); if (!rs.length) continue; const st = stepStat(rs, step), l = lat(rs), g = gcOf(rs);
        rows.push([step, label, f(st.p50), f(st.p95), f(st.p99), f(st.max), st.over50, `${f(st.p95 / q.p95, 1)}×`, ...(step === '100' ? [`${f(l[0])} / ${f(l[1])} / ${f(l[2])}`, g ? `${f(g.pauses, 0)} / ${f(g.total, 0)} / ${f(g.max, 1)}` : '–', `${mb(med(rs.map(r => r.mem.marks.plateau?.total)))} / ${mb(Math.max(...rs.map(r => r.mem.sumOfProcessPeaksBytes)))}`] : ['', '', ''])]); }
      rows.push([step, 'Qt（对照）', f(q.p50), f(q.p95), f(q.p99), f(q.max), q.over50, '1.0×', ...(step === '100' ? [lat(qtBudget).map(v => f(v)).join(' / '), '–', `${mb(med(qtBudget.map(r => r.mem.marks.plateau?.total)))} / ${mb(Math.max(...qtBudget.map(r => r.mem.sumOfProcessPeaksBytes)))}`] : ['', '', ''])]);
    }
    out += table(['每帧层数', '配置', '帧 p50', 'p95', 'p99', '最大', '>50 ms 帧数', 'p95 / Qt', '输入延迟 p50/p95/max（只列 100 层行，全档共用一次探测）', 'GC 次数 / 总 ms / 最长 ms（每次运行）', '拖动后内存 / 峰值和 MiB'], rows);
    out += '\n换入耗时拆分（只含发生了换入的帧；中位数 p50 / p95，ms；预取配置里的读取与复制计数含后台工作，不计算其余 JS 残差）：\n\n';
    const brow = [];
    for (const step of ['10', '100']) for (const [cfg, label] of CFGS) { const rs = optRuns(cfg, backend); if (!rs.length) continue; const rounds = rs.flatMap(r => r.app.result.speeds[step]);
      const pick = k => { const a = rounds.map(x => x.breakdown[k]).filter(x => x.n); return a.length ? `${f(med(a.map(x => x.p50)))} / ${f(med(a.map(x => x.p95)))}` : '–'; };
      brow.push([step, label, f(med(rounds.map(x => x.breakdown.swappedFrames)), 0), pick('ensure'), pick('fetch'), pick('copy'), cfg === 'prefetch' ? '–' : pick('otherJs'), pick('submit'), pick('write'), pick('gpuWait'), f(med(rounds.map(x => x.frame.p50)))]); }
    out += table(['每帧层数', '配置', '换入帧数/轮', '换入总 JS（ensure）', '① fetch 读取', '② JS 复制', '③ 其余 JS', '④ render 提交', '其中上传调用', '⑤ GPU 完成等待', '帧 p50'], brow);
    out += '\n稳态拖动中的缓冲创建/写入调用次数（每轮 300 帧，100 层档）：\n\n' + table(['配置', 'createBuffer 或 bufferData', 'writeBuffer 或 bufferSubData', '预取块数', '换入块数'], CFGS.map(([cfg, label]) => { const rs = optRuns(cfg, backend); if (!rs.length) return null; const x = rs.flatMap(r => r.app.result.speeds['100']);
      return [label, f(med(x.map(y => y.createCalls)), 0), f(med(x.map(y => y.writeCalls)), 0), f(med(x.map(y => y.prefetchedChunks)), 0), f(med(x.map(y => y.swapIns)), 0)]; }).filter(Boolean));
  }
  // 分块大小
  out += '\n### 分块大小扫描（Electron，1 次启动；预算 = max(30%, 3 块)，1,048,576 档预算被抬到 3.1 M 线段；Qt 只有 65,536 一档）\n\n';
  const crow = [];
  for (const [bname, backend] of [['WebGPU', 'webgpu'], ['WebGL2', 'webgl2']]) for (const [cfg, label] of [['base', '基线'], ['prefetch', '全部优化']]) for (const size of ['65536', '262144', '1048576']) {
    const rs = size === '65536' ? optRuns(cfg, backend) : group(new RegExp(`^opt-${cfg}-c${size}-${backend}-1$`)); if (!rs.length) continue;
    const st = ['1', '10', '100'].map(s => stepStat(rs, s)), a = rs[0].app.result;
    crow.push([bname, label, size, `${f(st[0].p95)} / ${f(st[1].p95)} / ${f(st[2].p95)}`, `${st[0].over50} / ${st[1].over50} / ${st[2].over50}`, f(st[2].p99), `${a.load.chunks}（池 ${a.load.poolSlots || '–'}）`, mb(med(rs.map(r => r.mem.marks.plateau?.total)))]); }
  out += table(['后端', '配置', '每块线段', '帧 p95（1/10/100 层）', '>50 ms（1/10/100）', '100 层 p99', '块数（池槽数）', '拖动后内存 MiB'], crow);
  // 60 Hz 节拍
  const paced = group(/^opt-(base|prefetch)-p17-webgpu-1$/);
  if (paced.length) { out += '\n### 60 Hz 节拍对照（每 16.7 ms 一帧，WebGPU 历史单样本；预取可与当前帧 GPU 执行重叠，节拍增加空闲时间）\n\n';
    out += table(['配置', '每帧层数', '帧 p50', 'p95', 'p99', '>50 ms', '落后帧数/轮'], Object.entries(runs).filter(([k]) => /^opt-(base|prefetch)-p17-webgpu-1$/.test(k)).flatMap(([k, r]) => ['1', '10', '100'].map(step => { const rounds = r.app.result.speeds[step], fr = rounds.map(x => x.frame);
      return [k.includes('prefetch') ? '全部优化' : '基线', step, f(med(fr.map(x => x.p50))), f(med(fr.map(x => x.p95))), f(med(fr.map(x => x.p99))), sum(fr.map(x => x.over50)), f(med(rounds.map(x => x.lateFrames)), 0)]; }))); }
  // 正确性：同一末状态的像素覆盖率
  const coverage = group(/^(opt-|interact-budget-qt-)/).map(r => r.app.result.coverage);
  out += '\n末帧非背景像素占比（范围）：' + f(Math.min(...coverage), 8) + '–' + f(Math.max(...coverage), 8) + '。\n';
}

const verified = group(/^verify-(paced|30hz)-/);
if (verified.length) {
  out += '\n## 同节拍补跑（65,536段/块，40层窗口）\n\n';
  out += '迟启为超过计划开始时刻约1 ms且已无等待的次数。到期未完为 GPU 栅栏返回晚于下一开始时刻。预取命中为首次被前台所需的预取块，前台驻留命中包含普通 LRU。补跑输入按记录的时钟口径单列。\n\n';
  out += table(['样本', '周期 ms', '层/帧', '帧 n', 'p50/p95/p99/max ms', '>50 ms', '迟启/到期未完', '首次预取命中/预取块', '驻留命中/需求块', '已换入段', '几何写入 MB', '采样峰值 MiB'], verified.flatMap(run => {
    const r = run.app.result;
    return Object.keys(r.speeds).map(step => {
      const stat = stepStat([run], step), rounds = stat.rounds;
      const total = key => rounds.every(x => Number.isFinite(x[key])) ? sum(rounds.map(x => x[key])) : null;
      const hit = (a, b) => total(a) == null || !total(b) ? '–' : `${total(a)}/${total(b)}`;
      return [run.tag, r.pace, step, stat.n, [stat.p50, stat.p95, stat.p99, stat.max].map(x => f(x)).join('/'),
        stat.over50, `${f(total('lateFrames'), 0)}/${f(total('missedDeadlines'), 0)}`,
        hit('demandPrefetchHits', 'prefetchedChunks'), hit('demandHits', 'demandChunks'),
        f(total('swapInSegments'), 0), total('uploadBytes') == null ? '–' : f(total('uploadBytes') / 1e6),
        mb(run.mem.peakSimultaneousBytes)];
    });
  }));
  out += '\n' + table(['样本', '输入时钟', '有效 n', 'p50/p95/max ms', '结束标记 MiB', '峰值和 MiB', '系统 swapout MiB'], verified.map(run => {
    const a = run.app, samples = inputOf(run), times = samples.map(x => x.latencyMs);
    const clock = a.qt ? 'Qt 同进程事件' : samples[0]?.latencyClock ?? 'Electron 旧跨进程时钟';
    return [run.tag, clock, times.length, [pct(times, .5), pct(times, .95), Math.max(...times)].map(x => f(x)).join('/'),
      mb(run.mem.marks.plateau?.total), mb(run.mem.sumOfProcessPeaksBytes), mb(run.vm.swapoutDeltaBytes)];
  }));
}
writeFileSync(output, out);
console.log(out);
