import { WebGPURenderer, SRGBColorSpace, NoToneMapping, UnsignedByteType } from 'three/webgpu';

// Browser-only: no IPC, filesystem, project writes or backend-specific shaders.
// One runtime owns one canvas/context; views own their scenes and cameras.
export class RenderRuntime {
  constructor(canvas, { forceWebGL = false, onError = console.error } = {}) {
    Object.assign(this, { canvas, forceWebGL, onError });
    this.views = new Map(); this.frames = 0; this.generation = 0;
    this.restored = () => this.rebuild();
    canvas.addEventListener('webglcontextrestored', this.restored);
    this.observer = new ResizeObserver(() => this.resize()); this.observer.observe(canvas);
    this.ready = this.initialize();
  }
  async initialize() {
    const renderer = new WebGPURenderer({ canvas: this.canvas, antialias: true, alpha: false, outputBufferType: UnsignedByteType, forceWebGL: this.forceWebGL });
    this.renderer = renderer;
    renderer.onDeviceLost = info => {
      if (this.disposed || renderer !== this.renderer) return;
      this.lost = true; this.canvas.dataset.renderState = 'lost';
      if (info.api === 'WebGPU') this.rebuild();
    };
    renderer.onError = info => this.onError(new Error(`${info.api}: ${info.message || info.type}`));
    await renderer.init();
    if (this.disposed) { await renderer.dispose(); return; }
    renderer.outputColorSpace = SRGBColorSpace; renderer.toneMapping = NoToneMapping;
    this.backend = renderer.backend.isWebGPUBackend ? 'webgpu' : 'webgl2';
    if (renderer.backend.device) renderer.backend.device.lost.then(() => {
      if (this.disposed || renderer !== this.renderer || this.rebuilding) return;
      this.lost = true; this.rebuild();
    });
    this.canvas.dataset.renderBackend = this.backend; this.canvas.dataset.renderState = 'ready';
    this.lost = false; this.generation++; this.resize(); this.invalidate();
    return this;
  }
  async rebuild() {
    if (this.rebuilding || this.disposed) return;
    this.rebuilding = true;
    try { await this.renderer.dispose(); this.ready = this.initialize(); await this.ready; }
    catch (error) { this.onError(error); }
    finally { this.rebuilding = false; }
  }
  attach(id, view) { this.views.set(id, view); return () => { this.views.delete(id); if (this.active === id) this.activate(null); }; }
  activate(id) { this.active = id; this.resize(); this.invalidate(); }
  resize() {
    if (!this.backend || this.disposed || this.lost) return;
    const rect = this.canvas.getBoundingClientRect();
    if (rect.width < 1 || rect.height < 1) return;
    this.width = rect.width; this.height = rect.height;
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.setSize(rect.width, rect.height, false);
    for (const view of this.views.values()) view.resize?.(rect.width, rect.height);
    this.invalidate();
  }
  invalidate() {
    if (this.scheduled || this.disposed) return;
    this.scheduled = requestAnimationFrame(() => { this.scheduled = 0; this.render().catch(this.onError); });
  }
  async render() {
    await this.ready;
    const view = this.views.get(this.active);
    if (!view || this.disposed || this.lost || this.canvas.hidden || !this.width) return;
    view.beforeRender?.();
    const start = performance.now();
    const beforeDraws = this.renderer.info.render.drawCalls;
    this.renderer.render(view.scene, view.camera);
    this.lastSubmissionMs = performance.now() - start; this.lastDrawCalls = this.renderer.info.render.drawCalls - beforeDraws; this.frames++;
    view.afterRender?.();
  }
  async settled() {
    if (this.backend === 'webgpu') await this.renderer.backend.device.queue.onSubmittedWorkDone();
    else {
      const gl = this.renderer.backend.gl, sync = gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE, 0), deadline = performance.now() + 15000;
      gl.flush();
      try {
        for (;;) {
          const status = gl.clientWaitSync(sync, 0, 0);
          if (status === gl.ALREADY_SIGNALED || status === gl.CONDITION_SATISFIED) return;
          if (status === gl.WAIT_FAILED || performance.now() > deadline) throw new Error('GPU 完成等待失败');
          await new Promise(resolve => setTimeout(resolve, 1));
        }
      } finally { gl.deleteSync(sync); }
    }
  }
  diagnostics() {
    return { backend: this.backend, generation: this.generation, frames: this.frames, submissionMs: this.lastSubmissionMs,
      drawCalls: this.lastDrawCalls, memory: { ...this.renderer?.info.memory } };
  }
  async dispose() {
    this.disposed = true; cancelAnimationFrame(this.scheduled); this.observer.disconnect();
    this.canvas.removeEventListener('webglcontextrestored', this.restored); this.views.clear();
    await this.ready.catch(() => {}); this.geometries?.dispose(); await this.renderer.dispose();
  }
}
