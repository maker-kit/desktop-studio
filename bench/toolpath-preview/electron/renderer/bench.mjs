// renderer 侧驱动：执行主进程下发的命令，测"数据到 GPU"与交互帧。不含任何业务逻辑。
import { RenderRuntime } from 'cavo://bench/rendering/runtime.mjs';
import { ToolpathScene, counters } from 'cavo://bench/app/toolpath-scene.mjs';
import { summarize } from 'cavo://bench/app/stats.mjs';

const params = new URLSearchParams(location.search);
const canvas = document.getElementById('view'), forceWebGL = params.get('backend') === 'webgl2';
if (params.has('preview')) {
  document.body.classList.add('preview');
  document.querySelector('footer').hidden = false;
}
const runtime = new RenderRuntime(canvas, { forceWebGL, onError: e => console.error(e.message) });
const upload = { geometryBytes: 0, allBytes: 0, createCalls: 0, writeCalls: 0, writeMs: 0 }, now = () => performance.now();
let current = null, armed = null;

/** 包一层：统计上传字节、调用次数与调用本身的耗时（writeMs = createBuffer/writeBuffer/bufferData/bufferSubData 的 CPU 耗时）。 */
function installUploadCounters() {
  const wrap = (object, name, kind, count) => { const original = object[name]; object[name] = function (...args) { count(...args); const t = now(); try { return original.apply(this, args); } finally { upload.writeMs += now() - t; upload[kind]++; } }; };
  if (runtime.backend === 'webgpu') {
    const device = runtime.renderer.backend.device;
    wrap(device, 'createBuffer', 'createCalls', d => { if (d.mappedAtCreation) { upload.allBytes += d.size; if (d.usage & (GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX)) upload.geometryBytes += d.size; } });
    wrap(device.queue, 'writeBuffer', 'writeCalls', (buffer, _o, data, dataOffset = 0, size) => {
      const bytes = size === undefined ? data.byteLength - dataOffset * (data.BYTES_PER_ELEMENT || 1) : size * (data.BYTES_PER_ELEMENT || 1);
      upload.allBytes += bytes; if (buffer.usage & (GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX)) upload.geometryBytes += bytes;
    });
  } else {
    const gl = runtime.renderer.backend.gl;
    wrap(gl, 'bufferData', 'createCalls', (target, data) => { const b = typeof data === 'number' ? data : data?.byteLength || 0; upload.allBytes += b; if (target === gl.ARRAY_BUFFER || target === gl.ELEMENT_ARRAY_BUFFER) upload.geometryBytes += b; });
    wrap(gl, 'bufferSubData', 'writeCalls', (target, _o, data, srcOffset = 0, length) => { const b = (length || data.length - srcOffset) * (data.BYTES_PER_ELEMENT || 1); upload.allBytes += b; if (target === gl.ARRAY_BUFFER || target === gl.ELEMENT_ARRAY_BUFFER) upload.geometryBytes += b; });
  }
}

/** GPU 完成栅栏。WebGPU：onSubmittedWorkDone；WebGL2：fenceSync + clientWaitSync 轮询（Chromium 里 gl.finish() 不保证等到 GPU 完成，已实测会严重低估）。 */
const channel = new MessageChannel(), macrotask = () => new Promise(resolve => { channel.port1.onmessage = resolve; channel.port2.postMessage(0); });
async function settle() {
  if (runtime.backend === 'webgpu') { await runtime.renderer.backend.device.queue.onSubmittedWorkDone(); return; }
  const gl = runtime.renderer.backend.gl, sync = gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE, 0); gl.flush();
  try { for (;;) { const status = gl.clientWaitSync(sync, 0, 0); if (status === gl.ALREADY_SIGNALED || status === gl.CONDITION_SATISFIED) return; if (status === gl.WAIT_FAILED) throw new Error('fence wait failed'); await macrotask(); } }
  finally { gl.deleteSync(sync); }
}
async function frame() { const t = now(); await runtime.render(); const submitted = now(); await settle(); return { submitMs: submitted - t, doneMs: now() - t }; }

