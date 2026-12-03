import { ShapeUtils, Vector2 } from 'three';
import { failure } from '../workspace/tasks.mjs';

// Turns the model-authored part description into closed meshes and a plain GLB.
// Each part is one mesh so the SDK keeps it as its own node; colours stay out of
// the GLB because the SDK strict importer has no material contract.
const finite = (value, min, max, label) => {
  const number = Number(value);
  if (!Number.isFinite(number) || number < min || number > max) throw failure('invalid_arguments', `${label} 应在 ${min}–${max} 之间`);
  return number;
};
const pair = (value, label, min = -500, max = 500) => {
  if (!Array.isArray(value) || value.length !== 2) throw failure('invalid_arguments', `${label} 应为两个数`);
  return [finite(value[0], min, max, label), finite(value[1], min, max, label)];
};

class Mesh {
  constructor() { this.positions = []; this.triangles = []; }
  vertex(x, y, z) { this.positions.push(x, y, z); return this.positions.length / 3 - 1; }
  // Appends one closed solid, flipped when its signed volume is negative.
  solid(positions, triangles, label) {
    let volume = 0;
    for (const [a, b, c] of triangles) {
      const p = i => positions.slice(i * 3, i * 3 + 3), [ax, ay, az] = p(a), [bx, by, bz] = p(b), [cx, cy, cz] = p(c);
      volume += ax * (by * cz - bz * cy) - ay * (bx * cz - bz * cx) + az * (bx * cy - by * cx);
    }
    if (Math.abs(volume) / 6 < 1e-3) throw failure('invalid_arguments', `${label} 没有体积`);
    const offset = this.positions.length / 3;
    this.positions.push(...positions);
    for (const [a, b, c] of triangles) this.triangles.push(...(volume > 0 ? [a, b, c] : [a, c, b]).map(i => i + offset));
  }
}

function revolve(mesh, solid, label) {
  if (!Array.isArray(solid.profile) || solid.profile.length < 2 || solid.profile.length > 64) throw failure('invalid_arguments', `${label} 的 profile 需要 2–64 个 [半径, z]`);
  const profile = solid.profile.map(point => pair(point, `${label} profile`)), [cx, cy] = pair(solid.center ?? [0, 0], `${label} center`);
  if (profile.some(([r]) => r < 0)) throw failure('invalid_arguments', `${label} 的半径不能为负`);
  if (profile[0][0] > 0) profile.unshift([0, profile[0][1]]);
  if (profile.at(-1)[0] > 0) profile.push([0, profile.at(-1)[1]]);
  const n = 64, positions = [], triangles = [], rings = profile.map(([r, z]) => {
    const start = positions.length / 3;
    if (r === 0) { positions.push(cx, cy, z); return { start, apex: true }; }
    for (let i = 0; i < n; i++) { const a = 2 * Math.PI * i / n; positions.push(cx + r * Math.cos(a), cy + r * Math.sin(a), z); }
    return { start };
  });
  for (let k = 0; k + 1 < rings.length; k++) {
    const a = rings[k], b = rings[k + 1];
    if (a.apex && b.apex) continue;
    for (let i = 0; i < n; i++) {
      const j = (i + 1) % n;
      if (a.apex) triangles.push([a.start, b.start + j, b.start + i]);
      else if (b.apex) triangles.push([b.start, a.start + i, a.start + j]);
      else triangles.push([a.start + i, a.start + j, b.start + j], [a.start + i, b.start + j, b.start + i]);
    }
  }
  mesh.solid(positions, triangles, label);
}

