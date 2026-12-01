import { BufferAttribute, InstancedBufferAttribute, InstancedBufferGeometry, Mesh, PerspectiveCamera, Scene, Color, Vector3 } from 'three/webgpu';
import { uniform } from 'three/tsl';
import { createSegmentMaterial, createSegmentUniforms } from './segment-material.mjs';
import { counters, planChunks, readHeader, streamChunks } from './preview-source.mjs';
import { Residency } from './residency.mjs';

const CORNERS = new Float32Array([0, -1, 0, 0, 1, 0, 1, -1, 0, 1, 1, 0]);

/**
 * 一个已打开的刀路预览：层表、分块、常驻管理、场景对象与相机。
 * opt.pool：预分配固定数量的 GPU 缓冲槽（每槽一个 mesh/几何/材质），换入只覆写槽，不再 create 几何、材质、缓冲。
 * opt.reuse（需 pool）：流读取直接写进槽的 CPU 数组，不为每块新建 ArrayBuffer，也省掉再复制一次。
 */
export class ToolpathScene {
  static async open(url, { chunkSegments = 65536, budgetFraction = null, opt = {} } = {}) {
    const header = await readHeader(url), scene = new ToolpathScene();
    // 预算至少容纳 3 个块，否则一个窗口跨两块就放不下（只在 1,048,576 档会触发）。
    const budgetSegments = budgetFraction ? Math.max(Math.floor(header.total * budgetFraction), 3 * chunkSegments) : Infinity;
    Object.assign(scene, { header, chunks: planChunks(header, chunkSegments), meshes: new Map(), scene: new Scene(), opt, chunkSegments, budgetSegments });
    scene.scene.background = new Color(0x1c1f26);
    scene.uniforms = createSegmentUniforms(header);
    if (opt.pool) scene.createPool();
    scene.residency = new Residency({ chunks: scene.chunks, budgetSegments,
      load: (from, to, register) => streamChunks(header, scene.chunks, from, to,
        (chunk, data) => { register(chunk, data); scene.addChunk(chunk, data); }, opt.pool && opt.reuse ? chunk => scene.acquire(chunk).bytes : null),
      release: chunk => scene.dropChunk(chunk) });
    scene.camera = new PerspectiveCamera(40, 1.6, 1, 1000); scene.camera.up.set(0, 0, 1);
    scene.orbit = { yaw: -0.8, pitch: 0.7 };
    const [x0, y0, z0, x1, y1, z1] = header.bounds; scene.center = new Vector3((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
    scene.radius = Math.hypot(x1 - x0, y1 - y0, z1 - z0) / 2; scene.applyCamera();
    return scene;
  }
  makeMesh(base, array) {
    const geometry = new InstancedBufferGeometry();
    geometry.setAttribute('position', new BufferAttribute(CORNERS, 3)); geometry.setIndex([0, 1, 2, 2, 1, 3]);
    const attribute = new InstancedBufferAttribute(array, 3); geometry.setAttribute('seg', attribute);
    const baseUniform = uniform(base), mesh = new Mesh(geometry, createSegmentMaterial(this.uniforms, baseUniform)); mesh.frustumCulled = false;
    return { mesh, geometry, attribute, baseUniform };
  }
  /** 槽数 = 预算内最多能同时常驻的块数（取最小的若干块装满预算），槽容量 = 块大小上限。 */
  createPool() {
    const counts = this.chunks.map(c => c.count).sort((a, b) => a - b); let used = 0, slots = 0;
    for (const n of counts) { if (used + n > this.budgetSegments) break; used += n; slots++; }
    const capacity = Math.max(...this.chunks.map(c => c.count));
    this.pool = { free: [], bySlot: new Map(), capacity };
    for (let i = 0; i < slots; i++) {
      const slot = { id: i, ...this.makeMesh(0, new Uint32Array(capacity * 3)), chunk: -1 };
      slot.bytes = new Uint8Array(slot.attribute.array.buffer); slot.mesh.visible = false; this.scene.add(slot.mesh); this.pool.free.push(slot);
    }
  }
  acquire(chunk) {
    const slot = this.pool.free.pop(); if (!slot) throw new Error('GPU 缓冲槽用尽');
    slot.chunk = chunk.index; this.pool.bySlot.set(chunk.index, slot); // meshes 登记推迟到数据写完（addChunk），预取进行中的槽不会被画出
    return { ...slot, bytes: new Uint8Array(slot.attribute.array.buffer, 0, chunk.count * 12) };
  }
  addChunk(chunk, data) {
    if (this.opt.pool) {
      const slot = this.pool.bySlot.get(chunk.index) || (this.acquire(chunk), this.pool.bySlot.get(chunk.index));
      if (data) slot.attribute.array.set(new Uint32Array(data)); // 仅 pool 未开 reuse 时：新建的 ArrayBuffer 再复制进槽
      slot.attribute.clearUpdateRanges(); slot.attribute.addUpdateRange(0, chunk.count * 3); slot.attribute.needsUpdate = true;
      slot.geometry.instanceCount = chunk.count; slot.baseUniform.value = chunk.first; slot.mesh.visible = false; this.meshes.set(chunk.index, slot.mesh); return; // 可见性由 setRange 决定
    }
    const geometry = new InstancedBufferGeometry();
    geometry.setAttribute('position', new BufferAttribute(CORNERS, 3)); geometry.setIndex([0, 1, 2, 2, 1, 3]);
    const attribute = new InstancedBufferAttribute(new Uint32Array(data), 3);
    // 上传后释放 CPU 侧数组，避免 JS 堆里常驻一份（需要时重新流式读取）。
    attribute.onUpload(function () { this.array = null; });
    geometry.setAttribute('seg', attribute); geometry.instanceCount = chunk.count;
    const mesh = new Mesh(geometry, createSegmentMaterial(this.uniforms, uniform(chunk.first))); mesh.frustumCulled = false;
    this.meshes.set(chunk.index, mesh); this.scene.add(mesh);
  }
  dropChunk(chunk) {
    if (this.opt.pool) { const slot = this.pool.bySlot.get(chunk.index); if (!slot) return; slot.mesh.visible = false; slot.chunk = -1; this.pool.bySlot.delete(chunk.index); this.pool.free.push(slot); this.meshes.delete(chunk.index); return; }
    const mesh = this.meshes.get(chunk.index); if (!mesh) return;
    this.scene.remove(mesh); mesh.geometry.dispose(); mesh.material.dispose(); this.meshes.delete(chunk.index);
  }
  /** 当前层范围需要的块序号（升序）。 */
  chunksFor(layerMin, layerMax) { return this.chunks.filter(c => c.lastLayer >= layerMin && c.firstLayer <= layerMax).map(c => c.index); }
  /** 只改 uniform 与块可见性。 */
  setRange(layerMin, layerMax) {
    const u = this.uniforms; u.layerMin.value = layerMin; u.layerMax.value = layerMax;
    for (const [i, mesh] of this.meshes) mesh.visible = this.chunks[i].lastLayer >= layerMin && this.chunks[i].firstLayer <= layerMax;
  }
  setProgress(count) { this.uniforms.progress.value = count; }
  setMode(mode) { this.uniforms.mode.value = mode; }
  rotate(yaw, pitch) { this.orbit.yaw = yaw; if (pitch !== undefined) this.orbit.pitch = pitch; this.applyCamera(); }
  applyCamera() {
    const { yaw, pitch } = this.orbit, d = this.radius * 2.6, c = this.center;
    this.camera.position.set(c.x + d * Math.cos(pitch) * Math.cos(yaw), c.y + d * Math.cos(pitch) * Math.sin(yaw), c.z + d * Math.sin(pitch));
    this.camera.near = d * 0.05; this.camera.far = d * 3; this.camera.lookAt(c); this.camera.updateProjectionMatrix(); this.camera.updateMatrixWorld();
  }
  dispose() {
    if (this.opt.pool) { for (const slot of [...this.pool.free, ...this.pool.bySlot.values()]) { this.scene.remove(slot.mesh); slot.geometry.dispose(); slot.mesh.material.dispose(); } }
    else for (const c of [...this.meshes.keys()]) this.dropChunk(this.chunks[c]);
    this.uniforms.tex.dispose();
  }
}
export { counters };
