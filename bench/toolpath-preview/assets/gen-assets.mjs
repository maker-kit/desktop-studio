#!/usr/bin/env node
// 可复现的资产生成：node gen-assets.mjs [--out ./out] [--only main,benchy,vase,cloud,glb]
// 输出大文件到 out/（已 gitignore）。相同参数相同 hash。
import { mkdirSync, statSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { createReadStream } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { benchyLayer, mainLayer, pointCloud, ripplyTorus, vaseLayer } from './shapes.mjs';
import { writeGlb, writePointSource, writeToolpathSource } from './writers.mjs';

const args = process.argv.slice(2), arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : fallback; };
const out = arg('--out', join(dirname(fileURLToPath(import.meta.url)), 'out')), only = new Set(arg('--only', 'main,benchy,vase,cloud,glb').split(','));
mkdirSync(out, { recursive: true });
const sha = path => new Promise(resolve => { const h = createHash('sha256'); createReadStream(path).on('data', d => h.update(d)).on('end', () => resolve(h.digest('hex').slice(0, 16))); });
function* layers(count, make) { for (let i = 0; i < count; i++) yield make(i, count); }
// --main-layers N：满盘大件的层数（400 层≈5.06 M 线段，约线性放大；>400 层只用于规模扫描，高度非物理）。--name 覆盖输出名。
const mainLayers = +arg('--main-layers', 400), mainName = arg('--name', 'main');
const jobs = {
  main: () => [`${mainName}.xtsrc`, mainLayers, layers(mainLayers, (i, n) => mainLayer(i, n))],
  benchy: () => ['benchy.xtsrc', 240, layers(240, i => benchyLayer(i))],
  vase: () => ['vase.xtsrc', 1000, layers(1000, (i, n) => vaseLayer(i, n))],
};
for (const [name, job] of Object.entries(jobs)) {
  if (!only.has(name)) continue;
  const [file, count, data] = job(), path = join(out, file), start = performance.now(), segments = writeToolpathSource(path, count, data);
  console.log(`${file}: layers=${count} segments=${segments} bytes=${statSync(path).size} sha256=${await sha(path)} (${Math.round(performance.now() - start)} ms)`);
}
if (only.has('cloud')) { const path = join(out, 'cloud.xtpts'), n = writePointSource(path, pointCloud()); console.log(`cloud.xtpts: points=${n} bytes=${statSync(path).size} sha256=${await sha(path)}`); }
if (only.has('glb')) {
  const path = join(out, 'torus.glb'), mesh = ripplyTorus(); writeGlb(path, mesh.positions, mesh.normals, mesh.indices);
  console.log(`torus.glb: vertices=${mesh.positions.length / 3} triangles=${mesh.indices.length / 3} bytes=${statSync(path).size} sha256=${await sha(path)}`);
}
