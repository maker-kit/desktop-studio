import { BufferAttribute, BufferGeometry } from 'three/webgpu';

// Immutable asset identities, not project revisions. Each view retains its own
// key set; disposal of one view cannot evict another view's live geometry.
export class GeometryCache {
  constructor(limitBytes = 256 * 1024 * 1024) {
    this.limitBytes = limitBytes; this.entries = new Map(); this.owners = new Map(); this.bytes = 0;
    this.createdBytes = 0; this.disposedBytes = 0;
  }
  retain(owner, keys) { this.owners.set(owner, new Set(keys)); this.trim(); }
  release(owner) { this.owners.delete(owner); this.trim(true); }
  async get(key, load) {
    let entry = this.entries.get(key);
    if (entry) { entry.used = performance.now(); return entry.pending; }
    entry = { used: performance.now(), bytes: 0 }; this.entries.set(key, entry);
    entry.pending = (async () => {
      const data = await load(), geometry = new BufferGeometry();
      geometry.setAttribute('position', new BufferAttribute(data.positions, 3));
      if (data.indices) { geometry.setIndex(new BufferAttribute(data.indices, 1)); geometry.computeVertexNormals(); }
      geometry.computeBoundingBox(); geometry.computeBoundingSphere();
      const pointChunks = [];
      if (data.points) for (let start = 0; start < data.positions.length; start += 65536 * 3) {
        const chunk = new BufferGeometry().setAttribute('position', new BufferAttribute(data.positions.subarray(start, start + 65536 * 3), 3));
        chunk.computeBoundingBox(); chunk.computeBoundingSphere(); pointChunks.push(chunk);
      }
      const bytes = Object.values(geometry.attributes).reduce((sum, attr) => sum + attr.array.byteLength, geometry.index?.array.byteLength || 0);
      if (this.entries.get(key) !== entry) { geometry.dispose(); for (const chunk of pointChunks) chunk.dispose(); throw new Error('渲染资产归属已释放'); }
      entry.geometry = geometry; entry.pointChunks = pointChunks; entry.bytes = bytes; this.bytes += bytes; this.createdBytes += bytes;
      this.trim();
      if (this.bytes > this.limitBytes) {
        this.remove(key); throw new Error('当前视图几何超出 256 MiB 渲染资源上限');
      }
      return { geometry, pointChunks, points: data.points === true, bytes };
    })().catch(error => { if (this.entries.get(key) === entry) this.remove(key); throw error; });
    return entry.pending;
  }
  remove(key) {
    const entry = this.entries.get(key); if (!entry) return;
    entry.geometry?.dispose(); for (const chunk of entry.pointChunks || []) chunk.dispose(); this.bytes -= entry.bytes; this.disposedBytes += entry.bytes; this.entries.delete(key);
  }
  trim(all = false) {
    const active = new Set([...this.owners.values()].flatMap(keys => [...keys]));
    for (const [key] of [...this.entries].sort((a, b) => a[1].used - b[1].used)) {
      if (!active.has(key) && (all || this.bytes > this.limitBytes)) this.remove(key);
    }
  }
  dispose() { this.owners.clear(); for (const key of this.entries.keys()) this.remove(key); }
}
