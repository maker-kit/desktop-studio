import { Color, OrthographicCamera, Scene } from 'three/webgpu';
import { toolpathPreview } from '../cbor.mjs';
import { PositionBatch } from './batches.mjs';

const colors = { move: 0x8e9aaa, cut: 0xd15a3f, engraveLine: 0x327baf, engraveFill: 0x239986, raster: 0x52545f, router: 0xa457ac };
const identity = workspace => `${workspace?.id}:${workspace?.epoch}:${workspace?.revision}:${workspace?.cam?.id}`;

// Reads the existing formal SDK preview, never derives a machining path.
export class CamView {
  constructor(canvas, { runtime, request, onError }) {
    Object.assign(this, { canvas, runtime, request, onError });
    this.scene = new Scene(); this.camera = new OrthographicCamera(0, 500, 0, 300, .1, 1000); this.camera.position.z = 100;
    this.batches = []; this.view = { scale: 1, x: 0, y: 0 }; this.detach = runtime.attach('cam', this);
    this.listeners = new AbortController(); const signal = this.listeners.signal;
    canvas.addEventListener('pointerdown', event => { if (!this.enabled) return; canvas.setPointerCapture(event.pointerId); this.drag = { x: event.clientX, y: event.clientY, view: { ...this.view } }; }, { signal });
    canvas.addEventListener('pointermove', event => { if (!this.enabled || !this.drag) return; this.view.x = this.drag.view.x + event.clientX - this.drag.x; this.view.y = this.drag.view.y + event.clientY - this.drag.y; this.runtime.invalidate(); }, { signal });
    for (const name of ['pointerup', 'pointercancel']) canvas.addEventListener(name, () => { this.drag = null; }, { signal });
    canvas.addEventListener('wheel', event => {
      if (!this.enabled) return; event.preventDefault();
      const rect = canvas.getBoundingClientRect(), x = event.clientX - rect.left, y = event.clientY - rect.top;
      const next = Math.max(.001, Math.min(1e5, this.view.scale * Math.exp(-event.deltaY * .0015))), factor = next / this.view.scale;
      this.view = { scale: next, x: x - (x - this.view.x) * factor, y: y - (y - this.view.y) * factor }; this.runtime.invalidate();
    }, { passive: false, signal });
    canvas.addEventListener('dblclick', () => { if (this.enabled) this.fit(); }, { signal });
  }
  invalidate(workspace) { this.currentIdentity = identity(workspace); if (this.key && this.key !== this.currentIdentity) { this.clear(); this.enabled = false; } }
  async show(enabled, workspace, fraction = 1) {
    const sequence = this.sequence = (this.sequence || 0) + 1;
    if (!enabled) { this.enabled = false; this.drag = null; delete this.canvas.dataset.camPreview; delete this.canvas.dataset.camFraction; return; }
    const cam = workspace?.cam;
    if (cam?.state !== 'ready' || cam.target === 'glass' || cam.sourceRevision !== workspace.revision) throw new Error('SDK 加工预览已过期');
    if (!Number.isFinite(fraction) || fraction < 0 || fraction > 1) throw new Error('软件路径比例无效');
    const key = identity(workspace);
    if (this.key !== key) {
      const data = toolpathPreview(await this.request('cam.preview', { artifactId: cam.id }), cam.plan);
      if (sequence !== this.sequence || (this.currentIdentity && this.currentIdentity !== key)) return;
      this.clear(); this.key = key; this.bounds = data.bounds;
      const groups = new Map(), styleOf = segment => segment.motion === 'move' ? 'move' : segment.operation;
      for (const segment of data.segments) { const style = styleOf(segment); groups.set(style, (groups.get(style) || 0) + 1); }
      for (const [style, count] of groups) groups.set(style, { positions: new Float32Array(count * 6), order: new Uint32Array(count), offset: 0 });
      for (let i = 0; i < data.segments.length; i++) {
        const segment = data.segments[i], group = groups.get(styleOf(segment)), offset = group.offset++;
        group.order[offset] = i;
        const p = group.positions, start = offset * 6;
        p[start] = segment.from[0]; p[start + 1] = segment.from[1]; p[start + 2] = 0;
        p[start + 3] = segment.to[0]; p[start + 4] = segment.to[1]; p[start + 5] = 0;
      }
      for (const [style, group] of groups) {
        const batch = new PositionBatch(group.positions, { lines: true, color: colors[style], widthPx: style === 'move' ? .7 : 1.3 });
        if (style === 'move') { batch.material.dashed = true; batch.material.dashSize = 3; batch.material.gapSize = 3; for (const object of batch.group.children) object.computeLineDistances(); }
        this.batches.push({ batch, order: group.order }); this.scene.add(batch.group);
      }
      this.count = data.segments.length; this.fit();
    }
    this.enabled = true; const visible = Math.floor(this.count * fraction);
    for (const { batch, order } of this.batches) {
      let lo = 0, hi = order.length;
      while (lo < hi) { const mid = (lo + hi) >>> 1; if (order[mid] < visible) lo = mid + 1; else hi = mid; }
      batch.setCount(lo);
    }
    this.canvas.dataset.camPreview = cam.id; this.canvas.dataset.camFraction = String(fraction); this.runtime.activate('cam');
  }
  resize(width, height) { this.width = width; this.height = height; if (this.needsFit) this.fit(); }
  fit() {
    if (!this.bounds || !this.runtime.width) { this.needsFit = true; return; }
    this.needsFit = false;
    const { min: [minX, minY], max: [maxX, maxY] } = this.bounds, width = this.runtime.width, height = this.runtime.height;
    const scale = Math.max(.001, Math.min((width - 100) / Math.max(.001, maxX - minX), (height - 100) / Math.max(.001, maxY - minY)));
    this.view = { scale, x: width / 2 - (minX + maxX) / 2 * scale, y: height / 2 - (minY + maxY) / 2 * scale }; this.runtime.invalidate();
  }
  beforeRender() {
    const { x, y, scale } = this.view, camera = this.camera;
    camera.left = -x / scale; camera.right = (this.runtime.width - x) / scale;
    camera.top = -y / scale; camera.bottom = (this.runtime.height - y) / scale; camera.updateProjectionMatrix();
    for (const { batch } of this.batches) if (batch.material.dashed) batch.material.dashScale = scale;
    this.scene.background = new Color(document.documentElement.dataset.mode === 'dark' ? 0x1c1f26 : 0xf7f4ee);
  }
  clear() {
    for (const { batch } of this.batches) { this.scene.remove(batch.group); batch.dispose(); } this.batches = []; this.key = '';
    delete this.canvas.dataset.camPreview; delete this.canvas.dataset.camFraction;
  }
  dispose() { this.sequence++; this.listeners.abort(); this.detach(); this.clear(); }
}
