import * as THREE from 'three/webgpu';
import { positionWorld, uniform } from 'three/tsl';
import { artworkTexture, surfaceObjects } from './artwork.mjs';
import { pointPreview } from './cbor.mjs';
import { add, decodeMesh, decodePoints, multiply, normalize, scale, sceneNodes, subtract, transform } from './geometry.mjs';
import { RenderRuntime } from './rendering/runtime.mjs';
import { GeometryCache } from './rendering/resources.mjs';
import { FdmOverlay } from './rendering/fdm-view.mjs';

function cornerBounds(node) {
  const bounds = node.definition.boundsMm;
  if (!bounds?.min || !bounds.max) return [];
  return Array.from({ length: 8 }, (_, i) => transform(node.world, [i & 1 ? bounds.max[0] : bounds.min[0],
    i & 2 ? bounds.max[1] : bounds.min[1], i & 4 ? bounds.max[2] : bounds.min[2]]).slice(0, 3));
}
function viewNodes(nodes, view) {
  if (view?.mode === 'assembly') {
    const ids = view.assemblySteps?.[view.assemblyStep || 0]?.nodeIds;
    return ids ? nodes.filter(node => ids.includes(node.id)) : nodes;
  }
  if (view?.mode !== 'explode') return nodes;
  const points = nodes.flatMap(cornerBounds); if (!points.length) return nodes;
  const min = [0, 1, 2].map(axis => Math.min(...points.map(point => point[axis]))), max = [0, 1, 2].map(axis => Math.max(...points.map(point => point[axis])));
  const center = scale(add(min, max), 0.5), distance = Math.hypot(...subtract(max, min)) * 0.25 * (view.explosion ?? 0.5);
  return nodes.map(node => {
    const corners = cornerBounds(node); if (!corners.length) return node;
    const midpoint = scale(corners.reduce(add, [0, 0, 0]), 1 / corners.length), direction = subtract(midpoint, center);
    const offset = scale(normalize(Math.hypot(...direction) < 1e-6 ? [0, 0, 1] : direction), distance), world = [...node.world];
    world[12] += offset[0]; world[13] += offset[1]; world[14] += offset[2]; return { ...node, world };
  });
}
export class Viewport3d {
  constructor(canvas, { request, assets, onError, runtime }) {
    Object.assign(this, { canvas, request, assets, onError });
    this.runtime = runtime || new RenderRuntime(canvas, { onError }); this.ownsRuntime = !runtime;
    this.cache = this.runtime.geometries ||= new GeometryCache();
    this.scene = new THREE.Scene(); this.scene.add(new THREE.HemisphereLight(0xffffff, 0x555044, 2));
    const light = new THREE.DirectionalLight(0xffffff, 2); light.position.set(-1, -2, 4); this.scene.add(light);
    this.perspective = new THREE.PerspectiveCamera(45, 1, .01, 1e6);
    this.orthographic = new THREE.OrthographicCamera(-1, 1, 1, -1, .01, 1e6);
    this.camera = this.perspective; this.orbit = { yaw: .55, pitch: .48, distance: 800, center: [0, 0, 0] };
    this.cameraStates = new Map(); this.instances = new Map(); this.textures = new Map(); this.pending = new Map();
    this.slice = uniform(1e30); this.raycaster = new THREE.Raycaster(); this.fdm = new FdmOverlay(this.scene, canvas);
    this.detach = this.runtime.attach('3d', this); this.runtime.activate('3d');
    this.runtime.ready.catch(onError);
    this.listeners = new AbortController(); const signal = this.listeners.signal;
    canvas.addEventListener('pointerdown', event => { if (this.runtime.active !== '3d') return; canvas.setPointerCapture(event.pointerId); this.drag = { x: event.clientX, y: event.clientY, camera: structuredClone(this.orbit), pan: event.button === 2 || event.shiftKey, moved: false }; }, { signal });
    canvas.addEventListener('pointermove', event => this.move(event), { signal });
    canvas.addEventListener('pointerup', event => { const drag = this.drag; this.drag = null; if (this.runtime.active === '3d' && drag && !drag.moved) this.pick(event); }, { signal });
    canvas.addEventListener('pointercancel', () => { this.drag = null; }, { signal });
    canvas.addEventListener('contextmenu', event => event.preventDefault(), { signal });
    canvas.addEventListener('wheel', event => { if (this.runtime.active !== '3d') return; event.preventDefault(); this.orbit.distance = Math.max(.1, Math.min(1e7, this.orbit.distance * Math.exp(event.deltaY * .002))); this.draw(); }, { passive: false, signal });
    canvas.addEventListener('dblclick', () => { if (this.runtime.active === '3d') this.fit(); }, { signal });
  }
  assetKey(node) { return `${this.sourceKey}:${node.definition.kind}:${node.definition.assetHash}`; }
  update(workspace) {
    const key = workspace ? `${workspace.id}:${workspace.epoch}:${workspace.proposalId || ''}` : '';
    if (key !== this.sourceKey) {
      this.cache.release('3d'); this.cache.release('point-preview');
      if (this.sourceKey) this.cameraStates.set(this.sourceKey, { orbit: structuredClone(this.orbit), orthographic: this.camera === this.orthographic });
      const saved = this.cameraStates.get(key);
      if (saved) { this.orbit = saved.orbit; this.camera = saved.orthographic ? this.orthographic : this.perspective; }
      while (this.cameraStates.size > 12) this.cameraStates.delete(this.cameraStates.keys().next().value);
      this.needsFit = !saved;
    }
    this.sourceKey = key; this.workspace = workspace; this.source = { id: workspace?.id, proposalId: workspace?.proposalId };
    try { this.authorNodes = sceneNodes(workspace?.scene?.space3d); this.nodes = viewNodes(this.authorNodes, workspace?.view); }
    catch (error) { this.nodes = []; this.onError(error); }
    this.cache.retain('3d', this.authorNodes.map(node => this.assetKey(node)));
    this.fdm.update(workspace?.fdm); this.syncInstances(); this.updateGlass(workspace); this.updatePointPreview(workspace); this.rebuildArtworks();
    if (this.needsFit) { this.needsFit = false; this.fit(); }
    this.draw();
  }
  syncInstances() {
    const current = new Map(this.authorNodes.map(node => [node.id, node]));
    for (const [id, object] of this.instances) if (!current.has(id) || object.userData.assetKey !== this.assetKey(current.get(id))) {
      this.scene.remove(object); object.material.dispose(); this.instances.delete(id);
    }
    for (const node of this.authorNodes) {
      const key = this.assetKey(node);
      if (this.instances.has(node.id) || !node.definition.assetHash || this.pending.has(`${key}:${node.id}`)) continue;
      const source = this.source;
      const pendingKey = `${key}:${node.id}`; this.pending.set(pendingKey, true);
      this.cache.get(key, async () => {
        const bytes = await this.assets.read(node.definition.assetHash, source);
        return node.definition.kind === 'pointSet' ? decodePoints(bytes) : decodeMesh(bytes);
      }).then(({ geometry, pointChunks, points }) => {
        if (this.disposed || !this.authorNodes.some(n => n.id === node.id && this.assetKey(n) === key)) return;
        const material = points ? new THREE.PointsNodeMaterial({ color: 0x479fdf, size: 1, sizeAttenuation: false })
          : new THREE.MeshStandardNodeMaterial({ color: 0xe0c795, side: THREE.DoubleSide, roughness: .9, metalness: 0, flatShading: true });
        if (points) material.maskNode = positionWorld.z.lessThanEqual(this.slice);
        const object = points ? new THREE.Group() : new THREE.Mesh(geometry, material);
        if (points) { object.material = material; for (const chunk of pointChunks) object.add(new THREE.Points(chunk, material)); }
        object.matrixAutoUpdate = false; object.userData = { nodeId: node.id, assetKey: key, points }; this.instances.set(node.id, object); this.scene.add(object); this.draw();
      }).catch(error => { if (!this.disposed && this.sourceKey === sourceKeyOf(source, this.workspace)) this.onError(error); })
        .finally(() => this.pending.delete(pendingKey));
    }
  }
  async updatePointPreview(workspace) {
    const cam = workspace?.cam, key = cam?.state === 'ready' && cam.target === 'glass' && cam.sourceRevision === workspace.revision ? `${this.sourceKey}:cam:${cam.id}` : '';
    if (key === this.pointKey) return;
    this.pointKey = key; this.pointSettings = { fraction: 1, sliceHeight: Infinity }; delete this.canvas.dataset.pointPreview;
    if (this.pointObject) { this.scene.remove(this.pointObject); this.pointObject.material.dispose(); this.pointObject = null; }
    this.cache.retain('point-preview', key ? [key] : []);
    if (!key) return;
    try {
      const { pointChunks } = await this.cache.get(key, async () => pointPreview(await this.request('cam.preview', { artifactId: cam.id }), cam.plan));
      if (this.pointKey !== key || this.disposed) return;
      const material = new THREE.PointsNodeMaterial({ color: 0x2e94eb, size: 1, sizeAttenuation: false });
      material.maskNode = positionWorld.z.lessThanEqual(this.slice);
      this.pointObject = new THREE.Group(); this.pointObject.material = material;
      for (const chunk of pointChunks) this.pointObject.add(new THREE.Points(chunk, material));
      this.scene.add(this.pointObject);
      this.canvas.dataset.pointPreview = cam.id; this.draw();
    } catch (error) { if (this.pointKey === key) this.onError(error); }
  }
  updateGlass(workspace) {
    const setups = workspace?.scene?.space3d?.pointEngravingSetups || [], setup = setups.find(s => s.nodeId === workspace.selection?.nodeId) || setups[0];
    const key = JSON.stringify(setup?.materialBoundsMm || null);
    if (key === this.glassKey) return;
    this.glassKey = key;
    if (this.glassObject) { this.scene.remove(this.glassObject); this.glassObject.geometry.dispose(); this.glassObject.material.dispose(); this.glassObject = null; }
    this.glassBounds = setup?.materialBoundsMm;
    if (setup) { this.glassObject = new THREE.Box3Helper(new THREE.Box3(new THREE.Vector3(...this.glassBounds.min), new THREE.Vector3(...this.glassBounds.max)), 0x40a6d1); this.scene.add(this.glassObject); }
  }
  pointView(value) { this.pointSettings = { ...this.pointSettings, ...value }; this.draw(); }
  previewView(patch = {}) {
    if (!this.workspace || this.workspace.readOnly || this.workspace.proposalId) return;
    this.nodes = viewNodes(this.authorNodes, { ...this.workspace.view, ...patch }); this.updateArtworkWorlds(); this.draw();
  }
  updateArtworkWorlds() {
    for (const item of this.textures.values()) {
      const nodes = this.nodes.filter(node => item.binding.scope === 'definition' ? node.definitionId === item.binding.definitionId : node.id === item.binding.nodeId);
      const ids = new Set(nodes.map(node => node.id));
      for (const [id, object] of item.instances) if (!ids.has(id)) { this.scene.remove(object); item.instances.delete(id); }
      for (const node of nodes) {
        let object = item.instances.get(node.id);
        if (!object) { object = new THREE.Mesh(item.geometry, item.material); object.matrixAutoUpdate = false; object.renderOrder = 1; object.userData.surfaceBindingId = item.binding.id; item.instances.set(node.id, object); this.scene.add(object); }
        object.matrix.fromArray(multiply(node.world, item.binding.planeToDefinition)); object.matrixWorldNeedsUpdate = true;
      }
    }
  }
  rebuildArtworks() {
    const bindings = this.workspace?.scene?.space3d?.surfaceBindings || [], keep = new Set();
    for (const binding of bindings) {
      const objects = surfaceObjects(this.workspace.scene, binding), signature = `${this.sourceKey}:${JSON.stringify([binding, objects, objects.map(o => this.assets.imageVersion?.(o.assetHash, this.source) || 0)])}`;
      keep.add(binding.id);
      const old = this.textures.get(binding.id); if (old?.signature === signature) continue;
      if (old) this.disposeArtwork(old);
      const canvas = objects.length ? artworkTexture(objects, binding.boundsMm, this.assets, this.source) : null;
      if (!canvas) { this.textures.delete(binding.id); continue; }
      // Temporary raster artwork adapter. SDK render geometry replaces this
      // independently; canonical curves are never flattened in this renderer.
      const { min: a, max: b } = binding.boundsMm, geometry = new THREE.BufferGeometry();
      geometry.setAttribute('position', new THREE.Float32BufferAttribute([a[0], a[1], .1, b[0], a[1], .1, a[0], b[1], .1, b[0], b[1], .1], 3));
      geometry.setAttribute('uv', new THREE.Float32BufferAttribute([0, 0, 1, 0, 0, 1, 1, 1], 2)); geometry.setIndex([0, 2, 1, 1, 2, 3]);
      const texture = new THREE.CanvasTexture(canvas); texture.flipY = false; texture.colorSpace = THREE.SRGBColorSpace;
      const material = new THREE.MeshBasicNodeMaterial({ map: texture, transparent: true, side: THREE.DoubleSide, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -1 });
      this.textures.set(binding.id, { signature, binding, geometry, material, texture, instances: new Map() });
    }
    for (const [id, item] of this.textures) if (!keep.has(id)) { this.disposeArtwork(item); this.textures.delete(id); }
    this.updateArtworkWorlds();
  }
  disposeArtwork(item) { for (const object of item.instances.values()) this.scene.remove(object); item.texture.dispose(); item.geometry.dispose(); item.material.dispose(); }
  assetsChanged() { this.rebuildArtworks(); this.draw(); }
  setActive(active) { if (!active) this.drag = null; this.runtime.activate(active ? '3d' : null); }
  resize(width, height) {
    if (width === undefined) { this.runtime.resize(); return; }
    this.width = width; this.height = height; this.perspective.aspect = width / height; this.draw();
  }
  fit() {
    const points = (this.nodes || []).flatMap(cornerBounds);
    if (this.glassBounds) points.push(this.glassBounds.min, this.glassBounds.max);
    if (!points.length) { this.draw(); return; }
    const bounds = new THREE.Box3().setFromPoints(points.map(p => new THREE.Vector3(...p))), center = bounds.getCenter(new THREE.Vector3());
    this.orbit.center = center.toArray(); this.orbit.distance = Math.max(1, bounds.getSize(new THREE.Vector3()).length() * 1.8); this.draw();
  }
  orient(direction) {
    if (direction === 'front') { this.orbit.yaw = 0; this.orbit.pitch = .001; this.camera = this.orthographic; }
    if (direction === 'top') { this.orbit.yaw = 0; this.orbit.pitch = Math.PI / 2 - .001; this.camera = this.orthographic; }
    if (direction === 'iso') { this.orbit.yaw = .55; this.orbit.pitch = .48; this.camera = this.perspective; }
    this.draw();
  }
  beforeRender() {
    this.scene.background = new THREE.Color(document.documentElement.dataset.mode === 'dark' ? 0x1c1f26 : 0xe8edf2);
    const c = this.orbit, camera = this.camera;
    camera.up.set(0, 0, 1); camera.position.fromArray(add(c.center, scale([Math.sin(c.yaw) * Math.cos(c.pitch), -Math.cos(c.yaw) * Math.cos(c.pitch), Math.sin(c.pitch)], c.distance)));
    camera.lookAt(...c.center); camera.near = Math.max(.01, c.distance / 1000); camera.far = Math.max(100, c.distance * 100);
    if (camera.isOrthographicCamera) { const half = c.distance * Math.tan(Math.PI / 8); camera.left = -half * (this.width || 1) / (this.height || 1); camera.right = -camera.left; camera.top = half; camera.bottom = -half; }
    camera.updateProjectionMatrix(); camera.updateMatrixWorld();
    const nodes = new Map((this.nodes || []).map(node => [node.id, node]));
    for (const [id, object] of this.instances) {
      const node = nodes.get(id); object.visible = Boolean(node) && !this.fdm.previewing && !(this.pointObject && id === this.workspace?.cam?.plan?.sourceNodeId);
      if (!node) continue;
      object.matrix.fromArray(node.world); object.matrixWorldNeedsUpdate = true;
      object.material.color.set(id === this.workspace?.selection?.nodeId ? 0x85a6ff : object.userData.points ? 0x479fdf : this.fdm.colors.get(id) ?? 0xe0c795);
    }
    this.slice.value = Number.isFinite(this.pointSettings?.sliceHeight) ? this.pointSettings.sliceHeight : 1e30;
    if (this.pointObject) {
      let remaining = Math.floor(this.pointObject.children.reduce((sum, child) => sum + child.geometry.attributes.position.count, 0) * (this.pointSettings?.fraction ?? 1));
      for (const child of this.pointObject.children) { const count = Math.min(child.geometry.attributes.position.count, remaining); child.visible = count > 0; child.geometry.setDrawRange(0, count); remaining -= count; }
    }
  }
  fdmPreview(job, data, slots, show) { if (job) this.fdm.show(job, data, slots, show); else this.fdm.hide(); this.draw(); }
  fdmLayer(index, show) { this.fdm.layer(index, show); this.draw(); }
  draw() { this.runtime.invalidate(); }
  move(event) {
    if (!this.drag || this.runtime.active !== '3d') return;
    const dx = event.clientX - this.drag.x, dy = event.clientY - this.drag.y;
    if (Math.hypot(dx, dy) > 3) this.drag.moved = true;
    if (this.drag.pan) {
      const c = this.drag.camera, right = [Math.cos(c.yaw), Math.sin(c.yaw), 0], up = [-Math.sin(c.yaw) * Math.sin(c.pitch), Math.cos(c.yaw) * Math.sin(c.pitch), Math.cos(c.pitch)];
      this.orbit.center = add(c.center, add(scale(right, -dx * c.distance / this.canvas.clientHeight), scale(up, dy * c.distance / this.canvas.clientHeight)));
    } else { this.orbit.yaw = this.drag.camera.yaw - dx * .008; this.orbit.pitch = Math.max(-1.5, Math.min(1.5, this.drag.camera.pitch + dy * .008)); }
    this.draw();
  }
  pick(event) {
    if (!this.workspace || this.workspace.proposalId || this.workspace.readOnly) return;
    const rect = this.canvas.getBoundingClientRect(); this.beforeRender(); this.scene.updateMatrixWorld(true);
    this.raycaster.setFromCamera(new THREE.Vector2((event.clientX - rect.left) / rect.width * 2 - 1, 1 - (event.clientY - rect.top) / rect.height * 2), this.camera);
    const hit = this.raycaster.intersectObjects([...this.instances.values()].filter(object => object.visible && object.isMesh), false)[0];
    this.request('studio.select', { nodeId: hit?.object.userData.nodeId || '', objectId: '' }).catch(this.onError);
  }
  dispose() {
    this.disposed = true; this.listeners.abort(); this.detach();
    for (const item of this.textures.values()) this.disposeArtwork(item); this.textures.clear();
    for (const object of this.instances.values()) { this.scene.remove(object); object.material.dispose(); } this.instances.clear();
    if (this.pointObject) this.pointObject.material.dispose();
    if (this.glassObject) { this.glassObject.geometry.dispose(); this.glassObject.material.dispose(); }
    this.fdm.dispose(); this.cache.release('3d'); this.cache.release('point-preview'); this.scene.clear();
    if (this.ownsRuntime) { this.cache.dispose(); return this.runtime.dispose(); }
  }
}
const sourceKeyOf = (source, workspace) => `${source.id}:${workspace?.epoch}:${source.proposalId || ''}`;
