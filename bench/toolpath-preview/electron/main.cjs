'use strict';
// bench 主进程：cavo:// 协议、切片宿主与离屏场景。仅手动入口显示窗口。
const { app, BrowserWindow, protocol, net, utilityProcess, ipcMain, contentTracing } = require('electron');
const { join, resolve, sep } = require('node:path');
const { pathToFileURL } = require('node:url');
const { mkdirSync, writeFileSync } = require('node:fs');

const ROOT = resolve(__dirname, '..'), PROD_RENDERING = resolve(ROOT, '../../electron/renderer/rendering'), THREE = resolve(ROOT, '../../electron/node_modules/three');
const arg = (name, fallback) => { const i = process.argv.indexOf(name); return i >= 0 ? process.argv[i + 1] : fallback; };
const options = { backend: arg('--backend', 'webgpu'), scenario: arg('--scenario', 'smoke'), asset: arg('--asset', 'main'), out: arg('--out', null), loads: +arg('--loads', 4), tier: arg('--tier', 'unlimited'),
  opt: Object.fromEntries(arg('--opt', '').split(',').filter(Boolean).map(k => [k, true])), chunk: +arg('--chunk', 65536), pace: +arg('--pace', 0), step: +arg('--step', 0) };
const traceGc = process.argv.includes('--trace-gc');
const previewDir = arg('--preview-dir', null);
const previewSmoke = process.argv.includes('--preview-smoke');
const showPreview = previewDir && !previewSmoke;
const wall = () => performance.timeOrigin + performance.now();
const PREVIEW_DIR = previewDir ? resolve(previewDir)
  : join(ROOT, 'results', 'tmp', options.out ? require('node:path').basename(options.out, '.app.json') : 'standalone');
const profile = join(PREVIEW_DIR, 'user-data');
mkdirSync(profile, { recursive: true });
app.setPath('userData', profile);
if (process.platform === 'darwin') app.setActivationPolicy(showPreview ? 'regular' : 'prohibited');

app.commandLine.appendSwitch('force-device-scale-factor', '1');
app.commandLine.appendSwitch('enable-unsafe-webgpu');
protocol.registerSchemesAsPrivileged([{ scheme: 'cavo', privileges: { standard: true, secure: true, supportFetchAPI: true } }]);

const types = { '.html': 'text/html', '.mjs': 'text/javascript', '.js': 'text/javascript' };
function route(url) {
  const p = decodeURIComponent(url.pathname);
  const rule = [['/app/', join(ROOT, 'electron/renderer')], ['/rendering/', PROD_RENDERING], ['/vendor/three/', THREE], ['/preview/', PREVIEW_DIR]].find(([prefix]) => p.startsWith(prefix));
  if (!rule) return null;
  const path = resolve(rule[1], p.slice(rule[0].length));
  return path.startsWith(rule[1] + sep) ? { path, preview: rule[0] === '/preview/' } : null;
}
function registerProtocol() {
  protocol.handle('cavo', async request => {
    const url = new URL(request.url), target = url.host === 'bench' ? route(url) : null;
    if (!target) return new Response('Forbidden', { status: 403 });
    // 预览文件走文件流（支持 Range，边读边交给 renderer）；其余静态文件一次读出。
    if (target.preview) return net.fetch(pathToFileURL(target.path).toString(), { headers: request.headers });
    const ext = target.path.slice(target.path.lastIndexOf('.'));
    return net.fetch(pathToFileURL(target.path).toString()).then(r => new Response(r.body, { headers: { 'Content-Type': types[ext] || 'application/octet-stream' } }));
  });
}

const replies = new Map(); let nextId = 0; const waiting = new Map();
ipcMain.on('reply', (_event, { id, value }) => { if (waiting.has(id)) { waiting.get(id)(value); waiting.delete(id); } else replies.set(id, value); });
const once = id => replies.has(id) ? Promise.resolve(replies.get(id)) : new Promise(resolve => waiting.set(id, resolve));

