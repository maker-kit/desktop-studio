// 源资产的二进制写出。XTSRC 是切片器输入前的"未量化刀路"，只给 producer 读。
import { writeFileSync, openSync, writeSync, closeSync } from 'node:fs';

export const SEGMENT_SOURCE_BYTES = 20;

/** layers: 可迭代的 { z, segments: Float32Array(4n), meta: Uint16Array(n) }（逐层生成逐层写，不整体驻留）；meta = type | width<<3 | speed<<8 */
export function writeToolpathSource(path, layerCount, layers) {
  const fd = openSync(path, 'w');
  const head = Buffer.alloc(16); head.write('XTSR', 0, 'latin1'); head.writeUInt32LE(1, 4); head.writeUInt32LE(layerCount, 8);
  writeSync(fd, head);
  let total = 0;
  for (const layer of layers) {
    const n = layer.meta.length, body = Buffer.alloc(8 + n * SEGMENT_SOURCE_BYTES);
    body.writeFloatLE(layer.z, 0); body.writeUInt32LE(n, 4);
    for (let i = 0; i < n; i++) {
      const o = 8 + i * SEGMENT_SOURCE_BYTES;
      body.writeFloatLE(layer.segments[i * 4], o); body.writeFloatLE(layer.segments[i * 4 + 1], o + 4);
      body.writeFloatLE(layer.segments[i * 4 + 2], o + 8); body.writeFloatLE(layer.segments[i * 4 + 3], o + 12);
      body.writeUInt16LE(layer.meta[i], o + 16);
    }
    writeSync(fd, body); total += n;
  }
  closeSync(fd);
  return total;
}

/** 源点云：count 个 (f32 x, f32 y, f32 z, u32 rgba)。 */
export function writePointSource(path, points) {
  const n = points.length / 4, buffer = Buffer.alloc(16 + n * 16);
  buffer.write('XTPS', 0, 'latin1'); buffer.writeUInt32LE(1, 4); buffer.writeUInt32LE(n, 8);
  for (let i = 0; i < n; i++) {
    const o = 16 + i * 16;
    buffer.writeFloatLE(points[i * 4], o); buffer.writeFloatLE(points[i * 4 + 1], o + 4); buffer.writeFloatLE(points[i * 4 + 2], o + 8);
    buffer.writeUInt32LE(points[i * 4 + 3] >>> 0, o + 12);
  }
  writeFileSync(path, buffer);
  return n;
}

/** 单网格、POSITION(f32 vec3) + 法线 + u32 索引的最小 GLB，足以代表"导入后的消费级模型"。 */
export function writeGlb(path, positions, normals, indices) {
  const pos = Buffer.from(positions.buffer, positions.byteOffset, positions.byteLength);
  const nor = Buffer.from(normals.buffer, normals.byteOffset, normals.byteLength);
  const idx = Buffer.from(indices.buffer, indices.byteOffset, indices.byteLength);
  const bin = Buffer.concat([pos, nor, idx]);
  let min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < positions.length; i += 3) for (let k = 0; k < 3; k++) { min[k] = Math.min(min[k], positions[i + k]); max[k] = Math.max(max[k], positions[i + k]); }
  const json = {
    asset: { version: '2.0', generator: 'xt-line toolpath-preview bench' }, scene: 0, scenes: [{ nodes: [0] }], nodes: [{ mesh: 0 }],
    meshes: [{ primitives: [{ attributes: { POSITION: 0, NORMAL: 1 }, indices: 2, mode: 4 }] }],
    buffers: [{ byteLength: bin.length }],
    bufferViews: [{ buffer: 0, byteOffset: 0, byteLength: pos.length, target: 34962 }, { buffer: 0, byteOffset: pos.length, byteLength: nor.length, target: 34962 },
      { buffer: 0, byteOffset: pos.length + nor.length, byteLength: idx.length, target: 34963 }],
    accessors: [{ bufferView: 0, componentType: 5126, count: positions.length / 3, type: 'VEC3', min, max },
      { bufferView: 1, componentType: 5126, count: normals.length / 3, type: 'VEC3' },
      { bufferView: 2, componentType: 5125, count: indices.length, type: 'SCALAR' }]
  };
  let text = Buffer.from(JSON.stringify(json)); text = Buffer.concat([text, Buffer.alloc((4 - text.length % 4) % 4, 0x20)]);
  const binPad = Buffer.concat([bin, Buffer.alloc((4 - bin.length % 4) % 4)]);
  const head = Buffer.alloc(12); head.write('glTF', 0, 'latin1'); head.writeUInt32LE(2, 4); head.writeUInt32LE(12 + 8 + text.length + 8 + binPad.length, 8);
  const c1 = Buffer.alloc(8); c1.writeUInt32LE(text.length, 0); c1.write('JSON', 4, 'latin1');
  const c2 = Buffer.alloc(8); c2.writeUInt32LE(binPad.length, 0); c2.write('BIN\0', 4, 'latin1');
  writeFileSync(path, Buffer.concat([head, c1, text, c2, binPad]));
}