const layerState = { last: null };
/**
 * 应用一个滑块位置。拆分：ensure（= fetch 读取 + JS 复制 + 其余 JS 建对象/排队）、render CPU 提交（含上传调用 writeMs）、GPU 完成等待。
 * prefetch：用最近一次位移外推下一位置，在当前帧提交前启动（不等待），让读取/复制与本帧提交、GPU 执行重叠。
 */
let prefetchFailure = null;
async function applyLayer(layer, window, prefetch = false) {
  if (prefetchFailure) throw prefetchFailure;
  const layerMin = window ? Math.max(0, layer - window + 1) : 0, start = now(), swapsBefore = current.residency.stats.swapIns;
  const c0 = { fetchMs: counters.fetchMs, copyMs: counters.copyMs }, w0 = upload.writeMs;
  const wanted = window ? current.chunksFor(layerMin, layer) : null;
  if (window) await current.residency.ensure(wanted);
  const ensureMs = now() - start, swapped = current.residency.stats.swapIns > swapsBefore; current.setRange(layerMin, layer);
  if (window && prefetch && layerState.last !== null) {
    const n = current.header.layerCount, predicted = Math.min(n - 1, Math.max(window - 1, layer + (layer - layerState.last)));
    if (predicted !== layer) current.residency.prefetch(current.chunksFor(Math.max(0, predicted - window + 1), predicted), wanted).catch(error => { prefetchFailure = error; });
  }
  layerState.last = layer;
  const renderStart = now(); await runtime.render(); const submitted = now(); await settle(); const done = now();
  return { ensureMs, swapped, fetchMs: counters.fetchMs - c0.fetchMs, copyMs: counters.copyMs - c0.copyMs, writeMs: upload.writeMs - w0,
    submitMs: submitted - renderStart, gpuMs: done - submitted, totalMs: done - start };
}
/** 滑块位置：以每帧 step 层的速度在 [lo, n-1] 之间往返。 */
const triangle = (i, step, lo, n) => { const span = n - 1 - lo, period = 2 * span, p = (i * step) % period; return lo + (p <= span ? p : period - p); };
const longTasks = []; try { new PerformanceObserver(list => { for (const e of list.getEntries()) longTasks.push(e.duration); }).observe({ type: 'longtask', buffered: true }); } catch {}

async function enableSlider({ smoke }) {
  const visibleLayers = 40;
  const slider = document.querySelector('#layer');
  const status = document.querySelector('#status');
  const layers = current.header.layerCount;
  if (layers !== 400) throw new Error('Expected the 400-layer main fixture');
  const backend = runtime.backend === 'webgpu' ? 'WebGPU' : 'WebGL2';
  document.title = `刀路滑块体验 · Electron ${backend}`;
  slider.min = visibleLayers;
  slider.max = layers;
  slider.step = 1;
  slider.value = visibleLayers;
  current.resize = (width, height) => {
    current.camera.aspect = width / height;
    current.camera.updateProjectionMatrix();
  };
  runtime.resize();
  await frame();

  let target = visibleLayers - 1, drawn = target, inFlight;
  const updateStatus = timing => {
    status.textContent = `第 ${drawn + 1} / ${layers} 层 · ${backend}${timing ? ` · ${timing.totalMs.toFixed(1)} ms` : ''}`;
  };
  // 保留正在绘制的一帧，跳过还没开始的过时位置。
  const drawLatest = async () => {
    while (drawn !== target) {
      const layer = target;
      const timing = await applyLayer(layer, visibleLayers, true);
      drawn = layer;
      updateStatus(timing);
    }
  };
  slider.addEventListener('input', () => {
    target = Number(slider.value) - 1;
    inFlight ??= drawLatest().finally(() => { inFlight = null; });
    inFlight.catch(error => { status.textContent = error.message; });
  });
  updateStatus();
  slider.disabled = false;

  if (smoke) {
    for (const value of [80, 240, 140]) {
      slider.value = value;
      slider.dispatchEvent(new Event('input'));
    }
    await inFlight;
    if (drawn !== 139) throw new Error('Slider did not render the latest input');
  }
  if (!runtime.lastDrawCalls) throw new Error('No toolpath geometry drawn');
  return { layers, layer: drawn + 1, drawCalls: runtime.lastDrawCalls };
}

