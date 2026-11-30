import { BufferAttribute, InstancedBufferAttribute, InstancedBufferGeometry, Mesh, PerspectiveCamera, Scene, Color, Vector3 } from 'three/webgpu';
import { createSegmentMaterial, createSegmentUniforms } from './segment-material.mjs';
import { counters, planChunks, readHeader, streamChunks } from './preview-source.mjs';
import { Residency } from './residency.mjs';

const CORNERS = new Float32Array([0, -1, 0, 0, 1, 0, 1, -1, 0, 1, 1, 0]);

/** 一个已打开的刀路预览：层表、分块、常驻管理、场景对象与相机。 */
export class ToolpathScene {
  static async open(url, { chunkSegments = 65536, budgetFraction = null } = {}) {
    const header = await readHeader(url), scene = new ToolpathScene(), budgetSegments = budgetFraction ? Math.floor(header.total * budgetFraction) : Infinity;
    Object.assign(scene, { header, chunks: planChunks(header, chunkSegments), meshes: new Map(), scene: new Scene() });
    scene.scene.background = new Color(0x1c1f26);
    scene.uniforms = createSegmentUniforms(header);
    scene.residency = new Residency({ chunks: scene.chunks, budgetSegments,
      load: (from, to, register) => streamChunks(header, scene.chunks, from, to, (chunk, data) => { register(chunk, data); scene.addChunk(chunk, data); }),
      release: chunk => scene.dropChunk(chunk) });
    scene.camera = new PerspectiveCamera(40, 1.6, 1, 1000); scene.camera.up.set(0, 0, 1);
    scene.orbit = { yaw: -0.8, pitch: 0.7 };
    const [x0, y0, z0, x1, y1, z1] = header.bounds; scene.center = new Vector3((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
    scene.radius = Math.hypot(x1 - x0, y1 - y0, z1 - z0) / 2; scene.applyCamera();
    return scene;
  }
  addChunk(chunk, data) {
    const geometry = new InstancedBufferGeometry();
    geometry.setAttribute('position', new BufferAttribute(CORNERS, 3)); geometry.setIndex([0, 1, 2, 2, 1, 3]);
    const attribute = new InstancedBufferAttribute(new Uint32Array(data), 3);
    // 上传后释放 CPU 侧数组，避免 JS 堆里常驻一份（需要时重新流式读取）。
    attribute.onUpload(function () { this.array = null; });
    geometry.setAttribute('seg', attribute); geometry.instanceCount = chunk.count;
    const mesh = new Mesh(geometry, createSegmentMaterial(this.uniforms, chunk.first)); mesh.frustumCulled = false;
    this.meshes.set(chunk.index, mesh); this.scene.add(mesh);
  }
  dropChunk(chunk) {
    const mesh = this.meshes.get(chunk.index); if (!mesh) return;
    this.scene.remove(mesh); mesh.geometry.dispose(); mesh.material.dispose(); this.meshes.delete(chunk.index);
  }
  /** 当前层范围需要的块序号（升序）。 */
  chunksFor(layerMin, layerMax) { return this.chunks.filter(c => c.lastLayer >= layerMin && c.firstLayer <= layerMax).map(c => c.index); }
  /** 只改 uniform 与块可见性；返回需要的块。 */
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
  dispose() { for (const c of [...this.meshes.keys()]) this.dropChunk(this.chunks[c]); this.uniforms.tex.dispose(); }
}
export { counters };
