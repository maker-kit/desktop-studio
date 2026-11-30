#!/usr/bin/env node
// 把 results/*.json 汇总成 results/summary.md 的表格（报告引用的数字都来自这里）。多轮聚合规则：
// 帧时间 = 各轮（每轮 300 帧）已算好的 p50/p95/p99 取中位数；长帧次数 = 各轮求和；输入延迟 = 所有样本合并后取分位。
import { readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const dir = join(dirname(fileURLToPath(import.meta.url)), 'results');
const files = readdirSync(dir).filter(f => f.endsWith('.json') && !f.endsWith('.app.json') && f !== 'summary.json');
const runs = Object.fromEntries(files.map(f => [f.slice(0, -5), JSON.parse(readFileSync(join(dir, f), 'utf8'))]));
const group = re => Object.entries(runs).filter(([k]) => re.test(k)).map(([, v]) => v);
const sorted = a => [...a].filter(x => x != null && !Number.isNaN(x)).sort((x, y) => x - y);
const pct = (a, p) => { const s = sorted(a); return s.length ? s[Math.min(s.length - 1, Math.floor(s.length * p))] : null; };
const med = a => pct(a, .5), sum = a => a.reduce((x, y) => x + y, 0);
const f = (v, d = 1) => v == null ? '–' : v.toFixed(d), mb = v => v == null ? '–' : (v / 1048576).toFixed(0);
const table = (head, rows) => `| ${head.join(' | ')} |\n|${head.map(() => '---').join('|')}|\n${rows.map(r => `| ${r.join(' | ')} |`).join('\n')}\n`;
const IMPLS = [['Electron WebGPU', 'e-webgpu'], ['Electron WebGL2', 'e-webgl2'], ['Qt6 QRhi/Metal', 'qt']];
let out = '';
const hw = Object.values(runs)[0]?.hardware; out += `硬件：${hw?.cpu}，${(hw?.memBytes / 2 ** 30).toFixed(0)} GB，macOS ${hw?.os}\n\n`;

// 指标 3：首帧
out += '## 指标 3：切片结果就绪 → 首帧完成（ms）\n\n';
out += table(['实现', '冷 p50', '冷 p95', '冷 n', '热 p50', '热 p95', '热 n', '热·阶段中位数'], IMPLS.map(([name, key]) => {
  const rs = group(new RegExp(`^load-${key}-\\d+$`)), loads = rs.flatMap(r => r.app.result.loads.map(l => l.load)), cold = rs.map(r => r.app.result.loads[0].load.t0ToFirstFrameMs);
  const warm = rs.flatMap(r => r.app.result.loads.slice(1).map(l => l.load.t0ToFirstFrameMs)), w = rs.flatMap(r => r.app.result.loads.slice(1).map(l => l.load));
  const stage = key === 'qt' ? `open ${f(med(w.map(l => l.openMs)))} / upload ${f(med(w.map(l => l.uploadMs)))} / 首帧 ${f(med(w.map(l => l.firstFrameMs)))}`
    : `stream+建对象 ${f(med(w.map(l => l.commandToLoadedMs)))} / 首帧(含上传) ${f(med(w.map(l => l.loadedToFirstFrameMs)))}`;
  return [name, f(med(cold), 0), f(pct(cold, .95), 0), cold.length, f(med(warm), 0), f(pct(warm, .95), 0), warm.length, stage];
}));

// 内存
out += '\n## 指标 2：独占内存（phys_footprint，含图形内存），主资产 5.06 M 线段，MB\n\n';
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
const latencyOf = (tier, key) => { const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)), l = rs.flatMap(r => r.app.result.latency.map(x => x.latencyMs)); return l.length ? { p50: pct(l, .5), p95: pct(l, .95), max: Math.max(...l), n: l.length } : null; };
for (const [tier, title] of [['unlimited', '指标 1a：常驻预算不限（数据全部常驻 GPU，只改 uniform；显示 0..L 层）'], ['budget', '指标 1b：预算 = 30% 线段（窗口 40 层，按层换入）']]) {
  out += `\n## ${title}\n\n`;
  const head = ['实现', '每帧层数', '帧 p50', '帧 p95', '帧 p99', '最大', '>16.7ms', '>50ms', '总帧', ...(tier === 'budget' ? ['换入 p50', '换入 p95', '换入 max', '换入次数', '上传 MB'] : [])];
  const rows = []; for (const [name, key] of IMPLS) for (const r of speedRows(tier, key)) rows.push([name, r.step, f(r.p50), f(r.p95), f(r.p99), f(r.max), r.over16, r.over50, r.frames, ...(tier === 'budget' ? [f(r.swap50), f(r.swap95), f(r.swapMax), r.swaps, f(r.upMB, 0)] : [])]);
  out += table(head, rows);
  out += '\n输入→GPU 完成响应延迟（ms，真实输入事件；Electron 含浏览器进程→renderer）：\n\n' + table(['实现', 'p50', 'p95', 'max', 'n'], IMPLS.map(([name, key]) => { const l = latencyOf(tier, key); return l ? [name, f(l.p50), f(l.p95), f(l.max), l.n] : null; }).filter(Boolean));
  out += '\n本档内存（MB，独占）：\n\n' + table(['实现', '空闲', '拖动中最高(各标记点)', '收尾常驻', '峰值之和', '图形', 'swapout 增量'], IMPLS.map(([name, key]) => {
    const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)); if (!rs.length) return null;
    const marks = r => Object.entries(r.mem.marks).filter(([k]) => /^speed/.test(k)).map(([, v]) => v.total);
    return [name, mb(med(rs.map(r => r.mem.marks.idle?.total))), mb(Math.max(...rs.flatMap(marks))), mb(med(rs.map(r => r.mem.marks.plateau?.total))), mb(Math.max(...rs.map(r => r.mem.sumOfProcessPeaksBytes))), mb(Math.max(...rs.map(r => r.mem.peakGraphicsBytes))), mb(Math.max(...rs.map(r => r.vm.swapoutDeltaBytes)))];
  }).filter(Boolean));
  const gcRows = IMPLS.filter(([, k]) => k !== 'qt').map(([name, key]) => { const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)).filter(r => r.app?.result?.gc); if (!rs.length) return null; const g = rs.map(r => r.app.result.gc);
    return [name, sum(g.map(x => x.pauses)), f(sum(g.map(x => x.totalMs))), f(Math.max(...g.map(x => x.max ?? 0)), 2), Math.max(...g.map(x => x.over5)), Math.max(...g.map(x => x.over16))]; }).filter(Boolean);
  if (gcRows.length) out += '\nElectron GC 暂停（追踪 v8.gc；全程，含主进程与 renderer）：\n\n' + table(['实现', '暂停次数', '总计 ms', '最长 ms', '>5ms 次数(单次运行最大)', '>16.7ms 次数(单次运行最大)'], gcRows);
  const lt = IMPLS.filter(([, k]) => k !== 'qt').map(([name, key]) => { const rs = group(new RegExp(`^interact-${tier}-${key}-\\d+$`)); if (!rs.length) return null;
    const rounds = rs.flatMap(r => Object.values(r.app.result.speeds).flat()); const l = rounds.map(x => x.longTasks).filter(Boolean); return [name, sum(l.map(x => x.n)), f(Math.max(0, ...l.map(x => x.max ?? 0)))]; }).filter(Boolean);
  if (lt.length) out += '\nElectron renderer 主线程 >50 ms 长任务（PerformanceObserver longtask）：\n\n' + table(['实现', '次数', '最长 ms'], lt);
}