const commands = {
  enableSlider,
  async init() {
    await runtime.ready; installUploadCounters();
    const adapter = runtime.renderer.backend.device?.adapterInfo, gl = runtime.renderer.backend.gl;
    return { backend: runtime.backend, dpr: devicePixelRatio, canvas: [canvas.width, canvas.height], userAgent: navigator.userAgent,
      adapter: adapter ? { vendor: adapter.vendor, architecture: adapter.architecture, description: adapter.description }
        : { renderer: gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info')?.UNMASKED_RENDERER_WEBGL || gl.RENDERER) } };
  },
  /** 加载：t0 为"切片结果就绪"墙钟；返回到首帧 GPU 完成的各阶段。budget 非空时只载入第一个窗口。 */
  async load({ url, t0, chunkSegments, budgetFraction, window, opt }) {
    const received = bench.clock(), before = { ...counters }, beforeUpload = { ...upload };
    layerState.last = null; current = await ToolpathScene.open(url, { chunkSegments, budgetFraction, opt: opt || {} });
    runtime.attach('view', current); runtime.activate('view');
    const wanted = window ? current.chunksFor(0, window - 1) : current.chunks.map(c => c.index);
    await current.residency.ensure(wanted); const loaded = bench.clock();
    current.setRange(0, window ? window - 1 : current.header.layerCount - 1);
    await frame(); const first = bench.clock();
    return { t0ToCommandMs: received - t0, commandToLoadedMs: loaded - received, loadedToFirstFrameMs: first - loaded, t0ToFirstFrameMs: first - t0,
      segments: current.header.total, chunks: current.chunks.length, residentSegments: current.residency.residentSegments, poolSlots: current.pool?.free.length + (current.pool?.bySlot.size ?? 0) || 0, budgetSegments: current.budgetSegments, poolCapacitySegments: current.pool?.capacity ?? 0,
      uploadBytes: upload.geometryBytes - beforeUpload.geometryBytes, uploadAllBytes: upload.allBytes - beforeUpload.allBytes,
      jsCopyBytes: counters.copyBytes - before.copyBytes, jsCopies: counters.copies - before.copies, fetches: counters.fetches - before.fetches,
      drawCalls: runtime.lastDrawCalls, gpuMemoryBytes: runtime.renderer.info.memory.total };
  },
  async unload() { runtime.activate(null); current?.dispose(); current = null; await runtime.render(); return {}; },
  /** 常驻：滑块在 0..L 全部层之间往返，只改 uniform。 */
  async sliderResident({ frames, step }) {
    const submit = [], done = [], n = current.header.layerCount, before = upload.geometryBytes; longTasks.length = 0;
    for (let i = 0; i < frames; i++) { current.setRange(0, triangle(i, step, 0, n)); const f = await frame(); submit.push(f.submitMs); done.push(f.doneMs); }
    return { done: summarize(done), submit: summarize(submit), uploadBytes: upload.geometryBytes - before, drawCalls: runtime.lastDrawCalls, longTasks: summarize(longTasks) };
  },
  async rotate({ frames }) {
    const done = []; for (let i = 0; i < frames; i++) { current.rotate(-0.8 + i * 0.0209); done.push((await frame()).doneMs); }
    return { done: summarize(done) };
  },
  /** 超预算：只显示 [L-window+1, L]；drag = 每帧移动 step 层，jump = 随机远跳。 */
  async sliderSwap({ frames, window, step, prefetch, paceMs }) {
    const n = current.header.layerCount, before = { ...current.residency.stats }, up = upload.geometryBytes, createBefore = upload.createCalls, writeBefore = upload.writeCalls;
    const rows = []; longTasks.length = 0; layerState.last = null; let late = 0, missedDeadlines = 0; const begin = now();
    for (let i = 0; i < frames; i++) {
      if (paceMs) { const wait = begin + i * paceMs - now(); if (wait > 1) await new Promise(r => setTimeout(r, wait)); else if (i && wait < -1) late++; }
      rows.push(await applyLayer(triangle(i, step, window - 1, n), window, prefetch));
      if (paceMs && now() > begin + (i + 1) * paceMs) missedDeadlines++;
    }
    await current.residency.chain;
    if (prefetchFailure) throw prefetchFailure;
    const s = current.residency.stats, swapped = rows.filter(r => r.swapped), col = (list, key) => list.map(r => r[key]);
    const other = r => r.ensureMs - r.fetchMs - r.copyMs;
    return { frame: summarize(col(rows, 'totalMs')), swapIn: summarize(col(swapped, 'ensureMs')),
      breakdown: { swappedFrames: swapped.length, ensure: summarize(col(swapped, 'ensureMs')), fetch: summarize(col(swapped, 'fetchMs')), copy: summarize(col(swapped, 'copyMs')),
        otherJs: summarize(swapped.map(other)), submit: summarize(col(swapped, 'submitMs')), write: summarize(col(swapped, 'writeMs')), gpuWait: summarize(col(swapped, 'gpuMs')) },
      means: Object.fromEntries(['ensureMs', 'fetchMs', 'copyMs', 'writeMs', 'submitMs', 'gpuMs', 'totalMs'].map(k => [k, col(rows, k).reduce((a, b) => a + b, 0) / rows.length])),
      swapIns: s.swapIns - before.swapIns, prefetchedChunks: s.prefetchedChunks - before.prefetchedChunks, swapInSegments: s.swapInSegments - before.swapInSegments,
      evictions: s.evictions - before.evictions, uploadBytes: upload.geometryBytes - up, createCalls: upload.createCalls - createBefore, writeCalls: upload.writeCalls - writeBefore,
      lateFrames: late, missedDeadlines, demandChunks: s.demandChunks - before.demandChunks,
      demandHits: s.demandHits - before.demandHits, demandPrefetchHits: s.demandPrefetchHits - before.demandPrefetchHits,
      prefetchedEvictedUnused: s.prefetchedEvictedUnused - before.prefetchedEvictedUnused,
      peakResidentSegments: s.peakResidentSegments, residentSegments: current.residency.residentSegments, longTasks: summarize(longTasks) };
  },
  /** 响应延迟：主进程发真实鼠标移动事件，这里在 pointermove 里改层并等 GPU 完成后回报墙钟。 */
  async armInput({ window, prefetch }) {
    armed = { window, prefetch }; canvas.onpointermove = async event => {
      const arrived = bench.clock(), layer = Math.min(current.header.layerCount - 1, Math.floor(event.clientX / 1600 * current.header.layerCount));
      const r = await applyLayer(armed.window ? Math.max(layer, armed.window - 1) : layer, armed.window, armed.prefetch);
      bench.reply('input', { arrived, done: bench.clock(), layer, ensureMs: r.ensureMs });
    };
    return {};
  },
  async disarmInput() { canvas.onpointermove = null; await current.residency.chain; if (prefetchFailure) throw prefetchFailure; return {}; },
  /** 非背景像素占比（数值检查，不是截图）：渲染后同一任务内把画布拷到 2D 画布读像素。 */
  async coverage() {
    await runtime.render(); const copy = document.createElement('canvas'); copy.width = canvas.width; copy.height = canvas.height;
    const ctx = copy.getContext('2d', { willReadFrequently: true }); ctx.drawImage(canvas, 0, 0);
    const px = ctx.getImageData(0, 0, copy.width, copy.height).data; let hit = 0;
    for (let i = 0; i < px.length; i += 4) if (Math.abs(px[i] - 0x1c) > 3 || Math.abs(px[i + 1] - 0x1f) > 3 || Math.abs(px[i + 2] - 0x26) > 3) hit++;
    return { coverage: hit / (px.length / 4) };
  },
  async setMode({ mode }) { current.setMode(mode); await frame(); return {}; },
  async memory() { return { info: { ...runtime.renderer.info.memory }, upload: { ...upload }, counters: { ...counters } }; }
};

bench.onCommand(async ({ id, name, args }) => {
  try { bench.reply(id, { ok: true, value: await commands[name](args || {}) }); }
  catch (error) { bench.reply(id, { ok: false, error: String(error.stack || error) }); }
});
bench.reply('boot', { ok: true });