let window, slicer, slicerId = 0; const slicerWaiters = new Map();
const command = async (name, args) => {
  const id = `c${++nextId}`, pending = once(id); window.webContents.send('command', { id, name, args });
  const reply = await pending; if (!reply.ok) throw new Error(`${name}: ${reply.error}`); return reply.value;
};
const runSlicer = (kind, input, output) => new Promise((resolveRun, reject) => {
  const id = ++slicerId; slicerWaiters.set(id, { resolveRun, reject });
  slicer.postMessage({ id, producer: join(ROOT, 'producer/target/release/slicer-sim'), kind, input, output });
});
/** 切片结果就绪的墙钟 = 主进程收到 utilityProcess 的"文件已写好"消息的时刻（Qt 侧定义相同）。 */
const slice = async (kind, input, outputName) => { mkdirSync(PREVIEW_DIR, { recursive: true }); const summary = await runSlicer(kind, input, join(PREVIEW_DIR, outputName)); return { summary, t0: wall() }; };
const input = async (x, y) => { const t = wall(), reply = once('input'); replies.delete('input'); window.webContents.sendInputEvent({ type: 'mouseMove', x, y }); const r = await reply; replies.delete('input'); return { ...r, latencyMs: wall() - t, latencyClock: 'main-send-to-fence-reply' }; };
function summarizeGc(file) {
  const events = JSON.parse(require('node:fs').readFileSync(file, 'utf8')).traceEvents.filter(e => e.ph === 'X' && /^V8\.GC/.test(e.name) && e.dur !== undefined);
  // 只统计整次 GC 的顶层事件（Scavenger / Minor MS / Mark-Compact），不累加子阶段；含 renderer 与主进程。
  const top = events.filter(e => /^V8\.GC_(SCAVENGER|MARK_COMPACTOR|MINOR_MS|MINOR_MARK_SWEEPER)$/.test(e.name));
  const ms = top.map(e => e.dur / 1000).sort((a, b) => a - b), pick = p => ms.length ? ms[Math.min(ms.length - 1, Math.floor(ms.length * p))] : null;
  const names = {}; for (const e of events) names[e.name] = (names[e.name] || 0) + 1;
  return { pauses: ms.length, totalMs: ms.reduce((a, b) => a + b, 0), p50: pick(.5), p95: pick(.95), max: ms.length ? ms[ms.length - 1] : null, over5: ms.filter(v => v > 5).length, over16: ms.filter(v => v > 16.7).length, eventNames: names };
}
const mark = name => console.log('BENCH_MARK ' + name);
const sleep = ms => new Promise(r => setTimeout(r, ms));

async function startPreview() {
  const init = await command('init');
  if (init.backend !== options.backend) throw new Error(`Requested ${options.backend}, got ${init.backend}`);
  const data = await command('load', {
    url: 'cavo://bench/preview/main.xtpv', t0: wall(), chunkSegments: 65536,
    budgetFraction: 0.3, window: 40, opt: { pool: true, reuse: true }
  });
  if (data.segments !== 5055182) throw new Error('Expected the 5,055,182-segment main fixture');
  const slider = await command('enableSlider', { smoke: previewSmoke });
  if (showPreview) window.show();
  console.log('PREVIEW_READY ' + JSON.stringify({ ...init, segments: data.segments, ...slider, visible: window.isVisible() }));
  if (previewSmoke) app.quit();
}

app.whenReady().then(async () => {
  registerProtocol();
  if (!previewDir) {
    slicer = utilityProcess.fork(join(__dirname, 'utility-slicer.cjs'), [], { serviceName: 'Bench Slicer Host' });
    slicer.on('message', message => { const w = slicerWaiters.get(message.id); slicerWaiters.delete(message.id); message.error ? w.reject(new Error(message.error)) : w.resolveRun(message.summary); });
  }
  const size = previewDir ? { width: 1120, height: 760 } : { width: 1600, height: 1000 };
  window = new BrowserWindow({ show: false, ...size, useContentSize: true, webPreferences: { preload: join(__dirname, 'preload.cjs'), sandbox: true, contextIsolation: true, backgroundThrottling: false } });
  window.webContents.on('render-process-gone', (_event, details) => { console.error('BENCH_FAILED renderer ' + JSON.stringify(details)); app.exit(1); });
  if (previewDir) window.on('closed', () => app.quit());
  const boot = once('boot');
  await window.loadURL(`cavo://bench/app/index.html?backend=${options.backend}${previewDir ? '&preview=1' : ''}`);
  await boot;
  if (previewDir) { await startPreview(); return; }
  const context = { options, command, slice, input, mark, sleep, wall, root: ROOT, previewDir: PREVIEW_DIR, assetPath: name => join(ROOT, 'assets/out', name) };
  try {
    // GC 暂停：用 Chromium 追踪里的 v8.gc 类别（V8 --trace-gc 在沙箱 renderer 里没有输出）。
    if (traceGc) await contentTracing.startRecording({ included_categories: ['v8.gc', 'disabled-by-default-v8.gc'] });
    const result = await require('./scenarios.cjs')[options.scenario](context);
    if (traceGc) result.gc = summarizeGc(await contentTracing.stopRecording(join(PREVIEW_DIR, 'trace.json')), PREVIEW_DIR);
    const text = JSON.stringify({ electron: process.versions.electron, chrome: process.versions.chrome, platform: process.platform, arch: process.arch, options, result });
    if (options.out) { mkdirSync(resolve(options.out, '..'), { recursive: true }); writeFileSync(options.out, text); }
    console.log('BENCH_RESULT ' + text); app.exitCode = 0;
  } catch (error) { console.error('BENCH_FAILED ' + error.stack); app.exitCode = 1; }
  app.exit(app.exitCode);
}).catch(error => { console.error('BENCH_FAILED ' + error.stack); app.exit(1); });