// 规模扫描
out += '\n## 规模扫描（全常驻，每帧 10 层档，WebGPU/Qt）\n\n';
const SCALES = ['main-80', 'main-200', 'main', 'main-800', 'main-1600', 'main-3200'];
const scaleRun = (impl, a) => runs[`scale-${a}-${impl}`] || (a === 'main' ? runs[`interact-unlimited-${impl}-1`] : null);
const srows = [];
for (const [name, key] of [['Electron WebGPU', 'e-webgpu'], ['Electron WebGL2', 'e-webgl2'], ['Qt6 QRhi/Metal', 'qt']]) for (const a of SCALES) {
  const r = scaleRun(key, a); if (!r?.app?.result?.speeds) continue; const rounds = r.app.result.speeds['10'], fr = rounds.map(x => x.done);
  const ld = r.app.result.load; srows.push([name, a, f(ld.segments / 1e6, 2), f(med(fr.map(x => x.p50))), f(med(fr.map(x => x.p95))), f(med(fr.map(x => x.p99))), sum(fr.map(x => x.over50)), mb(r.mem.marks.plateau?.total), mb(r.mem.marks.plateau?.graphics), mb(r.mem.sumOfProcessPeaksBytes), f(ld.t0ToFirstFrameMs, 0)]);
}
out += table(['实现', '资产', '线段(百万)', '帧 p50', '帧 p95', '帧 p99', '>50ms', '常驻内存 MB', '图形 MB', '峰值和 MB', '就绪→首帧 ms'], srows);

