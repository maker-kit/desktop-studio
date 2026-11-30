'use strict';
module.exports = window => window.webContents.executeJavaScript(`(${renderProbe})()`);

async function renderProbe() {
  const THREE = await import('three/webgpu');
  const { RenderRuntime } = await import('cavo://desktop/rendering/runtime.mjs');
  const { PositionBatch } = await import('cavo://desktop/rendering/batches.mjs');
  const check = (condition, message) => { if (!condition) throw new Error(message); };
  const wait = async predicate => { const end = performance.now() + 15000; while (performance.now() < end) { if (predicate()) return; await new Promise(r => setTimeout(r, 20)); } throw new Error('render state timeout'); };
  const canvasFor = () => { const canvas = document.createElement('canvas'); canvas.style.cssText = 'width:800px;height:600px;position:fixed;left:0;top:0'; document.body.append(canvas); return canvas; };
  const records = [], errors = [];
  const measure = async forceWebGL => {
    const canvas = canvasFor(), runtime = new RenderRuntime(canvas, { forceWebGL, onError: e => errors.push(e.message) });
    try {
      await runtime.ready;
      const renderer = runtime.renderer, scene = new THREE.Scene(); scene.background = new THREE.Color(0xf7f4ee);
      const camera = new THREE.OrthographicCamera(0, 1024, 0, 1024, .1, 100); camera.position.z = 10; camera.updateProjectionMatrix();
      runtime.attach('benchmark', { scene, camera }); runtime.activate('benchmark');
      await runtime.render(); await runtime.settled();
      // Backend API instrumentation counts actual buffer traffic, separately
      // from uniforms. No pixels, screenshots, shader or compute substitute.
      const upload = { geometryBytes: 0, allBytes: 0 }, restore = [];
      const wrap = (object, name, count) => { const original = object[name]; object[name] = function (...args) { count(...args); return original.apply(this, args); }; restore.push(() => { object[name] = original; }); };
      if (runtime.backend === 'webgpu') {
        wrap(renderer.backend.device, 'createBuffer', description => {
          if (description.mappedAtCreation) { upload.allBytes += description.size; if (description.usage & (GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX)) upload.geometryBytes += description.size; }
        });
        wrap(renderer.backend.device.queue, 'writeBuffer', (buffer, _offset, data, dataOffset = 0, size) => {
          const bytes = size === undefined ? data.byteLength - dataOffset * (data.BYTES_PER_ELEMENT || 1) : size * (data.BYTES_PER_ELEMENT || 1);
          upload.allBytes += bytes; if (buffer.usage & (GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX)) upload.geometryBytes += bytes;
        });
      } else {
        const gl = renderer.backend.gl;
        wrap(gl, 'bufferData', (target, data) => { const bytes = typeof data === 'number' ? data : data?.byteLength || 0; upload.allBytes += bytes; if (target === gl.ARRAY_BUFFER || target === gl.ELEMENT_ARRAY_BUFFER) upload.geometryBytes += bytes; });
        wrap(gl, 'bufferSubData', (target, _offset, data, srcOffset = 0, length) => { const bytes = (length || data.length - srcOffset) * (data.BYTES_PER_ELEMENT || 1); upload.allBytes += bytes; if (target === gl.ARRAY_BUFFER || target === gl.ELEMENT_ARRAY_BUFFER) upload.geometryBytes += bytes; });
      }
      const percentile = (values, p) => [...values].sort((a, b) => a - b)[Math.min(values.length - 1, Math.floor(values.length * p))];
      try {
        for (const lines of [true, false]) {
          const count = 1_000_000, stride = lines ? 6 : 3, data = new Float32Array(count * stride);
          for (let i = 0; i < count; i++) { const x = i % 1000 + 10, y = Math.floor(i / 1000) + 10; data.set(lines ? [x, y, 0, x + .7, y + .5, 0] : [x, y, (i % 17) * .01], i * stride); }
          const baseline = renderer.info.memory.total, batch = new PositionBatch(data, { lines }); scene.add(batch.group);
          const before = upload.geometryBytes, start = performance.now(); await runtime.render(); await runtime.settled();
          const firstUploadMs = performance.now() - start, firstUploadBytes = upload.geometryBytes - before;
          for (let i = 0; i < 15; i++) { await runtime.render(); await runtime.settled(); }
          const submission = [], completion = [], cadence = []; let previous;
          for (let i = 0; i < 60; i++) {
            const timestamp = await new Promise(requestAnimationFrame); if (previous) cadence.push(timestamp - previous); previous = timestamp;
            camera.position.x = Math.sin(i / 10) * 2; camera.updateMatrixWorld();
            const begin = performance.now(); await runtime.render(); const submitted = performance.now(); await runtime.settled();
            submission.push(submitted - begin); completion.push(performance.now() - begin);
          }
          const beforeCamera = upload.geometryBytes; camera.position.x += 1; batch.material.color.set(0x52a4cf); await runtime.render(); await runtime.settled();
          const cameraAndMaterialUploadBytes = upload.geometryBytes - beforeCamera;
          const beforeEdit = upload.geometryBytes; batch.update(0, lines ? [10, 10, 0, 10.9, 10.8, 0] : [10, 10, .2]); await runtime.render(); await runtime.settled();
          const singlePrimitiveUploadBytes = upload.geometryBytes - beforeEdit;
          const memoryLive = renderer.info.memory.total, drawCalls = runtime.lastDrawCalls, chunks = batch.group.children.length;
          scene.remove(batch.group); batch.dispose(); await runtime.render(); await runtime.settled();
          const adapter = renderer.backend.device?.adapterInfo;
          records.push({ backend: runtime.backend, adapter: adapter ? { vendor: adapter.vendor, architecture: adapter.architecture, device: adapter.device, description: adapter.description } : renderer.backend.gl.getParameter(renderer.backend.gl.getExtension('WEBGL_debug_renderer_info')?.UNMASKED_RENDERER_WEBGL || renderer.backend.gl.RENDERER), mode: lines ? 'million-segments' : 'million-points', primitiveCount: count, chunks, drawCalls,
            firstUploadMs, firstUploadBytes, cameraAndMaterialUploadBytes, singlePrimitiveUploadBytes,
            submissionP50Ms: percentile(submission, .5), submissionP95Ms: percentile(submission, .95),
            completionP50Ms: percentile(completion, .5), completionP95Ms: percentile(completion, .95),
            offscreenRafP50Ms: percentile(cadence, .5), offscreenRafP95Ms: percentile(cadence, .95), memoryBaselineBytes: baseline, memoryLiveBytes: memoryLive,
            memoryAfterReleaseBytes: renderer.info.memory.total, cpuSourceBytes: data.byteLength });
          check(chunks === 16 && drawCalls >= 16 && drawCalls <= 18, 'primitive-per-object regression'); check(cameraAndMaterialUploadBytes === 0, 'view-only geometry upload');
          check(firstUploadBytes >= data.byteLength, 'first upload instrumentation missed geometry buffers');
          check(singlePrimitiveUploadBytes <= stride * 4 && singlePrimitiveUploadBytes > 0, 'single edit reuploaded batch');
        }
        const retained = new PositionBatch(new Float32Array([1, 1, 0, 2, 2, 0])); scene.add(retained.group);
        await runtime.render(); await runtime.settled();
        const generation = runtime.generation;
        if (runtime.backend === 'webgl2') {
          const extension = renderer.backend.gl.getExtension('WEBGL_lose_context');
          check(extension, 'context loss extension unavailable'); extension.loseContext(); await wait(() => runtime.lost);
          extension.restoreContext(); await wait(() => runtime.generation > generation); await runtime.render();
          check(runtime.backend === 'webgl2', 'restored backend differs');
        } else { renderer.backend.device.destroy(); await wait(() => runtime.generation > generation); }
        await runtime.render(); await runtime.settled(); check(runtime.lastDrawCalls >= 1, 'retained geometry did not rebuild after loss');
        scene.remove(retained.group); retained.dispose();
      } finally { for (const reset of restore) reset(); }
      return { backend: runtime.backend, generation: runtime.generation };
    } finally { await runtime.dispose(); canvas.remove(); }
  };
  const preferred = await measure(false), fallback = preferred.backend === 'webgl2' ? preferred : await measure(true);
  // Exercise genuine backend.init rejection via the browser adapter boundary.
  let rejectedInitFallback;
  if (navigator.gpu) {
    const gpu = navigator.gpu, original = gpu.requestAdapter;
    gpu.requestAdapter = async () => { throw new Error('isolated adapter initialization failure'); };
    const canvas = canvasFor(), runtime = new RenderRuntime(canvas, { onError: e => errors.push(e.message) });
    try { await runtime.ready; rejectedInitFallback = runtime.backend; check(runtime.backend === 'webgl2', 'failed WebGPU init did not fall back'); }
    finally { gpu.requestAdapter = original; await runtime.dispose(); canvas.remove(); }
  }
  check(errors.length === 0, errors.join('; '));
  return { threeRevision: THREE.REVISION, preferred, fallback, rejectedInitFallback, records,
    viewportCss: [800, 600], dpr: Math.min(devicePixelRatio, 2), userAgent: navigator.userAgent,
    method: 'hidden offscreen; 15 warmup + 60 rAF samples; submission and GPU completion fence separate; not visible FPS', windowsVerified: false };
}