// Extrudes a simple polygon given in a local (u, w) plane; place maps (u, w, t) to mm.
function extrude(mesh, outline, half, place, label) {
  if (!Array.isArray(outline) || outline.length < 3 || outline.length > 64) throw failure('invalid_arguments', `${label} 的轮廓需要 3–64 个点`);
  const points = outline.map(point => pair(point, `${label} 轮廓`)), n = points.length;
  const area = (a, b, c) => (points[b][0] - points[a][0]) * (points[c][1] - points[a][1]) - (points[c][0] - points[a][0]) * (points[b][1] - points[a][1]);
  if (points.reduce((sum, [u, w], i) => sum + u * points[(i + 1) % n][1] - points[(i + 1) % n][0] * w, 0) < 0) points.reverse();
  // Sides assume a counter-clockwise outline, so caps are normalised per face.
  const faces = ShapeUtils.triangulateShape(points.map(([u, w]) => new Vector2(u, w)), []).map(([a, b, c]) => area(a, b, c) < 0 ? [a, c, b] : [a, b, c]);
  if (!faces.length) throw failure('invalid_arguments', `${label} 的轮廓无法构成面`);
  const positions = [], triangles = [];
  for (const side of [-half, half]) for (const [u, w] of points) positions.push(...place(u, w, side));
  for (const [a, b, c] of faces) triangles.push([a, c, b], [n + a, n + b, n + c]);
  for (let i = 0; i < n; i++) { const j = (i + 1) % n; triangles.push([i, j, n + j], [i, n + j, n + i]); }
  mesh.solid(positions, triangles, label);
}

function addSolid(mesh, solid, label) {
  if (!solid || typeof solid !== 'object') throw failure('invalid_arguments', `${label} 无效`);
  if (solid.shape === 'revolve') return revolve(mesh, solid, label);
  if (solid.shape === 'box') {
    if (!Array.isArray(solid.center) || solid.center.length !== 3 || !Array.isArray(solid.size) || solid.size.length !== 3) throw failure('invalid_arguments', `${label} 需要 center[x,y,z] 与 size[x,y,z]`);
    const [cx, cy, cz] = solid.center.map(v => finite(v, -500, 500, `${label} center`)), [sx, sy, sz] = solid.size.map(v => finite(v, .2, 500, `${label} size`));
    const a = finite(solid.rotate_z_deg ?? 0, -360, 360, `${label} rotate_z_deg`) * Math.PI / 180, cos = Math.cos(a), sin = Math.sin(a);
    return extrude(mesh, [[-sx / 2, -sy / 2], [sx / 2, -sy / 2], [sx / 2, sy / 2], [-sx / 2, sy / 2]], sz / 2,
      (u, w, t) => [cx + u * cos - w * sin, cy + u * sin + w * cos, cz + t], label);
  }
  if (solid.shape === 'prism') {
    const [z0, z1] = pair(solid.z, `${label} z`);
    if (z1 - z0 < .2) throw failure('invalid_arguments', `${label} 的 z 需要 [底, 顶] 且高度至少 0.2 mm`);
    return extrude(mesh, solid.outline, (z1 - z0) / 2, (u, w, t) => [u, w, (z0 + z1) / 2 + t], label);
  }
  if (solid.shape === 'fin') {
    const thickness = finite(solid.thickness, .4, 100, `${label} thickness`), [cx, cy] = pair(solid.center ?? [0, 0], `${label} center`);
    const angles = Array.isArray(solid.angles_deg) && solid.angles_deg.length ? solid.angles_deg : [0];
    if (angles.length > 16) throw failure('invalid_arguments', `${label} 最多 16 个角度`);
    for (const angle of angles) {
      const a = finite(angle, -360, 360, `${label} angles_deg`) * Math.PI / 180, cos = Math.cos(a), sin = Math.sin(a);
      extrude(mesh, solid.profile, thickness / 2, (u, w, t) => [cx + u * cos - t * sin, cy + u * sin + t * cos, w], label);
    }
    return;
  }
  throw failure('invalid_arguments', `${label} 的 shape 应为 revolve、box、prism 或 fin`);
}

