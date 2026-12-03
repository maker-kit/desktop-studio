import { BufferGeometry, Color, Float32BufferAttribute, LineBasicNodeMaterial, LineSegments } from 'three/webgpu';
import { PositionBatch } from './batches.mjs';

const styles = { travel: { color: 0x8e9aaa, widthPx: .6 }, custom: { color: 0x8e9aaa, widthPx: .6 }, toolchange: { color: 0xd13fd1, widthPx: 5 } };

// Print bed, filament colours and the layer preview inside the 3D view. The
// preview only displays positions parsed from the job's own G-code.
export class FdmOverlay {
  constructor(scene, canvas) { this.scene = scene; this.canvas = canvas; this.colors = new Map(); this.batches = []; }
  update(fdm) {
    this.colors = new Map((fdm?.parts || []).map(part => [part.nodeId, part.slot !== null ? fdm.slots[part.slot].color : part.color]).filter(([, color]) => color)
      .map(([id, color]) => [id, new Color(color)]));
    const key = fdm ? fdm.printer.bedMm.join('x') : '';
    if (key !== this.bedKey) {
      this.bedKey = key;
      if (this.bed) { this.scene.remove(this.bed); this.bed.geometry.dispose(); this.bed.material.dispose(); this.bed = null; }
      if (fdm) {
        const [width, depth] = fdm.printer.bedMm, lines = [];
        for (let x = 0; x <= width; x += 30) lines.push(x, 0, 0, x, depth, 0);
        for (let y = 0; y <= depth; y += 30) lines.push(0, y, 0, width, y, 0);
        this.bed = new LineSegments(new BufferGeometry().setAttribute('position', new Float32BufferAttribute(lines, 3)), new LineBasicNodeMaterial({ color: 0x8a94a3, transparent: true, opacity: .55 }));
        this.scene.add(this.bed);
      }
    }
    if (this.jobId && (fdm?.job?.id !== this.jobId || fdm.job.stale)) this.hide();
  }
  get previewing() { return Boolean(this.jobId); }
  show(job, data, slots, show = {}) {
    this.hide(); this.jobId = job.id; this.layers = data.layers;
    for (const group of data.groups) {
      const style = group.tool !== null ? { color: new Color(slots[group.tool]?.color || '#888888').getHex(), widthPx: 1.6 } : styles[group.kind];
      const batch = new PositionBatch(group.positions, { lines: true, ...style });
      this.batches.push({ batch, style, ...group }); this.scene.add(batch.group);
    }
    this.canvas.dataset.fdmPreview = job.id; this.layer(data.layers, show);
  }
  layer(index, show, mode = 'cumulative') {
    if (!this.jobId) return;
    const layer = Math.max(1, Math.min(this.layers, Math.round(index))); let visible = 0;
    for (const group of this.batches) {
      const { batch, kind, layerEnds, positions, style } = group;
      const single = mode === 'single';
      const start = single && layer > 1 ? layerEnds[layer - 2] : 0;
      const end = layerEnds[layer - 1];
      const count = show[kind] ? end - start : 0;
      batch.setCount(single ? 0 : count);
      if (single && count > 0) {
        if (!group.singleBatch) {
          let capacity = 0;
          for (let i = 0; i < layerEnds.length; i++)
            capacity = Math.max(capacity, layerEnds[i] - (layerEnds[i - 1] ?? 0));
          group.singleBatch = new PositionBatch(new Float32Array(capacity * 6), { lines: true, dynamic: true, ...style });
          this.scene.add(group.singleBatch.group);
        }
        if (group.singleLayer !== layer) {
          group.singleBatch.copyLines(positions.subarray(start * 6, end * 6));
          group.singleLayer = layer;
        }
      }
      if (group.singleBatch) group.singleBatch.group.visible = single && count > 0;
      if (kind === 'extrude') visible += count;
    }
    this.canvas.dataset.fdmLayer = String(layer); this.canvas.dataset.fdmExtrusions = String(visible);
  }
  hide() {
    for (const { batch, singleBatch } of this.batches) {
      this.scene.remove(batch.group); batch.dispose();
      if (singleBatch) { this.scene.remove(singleBatch.group); singleBatch.dispose(); }
    }
    this.batches = []; this.jobId = null;
    delete this.canvas.dataset.fdmPreview; delete this.canvas.dataset.fdmLayer; delete this.canvas.dataset.fdmExtrusions;
  }
  dispose() { this.hide(); this.update(null); }
}