// 常驻上限：帧时间法（实测）与内存斜率法（线性拟合外推，推断）
const fit = pts => { const n = pts.length, mx = sum(pts.map(p => p[0])) / n, my = sum(pts.map(p => p[1])) / n, sxx = sum(pts.map(p => (p[0] - mx) ** 2)), sxy = sum(pts.map(p => (p[0] - mx) * (p[1] - my))); const slope = sxy / sxx; return { slope, intercept: my - slope * mx }; };
const limitRows = [];
for (const [name, key] of IMPLS) {
  const pts = SCALES.map(a => { const r = scaleRun(key, a); return r?.app?.result?.speeds ? { a, seg: r.app.result.load.segments / 1e6, p95: med(r.app.result.speeds['10'].map(x => x.done.p95)), peak: r.mem.sumOfProcessPeaksBytes / 1048576 } : null; }).filter(Boolean);
  if (pts.length < 3) continue;
  const ok = t => { const good = pts.filter(p => p.p95 <= t); return good.length ? Math.max(...good.map(p => p.seg)) : 0; }, firstLong = pts.find(p => p.p95 > 50);
  const { slope, intercept } = fit(pts.map(p => [p.seg, p.peak])), cap = gb => ((gb * 1024 - intercept) / slope);
  limitRows.push([name, `${f(ok(16.7), 2)} M`, `${f(ok(33.3), 2)} M`, firstLong ? `${f(firstLong.seg, 2)} M（${firstLong.a}）` : '未出现', `${f(slope, 1)} MB/百万`, `${f(intercept, 0)} MB`, `${f(cap(2), 0)} / ${f(cap(3), 0)} / ${f(cap(4), 0)} M`]);
}
out += '\n## 常驻上限（每帧 10 层档，p95）\n\n' + table(['实现', 'p95≤16.7ms(60fps) 最大已测规模', 'p95≤33.3ms(30fps)', 'p95>50ms 起点', '内存斜率(峰值和)', '截距', '内存法上限 @应用可用 2/3/4 GB'], limitRows);

// 辅助资产
out += '\n## 辅助资产（全常驻，每帧 10 层档）\n\n';
out += table(['实现', '资产', '线段', '帧 p50', '帧 p95', '帧 p99', '就绪→首帧 ms'], ['benchy', 'vase'].flatMap(a => [['Electron WebGPU', 'e-webgpu'], ['Qt6 QRhi/Metal', 'qt']].map(([name, key]) => {
  const r = runs[`aux-${a}-${key}`]; if (!r?.app?.result?.speeds) return null; const fr = r.app.result.speeds['10'].map(x => x.done);
  return [name, a, r.app.result.load.segments, f(med(fr.map(x => x.p50))), f(med(fr.map(x => x.p95))), f(med(fr.map(x => x.p99))), f(r.app.result.load.t0ToFirstFrameMs, 0)]; }).filter(Boolean)));

// 内存压力
const pressure = Object.entries(runs).filter(([k]) => /^pressure-/.test(k));
if (pressure.length) {
  out += '\n## 内存压力（外部占用 4 GB，16 GB 机器）\n\n';
  out += table(['运行', '占用', 'swapout 增量 MB', 'swapin 增量 MB', 'pageout 增量 MB', '峰值和 MB', '帧 p95(1/10/100)', '>50ms(1/10/100)', '输入延迟 p50/p95/max'], pressure.map(([k, r]) => {
    const sp = r.app?.result?.speeds || {}, fr = s => (sp[s] || []).map(x => x.frame || x.done); const l = (r.app?.result?.latency || []).map(x => x.latencyMs);
    return [k, `${r.ballastGb} GB`, mb(r.vm.swapoutDeltaBytes), mb(r.vm.swapinDeltaBytes), mb(r.vm.pageoutDeltaBytes), mb(r.mem.sumOfProcessPeaksBytes), ['1', '10', '100'].map(s => f(med(fr(s).map(x => x.p95)))).join('/'), ['1', '10', '100'].map(s => sum(fr(s).map(x => x.over50))).join('/'), `${f(pct(l, .5))}/${f(pct(l, .95))}/${f(Math.max(...l))}`];
  }));
}
writeFileSync(join(dir, 'summary.md'), out); console.log(out);
