import test from 'node:test';
import assert from 'node:assert/strict';
import { GeometryCache } from '../renderer/rendering/resources.mjs';
import { PositionBatch } from '../renderer/rendering/batches.mjs';
import { CamView } from '../renderer/rendering/cam-view.mjs';

const triangle = () => ({ positions: new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]), indices: new Uint32Array([0, 1, 2]) });

test('two views share immutable geometry while independently retaining and releasing it', async () => {
  const cache = new GeometryCache(1024); let reads = 0;
  cache.retain('2d', ['project:epoch:asset']); cache.retain('3d', ['project:epoch:asset']);
  const [a, b] = await Promise.all([cache.get('project:epoch:asset', () => { reads++; return triangle(); }), cache.get('project:epoch:asset', () => { reads++; return triangle(); })]);
  assert.equal(a.geometry, b.geometry); assert.equal(reads, 1);
  cache.release('2d'); assert.equal(cache.entries.size, 1); assert.ok(cache.bytes > 0);
  cache.release('3d'); assert.equal(cache.entries.size, 0); assert.equal(cache.bytes, 0); assert.equal(cache.createdBytes, cache.disposedBytes);
});

test('eviction and late asset completion cannot resurrect a closed project', async () => {
  const cache = new GeometryCache(256); let finish;
  cache.retain('3d', ['old']); const pending = cache.get('old', () => new Promise(resolve => { finish = resolve; }));
  cache.release('3d'); finish(triangle()); await assert.rejects(pending, /归属已释放/); assert.equal(cache.bytes, 0);
  cache.retain('3d', ['new']); await cache.get('new', triangle);
  cache.retain('3d', ['another']); await cache.get('another', triangle);
  cache.retain('3d', ['third']); await cache.get('third', triangle);
  cache.retain('3d', ['fourth']); await cache.get('fourth', triangle);
  assert.ok(cache.bytes <= 256); assert.equal(cache.entries.has('new'), false); cache.dispose(); assert.equal(cache.bytes, 0);
});

test('point chunks and exact edit ranges stay bounded and do not regenerate buffers on view changes', async () => {
  const cache = new GeometryCache(), positions = new Float32Array(70_000 * 3);
  cache.retain('3d', ['points']); const resource = await cache.get('points', () => ({ positions, points: true }));
  assert.equal(resource.pointChunks.length, 2); assert.equal(resource.pointChunks[0].attributes.position.count, 65536);
  const batch = new PositionBatch(positions), attribute = batch.group.children[0].geometry.attributes.position;
  batch.setMatrix([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 0, 1]); batch.setFraction(.5); batch.material.color.set(0x123456);
  assert.equal(attribute.version, 0); assert.equal(batch.group.children.length, 2);
  batch.update(5, [1, 2, 3]); assert.equal(attribute.version, 1); assert.deepEqual(attribute.updateRanges, [{ start: 15, count: 3 }]);
  assert.deepEqual([...positions.subarray(15, 18)], [1, 2, 3]); batch.dispose(); cache.dispose();
});

// toolpathPreview returns min/max objects, also used by the legacy editor.
test('CAM fit centers formal min/max bounds after a hidden canvas becomes measurable', () => {
  let frames = 0;
  const view = { bounds: { min: [-20, 10], max: [180, 110] }, runtime: { width: 0, height: 0, invalidate: () => frames++ } };
  CamView.prototype.fit.call(view); assert.equal(view.needsFit, true); assert.equal(frames, 0);
  Object.assign(view.runtime, { width: 800, height: 600 }); CamView.prototype.fit.call(view);
  assert.equal(view.needsFit, false); assert.equal(frames, 1);
  const { scale, x, y } = view.view;
  assert.equal(80 * scale + x, 400); assert.equal(60 * scale + y, 300);
  assert.equal(200 * scale, 700); assert.equal(100 * scale, 350);
});
