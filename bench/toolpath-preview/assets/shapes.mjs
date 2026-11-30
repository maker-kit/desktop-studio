// 确定性的程序化刀路与网格。meta 打包 = type(3b) | width(5b) | speed(8b)：width_mm = 0.2 + w*0.02，speed_mm_s = s。
export const TYPE = { outer: 0, inner: 1, sparse: 2, solid: 3, bridge: 4, support: 5 };
export const meta = (type, width, speed) => type | (width << 3) | (speed << 8);
const LAYER_H = 0.2;

export function mulberry32(seed) {
  return () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
}

class LayerBuilder {
  constructor(z) { this.z = z; this.seg = []; this.meta = []; }
  add(x0, y0, x1, y1, m) { this.seg.push(x0, y0, x1, y1); this.meta.push(m); }
  done() { return { z: this.z, segments: Float32Array.from(this.seg), meta: Uint16Array.from(this.meta) }; }
}

const sgnPow = (v, p) => Math.sign(v) * Math.abs(v) ** p;
/** 超椭圆（n=2 椭圆，n=4 圆角方）上的闭合折线，step 为目标线段长度 mm。 */
function loop(layer, cx, cy, a, b, n, step, m, phase = 0, ripple = 0) {
  const perimeter = 2 * Math.PI * Math.sqrt((a * a + b * b) / 2), count = Math.max(24, Math.round(perimeter / step));
  let px, py;
  for (let i = 0; i <= count; i++) {
    const t = i / count * 2 * Math.PI, k = 1 + ripple * Math.sin(t * 7 + phase);
    const x = cx + a * k * sgnPow(Math.cos(t), 2 / n), y = cy + b * k * sgnPow(Math.sin(t), 2 / n);
    if (i) layer.add(px, py, x, y, m);
    px = x; py = y;
  }
}
const inside = (x, y, cx, cy, a, b, n) => (Math.abs(x - cx) / a) ** n + (Math.abs(y - cy) / b) ** n <= 1;

/** 平行（可带正弦波）填充线，只保留两端都落入区域的小段。 */
function fill(layer, region, angle, spacing, step, m, wave = 0) {
  const { cx, cy, a, b, n } = region, reach = Math.max(a, b) * 1.45, cos = Math.cos(angle), sin = Math.sin(angle);
  for (let d = -reach, line = 0; d <= reach; d += spacing, line++) {
    let prev = null;
    for (let t = -reach; t <= reach; t += step) {
      const o = d + wave * Math.sin(t * 0.09 + line);
      const x = cx + t * cos - o * sin, y = cy + t * sin + o * cos;
      const ok = inside(x, y, cx, cy, a, b, n);
      if (ok && prev) layer.add(prev[0], prev[1], x, y, m);
      prev = ok ? [x, y] : null;
    }
  }
}

/** 满盘大件：约 240 mm 圆角方柱，z 方向有鼓肚，顶/底实心，中间波形稀疏填充。 */
export function mainLayer(i, count, step = 0.94) {
  const z = (i + 1) * LAYER_H, layer = new LayerBuilder(+z.toFixed(4)), cx = 128, cy = 128;
  const bulge = 1 + 0.06 * Math.sin(z * 0.12), a = 118 * bulge, b = 112 * bulge, n = 4;
  loop(layer, cx, cy, a, b, n, 0.8, meta(TYPE.outer, 11, 60));
  loop(layer, cx, cy, a - 0.45, b - 0.45, n, 0.8, meta(TYPE.inner, 12, 120));
  const region = { cx, cy, a: a - 1.1, b: b - 1.1, n }, solid = i < 4 || i >= count - 5;
  if (solid) fill(layer, region, (i % 2 ? 1 : -1) * Math.PI / 4, 0.9, 2.0, meta(TYPE.solid, 12, 100));
  else fill(layer, region, (i % 2 ? 1 : -1) * Math.PI / 4, 5.0, step, meta(TYPE.sparse, 14, 200), 1.2);
  return layer.done();
}

