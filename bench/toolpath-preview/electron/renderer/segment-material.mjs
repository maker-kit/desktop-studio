// 线段实例化绘制（与 qt/shaders/segment.vert|frag 同一份数学）：
// 每个实例 = 一条线段（3 个 u32 字），4 个角点的 quad 在视图空间展开成管道，片元按圆柱横截面算光照。
import { DataTexture, FloatType, NearestFilter, NodeMaterial, DoubleSide, RGBAFormat } from 'three/webgpu';
import { Fn, attribute, bitcast, cameraProjectionMatrix, cameraViewMatrix, cross, dot, float, fract, abs, clamp, instanceIndex,
  max, mix, normalize, positionGeometry, select, sqrt, texture, uint, uniform, varying, vec2, vec3, vec4 } from 'three/tsl';

export const LAYER_TEXTURE_WIDTH = 1024;
const hsv = Fn(([h, s, v]) => {
  const k = clamp(abs(fract(vec3(h).add(vec3(1, 2 / 3, 1 / 3))).mul(6).sub(3)).sub(1), 0, 1);
  return v.mul(mix(vec3(1), k, s));
});

export function layerTexture(header) {
  const rows = Math.ceil(header.layerCount / LAYER_TEXTURE_WIDTH), data = new Float32Array(LAYER_TEXTURE_WIDTH * rows * 4);
  header.layers.forEach((l, i) => data.set([l.ox, l.oy, l.z, 0], i * 4));
  const tex = new DataTexture(data, LAYER_TEXTURE_WIDTH, rows, RGBAFormat, FloatType);
  tex.minFilter = tex.magFilter = NearestFilter; tex.needsUpdate = true;
  return { tex, rows };
}

export function createSegmentUniforms(header) {
  const { tex, rows } = layerTexture(header);
  return { tex, rows, quant: header.quant, layerCount: header.layerCount,
    layerMin: uniform(0), layerMax: uniform(header.layerCount - 1), progress: uniform(header.total), mode: uniform(0) };
}

export function createSegmentMaterial(u, base) { // base：每块的全局起始线段序号（uniform 节点，池化时换入后改值）
  const seg = attribute('seg', 'uvec3'), local = positionGeometry; // x: 沿线段 0..1，y: 横向 -1..1
  const mask16 = uint(0xFFFF), word = (w, hi) => float(hi ? w.shiftRight(uint(16)) : w.bitAnd(mask16));
  const layer = seg.z.shiftRight(uint(16)), meta = seg.z.bitAnd(mask16);
  const type = meta.bitAnd(uint(7)), wcode = meta.shiftRight(uint(3)).bitAnd(uint(31)), speed = meta.shiftRight(uint(8));
  const layerF = float(layer), row = float(layer.shiftRight(uint(10))), col = float(layer.bitAnd(uint(1023)));
  const origin = texture(u.tex, vec2(col.add(0.5).div(LAYER_TEXTURE_WIDTH), row.add(0.5).div(u.rows))).level(0);
  const q = float(u.quant);
  const p0 = vec3(origin.x.add(word(seg.x, false).mul(q)), origin.y.add(word(seg.x, true).mul(q)), origin.z);
  const p1 = vec3(origin.x.add(word(seg.y, false).mul(q)), origin.y.add(word(seg.y, true).mul(q)), origin.z);
  const v0 = cameraViewMatrix.mul(vec4(p0, 1)).xyz, v1 = cameraViewMatrix.mul(vec4(p1, 1)).xyz;
  const dir = normalize(v1.sub(v0).add(vec3(1e-6, 0, 0))), side = normalize(cross(dir, vec3(0, 0, 1)).add(vec3(1e-6, 0, 0)));
  const half = float(wcode).mul(0.02).add(0.2).mul(0.5);
  const along = local.x, across = local.y;
  const viewPos = mix(v0, v1, along).add(dir.mul(along.mul(2).sub(1).mul(half))).add(side.mul(across.mul(half)));
  const index = float(instanceIndex).add(base);
  const visible = layerF.greaterThanEqual(u.layerMin).and(layerF.lessThanEqual(u.layerMax)).and(index.lessThan(u.progress));
  const clip = cameraProjectionMatrix.mul(vec4(viewPos, 1));
  const ramp = t => hsv(float(0.66).mul(float(1).sub(t)), 0.75, 0.95);
  const colorType = hsv(float(type).div(6), 0.6, 0.92), colorSpeed = ramp(float(speed).div(255)),
    colorLayer = ramp(layerF.div(Math.max(1, u.layerCount - 1))), colorWidth = ramp(float(wcode).div(31));
  const color = select(u.mode.lessThan(0.5), colorType, select(u.mode.lessThan(1.5), colorSpeed, select(u.mode.lessThan(2.5), colorLayer, colorWidth)));
  const vAcross = varying(across, 'vAcross'), vSide = varying(side, 'vSide'), vColor = varying(color, 'vColor');
  const normal = normalize(vSide.mul(vAcross).add(vec3(0, 0, 1).mul(sqrt(max(float(1).sub(vAcross.mul(vAcross)), 0)))));
  const shade = float(0.35).add(float(0.65).mul(max(dot(normal, normalize(vec3(0.3, 0.5, 0.8))), 0)));
  const material = new NodeMaterial();
  material.vertexNode = select(visible, clip, vec4(2, 2, 2, 1));
  material.fragmentNode = vec4(vColor.mul(shade), 1);
  material.side = DoubleSide;
  return material;
}
