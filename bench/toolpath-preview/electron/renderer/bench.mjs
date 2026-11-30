// renderer 侧驱动：执行主进程下发的命令，测"数据到 GPU"与交互帧。不含任何业务逻辑。
import { RenderRuntime } from 'cavo://bench/rendering/runtime.mjs';
import { ToolpathScene, counters } from 'cavo://bench/app/toolpath-scene.mjs';
import { summarize } from 'cavo://bench/app/stats.mjs';

const canvas = document.getElementById('view'), forceWebGL = new URLSearchParams(location.search).get('backend') === 'webgl2';
const runtime = new RenderRuntime(canvas, { forceWebGL, onError: e => console.error(e.message) });
const upload = { geometryBytes: 0, allBytes: 0 }, now = () => performance.now();
let current = null, armed = null;

function installUploadCounters() {
  const wrap = (object, name, count) => { const original = object[name]; object[name] = function (...args) { count(...args); return original.apply(this, args); }; };
  if (runtime.backend === 'webgpu') {
    const device = runtime.renderer.backend.device;
    wrap(device, 'createBuffer', d => { if (d.mappedAtCreation) { upload.allBytes += d.size; if (d.usage & (GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX)) upload.geometryBytes += d.size; } });
    wrap(device.queue, 'writeBuffer', (buffer, _o, data, dataOffset = 0, size) => {
      const bytes = size === undefined ? data.byteLength - dataOffset * (data.BYTES_PER_ELEMENT || 1) : size * (data.BYTES_PER_ELEMENT || 1);
      upload.allBytes += bytes; if (buffer.usage & (GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX)) upload.geometryBytes += bytes;
    });
  } else {
    const gl = runtime.renderer.backend.gl;
    wrap(gl, 'bufferData', (target, data) => { const b = typeof data === 'number' ? data : data?.byteLength || 0; upload.allBytes += b; if (target === gl.ARRAY_BUFFER || target === gl.ELEMENT_ARRAY_BUFFER) upload.geometryBytes += b; });
    wrap(gl, 'bufferSubData', (target, _o, data, srcOffset = 0, length) => { const b = (length || data.length - srcOffset) * (data.BYTES_PER_ELEMENT || 1); upload.allBytes += b; if (target === gl.ARRAY_BUFFER || target === gl.ELEMENT_ARRAY_BUFFER) upload.geometryBytes += b; });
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

async function applyLayer(layer, window) {
  const layerMin = window ? Math.max(0, layer - window + 1) : 0, start = now(), swapsBefore = current.residency.stats.swapIns;
  if (window) await current.residency.ensure(current.chunksFor(layerMin, layer));
  const ensureMs = now() - start, swapped = current.residency.stats.swapIns > swapsBefore; current.setRange(layerMin, layer);
  const f = await frame();
  return { ensureMs, swapped, submitMs: f.submitMs, totalMs: now() - start };
}
/** 滑块位置：以每帧 step 层的速度在 [lo, n-1] 之间往返。 */
const triangle = (i, step, lo, n) => { const span = n - 1 - lo, period = 2 * span, p = (i * step) % period; return lo + (p <= span ? p : period - p); };
const longTasks = []; try { new PerformanceObserver(list => { for (const e of list.getEntries()) longTasks.push(e.duration); }).observe({ type: 'longtask', buffered: true }); } catch {}

const commands = {
  async init() {
    await runtime.ready; installUploadCounters();
    const adapter = runtime.renderer.backend.device?.adapterInfo, gl = runtime.renderer.backend.gl;
    return { backend: runtime.backend, dpr: devicePixelRatio, canvas: [canvas.width, canvas.height], userAgent: navigator.userAgent,
      adapter: adapter ? { vendor: adapter.vendor, architecture: adapter.architecture, description: adapter.description }
        : { renderer: gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info')?.UNMASKED_RENDERER_WEBGL || gl.RENDERER) } };
  },
  /** 加载：t0 为"切片结果就绪"墙钟；返回到首帧 GPU 完成的各阶段。budget 非空时只载入第一个窗口。 */
  async load({ url, t0, chunkSegments, budgetFraction, window }) {
    const received = bench.clock(), before = { ...counters }, beforeUpload = { ...upload };
    current = await ToolpathScene.open(url, { chunkSegments, budgetFraction });
    runtime.attach('view', current); runtime.activate('view');
    const wanted = window ? current.chunksFor(0, window - 1) : current.chunks.map(c => c.index);
    await current.residency.ensure(wanted); const loaded = bench.clock();
    current.setRange(0, window ? window - 1 : current.header.layerCount - 1);
    await frame(); const first = bench.clock();
    return { t0ToCommandMs: received - t0, commandToLoadedMs: loaded - received, loadedToFirstFrameMs: first - loaded, t0ToFirstFrameMs: first - t0,
      segments: current.header.total, chunks: current.chunks.length, residentSegments: current.residency.residentSegments,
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
  async sliderSwap({ frames, window, step }) {
    const n = current.header.layerCount, total = [], swapIn = [], before = { ...current.residency.stats }, up = upload.geometryBytes; longTasks.length = 0;
    for (let i = 0; i < frames; i++) {
      const r = await applyLayer(triangle(i, step, window - 1, n), window); total.push(r.totalMs); if (r.swapped) swapIn.push(r.ensureMs);
    }
    const s = current.residency.stats;
    return { frame: summarize(total), swapIn: summarize(swapIn), swapIns: s.swapIns - before.swapIns, swapInSegments: s.swapInSegments - before.swapInSegments,
      evictions: s.evictions - before.evictions, uploadBytes: upload.geometryBytes - up, residentSegments: current.residency.residentSegments, longTasks: summarize(longTasks) };
  },
  /** 响应延迟：主进程发真实鼠标移动事件，这里在 pointermove 里改层并等 GPU 完成后回报墙钟。 */
  async armInput({ window }) {
    armed = { window }; canvas.onpointermove = async event => {
      const arrived = bench.clock(), layer = Math.min(current.header.layerCount - 1, Math.floor(event.clientX / 1600 * current.header.layerCount));
      const r = await applyLayer(armed.window ? Math.max(layer, armed.window - 1) : layer, armed.window);
      bench.reply('input', { arrived, done: bench.clock(), layer, ensureMs: r.ensureMs });
    };
    return {};
  },
  async disarmInput() { canvas.onpointermove = null; return {}; },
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
