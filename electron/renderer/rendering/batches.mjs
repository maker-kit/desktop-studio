import { BufferAttribute, BufferGeometry, DynamicDrawUsage, Group, Line2NodeMaterial, Points, PointsNodeMaterial } from 'three/webgpu';
import { LineSegments2 } from 'three/addons/lines/webgpu/LineSegments2.js';
import { LineSegmentsGeometry } from 'three/addons/lines/LineSegmentsGeometry.js';

// Display evaluated SDK positions; no curves, triangulation or CAM algorithms.
export class PositionBatch {
  constructor(positions, { lines = false, color = 0x327baf, widthPx = 1.15, chunkSize = 65536, dynamic = false } = {}) {
    const stride = lines ? 6 : 3;
    if (!(positions instanceof Float32Array) || positions.length % stride || !Number.isSafeInteger(chunkSize) || chunkSize < 1)
      throw new Error('渲染批次需要完整 Float32 坐标');
    this.group = new Group(); this.lines = lines; this.count = positions.length / stride; this.chunkSize = chunkSize;
    this.material = lines ? new Line2NodeMaterial({ color, linewidth: widthPx, worldUnits: false, alphaToCoverage: false })
      : new PointsNodeMaterial({ color, size: 1, sizeAttenuation: false });
    for (let start = 0; start < this.count; start += chunkSize) {
      const data = positions.subarray(start * stride, Math.min(this.count, start + chunkSize) * stride);
      let geometry, object;
      if (lines) {
        geometry = new LineSegmentsGeometry().setPositions(data);
        object = new LineSegments2(geometry, this.material);
        if (dynamic) {
          geometry.attributes.instanceStart.data.setUsage(DynamicDrawUsage);
          object.frustumCulled = false;
        }
      }
      else { geometry = new BufferGeometry().setAttribute('position', new BufferAttribute(data, 3)); geometry.computeBoundingBox(); geometry.computeBoundingSphere(); object = new Points(geometry, this.material); }
      this.group.add(object);
    }
  }
  setMatrix(matrix) { this.group.matrixAutoUpdate = false; this.group.matrix.fromArray(matrix); this.group.matrixWorldNeedsUpdate = true; }
  setFraction(value) {
    if (!Number.isFinite(value) || value < 0 || value > 1) throw new Error('显示比例无效');
    this.setCount(Math.floor(this.count * value));
  }
  setCount(count) {
    let remaining = Math.max(0, Math.min(this.count, count));
    for (const object of this.group.children) {
      const count = Math.max(0, Math.min(this.chunkSize, remaining)); object.visible = count > 0;
      if (this.lines) object.geometry.instanceCount = count;
      else object.geometry.setDrawRange(0, count);
      remaining -= count;
    }
  }
  copyLines(positions) {
    this.setCount(positions.length / 6);
    let offset = 0;
    for (const object of this.group.children) {
      if (!object.visible) break;
      const attribute = object.geometry.attributes.instanceStart.data;
      const length = object.geometry.instanceCount * 6;
      attribute.array.set(positions.subarray(offset, offset + length));
      attribute.clearUpdateRanges();
      attribute.addUpdateRange(0, length);
      attribute.needsUpdate = true;
      offset += length;
    }
  }
  update(index, coordinates) {
    const stride = this.lines ? 6 : 3;
    if (!Number.isInteger(index) || index < 0 || index >= this.count || coordinates.length !== stride || coordinates.some(n => !Number.isFinite(n))) throw new Error('批次修改坐标无效');
    const object = this.group.children[Math.floor(index / this.chunkSize)], local = index % this.chunkSize;
    const attribute = this.lines ? object.geometry.attributes.instanceStart.data : object.geometry.attributes.position;
    attribute.array.set(coordinates, local * stride); attribute.addUpdateRange(local * stride, stride); attribute.needsUpdate = true;
    object.geometry.computeBoundingBox(); object.geometry.computeBoundingSphere();
  }
  dispose() { for (const object of this.group.children) object.geometry.dispose(); this.material.dispose(); this.group.clear(); }
}