/** Benchy 级小件：约 60×28×48 mm 船体 + 舱室 + 烟囱。 */
export function benchyLayer(i) {
  const z = (i + 1) * LAYER_H, layer = new LayerBuilder(+z.toFixed(4)), cx = 128, cy = 128;
  const taper = z < 18 ? 0.55 + 0.45 * z / 18 : 1, a = 30 * taper, b = 14 * taper;
  loop(layer, cx, cy, a, b, 2.6, 0.5, meta(TYPE.outer, 11, 50));
  loop(layer, cx, cy, a - 0.45, b - 0.45, 2.6, 0.5, meta(TYPE.inner, 12, 100));
  if (z < 26) fill(layer, { cx, cy, a: a - 1.1, b: b - 1.1, n: 2.6 }, (i % 2 ? 1 : -1) * Math.PI / 4, i < 4 ? 0.9 : 3.0, 0.7, meta(i < 4 ? TYPE.solid : TYPE.sparse, 13, i < 4 ? 90 : 160));
  if (z >= 26 && z < 46) {
    loop(layer, cx - 6, cy, 12, 8, 3, 0.5, meta(TYPE.outer, 11, 50)); loop(layer, cx - 6, cy, 11.55, 7.55, 3, 0.5, meta(TYPE.inner, 12, 100));
  }
  if (z >= 36) { loop(layer, cx - 2, cy, 3.2, 3.2, 2, 0.3, meta(TYPE.outer, 11, 45)); loop(layer, cx - 2, cy, 2.75, 2.75, 2, 0.3, meta(TYPE.inner, 12, 90)); }
  return layer.done();
}

/** 大花瓶：单墙、1000 层、半径随高度变化并带扭转波纹。 */
export function vaseLayer(i, count) {
  const z = (i + 1) * LAYER_H, layer = new LayerBuilder(+z.toFixed(4)), u = i / count;
  const r = 38 + 30 * Math.sin(u * Math.PI) ** 0.7 + 8 * Math.sin(u * 14);
  loop(layer, 128, 128, r, r, 2, 0.4, meta(TYPE.outer, 20, 120), z * 0.35, 0.035);
  return layer.done();
}

/** 约 50 万点的扫描式点云：带位移的球面 + 噪声，rgba 按高度渐变。 */
export function pointCloud(count = 500_000) {
  const rand = mulberry32(7), out = new Float32Array(count * 4), words = new Uint32Array(out.buffer);
  for (let i = 0; i < count; i++) {
    const u = rand() * 2 - 1, phi = rand() * 2 * Math.PI, s = Math.sqrt(1 - u * u);
    const r = 90 + 14 * Math.sin(5 * phi) * u + 6 * Math.cos(9 * Math.acos(u)) + (rand() - 0.5) * 1.2;
    const x = r * s * Math.cos(phi), y = r * s * Math.sin(phi), z = r * u, h = (z / 100 + 1) / 2;
    out[i * 4] = x; out[i * 4 + 1] = y; out[i * 4 + 2] = z;
    words[i * 4 + 3] = (255 << 24) | (Math.round(255 * (0.3 + 0.7 * h)) << 16) | (Math.round(255 * (0.55 - 0.3 * h)) << 8) | Math.round(255 * (1 - h));
  }
  return out;
}

/** 约 13 万三角面：带波纹的环面（257×257 顶点 → 131072 面），法线按面累加。 */
export function ripplyTorus(segments = 256) {
  const side = segments + 1, positions = new Float32Array(side * side * 3), normals = new Float32Array(side * side * 3);
  for (let i = 0; i < side; i++) for (let j = 0; j < side; j++) {
    const u = i / segments * 2 * Math.PI, v = j / segments * 2 * Math.PI, tube = 24 + 3 * Math.sin(9 * u + 3 * v), ring = 70 + tube * Math.cos(v);
    const o = (i * side + j) * 3;
    positions[o] = ring * Math.cos(u); positions[o + 1] = ring * Math.sin(u); positions[o + 2] = tube * Math.sin(v);
  }
  const indices = new Uint32Array(segments * segments * 6); let k = 0;
  for (let i = 0; i < segments; i++) for (let j = 0; j < segments; j++) {
    const a = i * side + j, b = a + 1, c = a + side, d = c + 1;
    indices.set([a, c, b, b, c, d], k); k += 6;
  }
  for (let t = 0; t < indices.length; t += 3) {
    const [a, b, c] = [indices[t] * 3, indices[t + 1] * 3, indices[t + 2] * 3];
    const e1 = [0, 1, 2].map(q => positions[b + q] - positions[a + q]), e2 = [0, 1, 2].map(q => positions[c + q] - positions[a + q]);
    const n = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]];
    for (const v of [a, b, c]) for (let q = 0; q < 3; q++) normals[v + q] += n[q];
  }
  for (let v = 0; v < normals.length; v += 3) { const l = Math.hypot(normals[v], normals[v + 1], normals[v + 2]) || 1; normals[v] /= l; normals[v + 1] /= l; normals[v + 2] /= l; }
  return { positions, normals, indices };
}