function glb(title, parts) {
  // The SDK importer reads glTF metres, Y up, and stores millimetres, Z up.
  const chunks = [], views = [], accessors = [], meshes = [], nodes = [{ name: title, children: parts.map((_, i) => i + 1) }];
  let offset = 0;
  const view = (buffer, target) => { views.push({ buffer: 0, byteOffset: offset, byteLength: buffer.length, target }); chunks.push(buffer); offset += buffer.length; return views.length - 1; };
  for (const part of parts) {
    const count = part.positions.length / 3, positions = Buffer.alloc(count * 12), min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
    for (let i = 0; i < count; i++) {
      const point = [part.positions[i * 3] / 1000, part.positions[i * 3 + 2] / 1000, -part.positions[i * 3 + 1] / 1000].map(Math.fround);
      point.forEach((value, axis) => { positions.writeFloatLE(value, i * 12 + axis * 4); min[axis] = Math.min(min[axis], value); max[axis] = Math.max(max[axis], value); });
    }
    const indices = Buffer.from(Uint32Array.from(part.triangles).buffer);
    accessors.push({ bufferView: view(positions, 34962), componentType: 5126, count, type: 'VEC3', min, max },
      { bufferView: view(indices, 34963), componentType: 5125, count: part.triangles.length, type: 'SCALAR' });
    meshes.push({ name: part.name, primitives: [{ attributes: { POSITION: accessors.length - 2 }, indices: accessors.length - 1, mode: 4 }] });
    nodes.push({ name: part.name, mesh: meshes.length - 1 });
  }
  const bin = Buffer.concat(chunks), source = Buffer.from(JSON.stringify({ asset: { version: '2.0', generator: 'cavo-fdm-solids-v1' }, buffers: [{ byteLength: bin.length }],
    bufferViews: views, accessors, meshes, nodes, scenes: [{ nodes: [0] }], scene: 0 }));
  const json = Buffer.alloc(Math.ceil(source.length / 4) * 4, 32); source.copy(json);
  const header = Buffer.alloc(20); header.write('glTF'); header.writeUInt32LE(2, 4); header.writeUInt32LE(28 + json.length + bin.length, 8);
  header.writeUInt32LE(json.length, 12); header.writeUInt32LE(0x4e4f534a, 16);
  const chunk = Buffer.alloc(8); chunk.writeUInt32LE(bin.length, 0); chunk.writeUInt32LE(0x004e4942, 4);
  return Buffer.concat([header, json, chunk, bin]);
}

export function buildModel(spec) {
  const title = String(spec?.title || '').trim().slice(0, 80) || '打印模型';
  if (!Array.isArray(spec?.parts) || !spec.parts.length || spec.parts.length > 8) throw failure('invalid_arguments', '需要 1–8 个部件');
  const names = new Set(), parts = spec.parts.map((part, index) => {
    const name = String(part?.name || '').trim().slice(0, 60) || `部件 ${index + 1}`, color = String(part?.color || '').toUpperCase();
    if (names.has(name)) throw failure('invalid_arguments', `部件名称重复：${name}`);
    names.add(name);
    if (!/^#[0-9A-F]{6}$/.test(color)) throw failure('invalid_arguments', `部件“${name}”的 color 应为 #RRGGBB`);
    if (!Array.isArray(part.solids) || !part.solids.length || part.solids.length > 24) throw failure('invalid_arguments', `部件“${name}”需要 1–24 个实体`);
    const mesh = new Mesh();
    part.solids.forEach((solid, i) => addSolid(mesh, solid, `部件“${name}”实体 ${i + 1}`));
    return { name, color, positions: mesh.positions, triangles: mesh.triangles };
  });
  const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
  for (const part of parts) for (let i = 0; i < part.positions.length; i++) { min[i % 3] = Math.min(min[i % 3], part.positions[i]); max[i % 3] = Math.max(max[i % 3], part.positions[i]); }
  // The lowest point of the whole model rests on z = 0.
  for (const part of parts) for (let i = 2; i < part.positions.length; i += 3) part.positions[i] -= min[2];
  const sizeMm = max.map((value, axis) => value - min[axis]);
  if (sizeMm.some(value => value > 300)) throw failure('invalid_arguments', '模型任一方向不能超过 300 mm');
  return { title, sizeMm, glb: glb(title, parts), parts: parts.map(part => ({ name: part.name, color: part.color, triangleCount: part.triangles.length / 3 })) };
}
