// Small embedded test asset; geometry is always interpreted by the real SDK.
export function modelFixture({ appearance = false } = {}) {
  const bin = Buffer.alloc(44), positions = [0,0,0, .01,0,0, 0,.02,.03];
  positions.forEach((n, i) => bin.writeFloatLE(n, i * 4)); [0,1,2].forEach((n, i) => bin.writeUInt16LE(n, 36 + i * 2));
  const scene = { asset: { version: '2.0' }, buffers: [{ byteLength: bin.length }],
    bufferViews: [{ buffer: 0, byteOffset: 0, byteLength: 36, target: 34962 }, { buffer: 0, byteOffset: 36, byteLength: 6, target: 34963 }],
    accessors: [{ bufferView: 0, componentType: 5126, count: 3, type: 'VEC3' }, { bufferView: 1, componentType: 5123, count: 3, type: 'SCALAR' }],
    meshes: [{ name: 'Fixture triangle', primitives: [{ attributes: { POSITION: 0 }, indices: 1, mode: 4, ...(appearance ? { material: 0 } : {}) }] }],
    nodes: [{ name: 'Fixture assembly', children: [1,2] }, { name: 'Fixture mirrored', mesh: 0, scale: [-1,1,1] }, { name: 'Fixture instance', mesh: 0, translation: [.03,0,0] }],
    scenes: [{ nodes: [0] }], scene: 0,
    ...(appearance ? { extensionsUsed: ['KHR_materials_sheen'], materials: [{ extensions: { KHR_materials_sheen: {} } }] } : {}) };
  const json = Buffer.from(JSON.stringify(scene)), padded = Buffer.alloc(Math.ceil(json.length / 4) * 4, 32); json.copy(padded);
  const header = Buffer.alloc(20); header.write('glTF'); header.writeUInt32LE(2, 4); header.writeUInt32LE(28 + padded.length + bin.length, 8);
  header.writeUInt32LE(padded.length, 12); header.writeUInt32LE(0x4e4f534a, 16);
  const chunk = Buffer.alloc(8); chunk.writeUInt32LE(bin.length, 0); chunk.writeUInt32LE(0x004e4942, 4);
  return Buffer.concat([header, padded, chunk, bin]);
}
