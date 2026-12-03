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
  constructor(canvas, { request, assets, onError, runtime, placementHandle }) {
    Object.assign(this, { canvas, request, assets, onError, placementHandle });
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
    this.setTool('select');
    canvas.addEventListener('pointerdown', event => {
      if (this.runtime.active !== '3d' || this.drag || this.placement || ![0, 2].includes(event.button)) return;
      const pan = this.tool === 'pan' || event.button === 2 || event.shiftKey;
      const mode = pan ? 'pan' : this.hit(event) ? 'pick' : 'orbit';
      canvas.setPointerCapture(event.pointerId);
      this.drag = { id: event.pointerId, x: event.clientX, y: event.clientY, camera: structuredClone(this.orbit), mode, moved: false };
    }, { signal });
    canvas.addEventListener('pointermove', event => this.move(event), { signal });
    canvas.addEventListener('pointerup', event => {
      const drag = this.drag;
      if (drag?.id !== event.pointerId) return;
      this.move(event);
      this.drag = null;
      if (this.runtime.active === '3d' && !drag.moved && drag.mode !== 'pan') this.pick(event);
    }, { signal });
    for (const type of ['pointercancel', 'lostpointercapture']) canvas.addEventListener(type, event => {
      if (this.drag?.id === event.pointerId) this.drag = null;
    }, { signal });
    placementHandle?.addEventListener('pointerdown', event => this.beginPlacement(event), { signal });
    placementHandle?.addEventListener('pointermove', event => this.movePlacement(event), { signal });
    placementHandle?.addEventListener('pointerup', event => this.endPlacement(event), { signal });
    for (const type of ['pointercancel', 'lostpointercapture']) placementHandle?.addEventListener(type, event => {
      if (this.placement?.id === event.pointerId) this.cancelPlacement();
    }, { signal });
    canvas.addEventListener('contextmenu', event => event.preventDefault(), { signal });
    canvas.addEventListener('wheel', event => { if (this.runtime.active !== '3d') return; event.preventDefault(); if (this.placement) return; this.orbit.distance = Math.max(.1, Math.min(1e7, this.orbit.distance * Math.exp(event.deltaY * .002))); this.draw(); }, { passive: false, signal });
    canvas.addEventListener('dblclick', () => { if (this.runtime.active === '3d' && this.tool === 'select') this.fit(); }, { signal });
  }
  assetKey(node) { return `${this.sourceKey}:${node.definition.kind}:${node.definition.assetHash}`; }
  update(workspace) {
    const key = workspace ? `${workspace.id}:${workspace.epoch}:${workspace.proposalId || ''}` : '';
    if (this.placement && (key !== this.sourceKey || workspace?.revision !== this.workspace?.revision ||
        workspace?.selection?.nodeId !== this.workspace?.selection?.nodeId || workspace?.readOnly || workspace?.busy ||
        workspace?.view.mode !== 'whole' || workspace?.fdm?.slicing)) this.cancelPlacement();
    if (key !== this.sourceKey) {
      this.drag = null;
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
  setActive(active) {
    if (!active) {
      this.drag = null;
      this.cancelPlacement();
      if (this.placementHandle) this.placementHandle.hidden = true;
    }
    this.runtime.activate(active ? '3d' : null);
  }
  setTool(tool) {
    if (tool === this.tool) return;
    this.drag = null;
    this.cancelPlacement();
    this.tool = tool;
    this.canvas.dataset.viewTool = tool;
    this.draw();
  }
  setPlacementMode(enabled) {
    if (!enabled) this.cancelPlacement();
    this.placementMode = enabled;
    this.draw();
  }
  selectedPrintPart() {
    const w = this.workspace;
    if (!this.placementMode || this.tool !== 'select' || this.runtime.active !== '3d' || w?.view.mode !== 'whole' ||
        w.readOnly || w.busy || w.proposalId || w.fdm?.slicing || this.fdm.previewing || this.placing) return null;
    return w.fdm?.parts.find(part => part.nodeId === w.selection?.nodeId);
  }
  updatePlacementHandle() {
    const handle = this.placementHandle;
    if (!handle) return;
    const part = this.selectedPrintPart();
    if (!part) { handle.hidden = true; return; }
    const { min, max } = part.boundsMm;
    const [dx, dy, dz] = this.placement?.delta || [0, 0, 0];
    const point = new THREE.Vector3((min[0] + max[0]) / 2 + dx, (min[1] + max[1]) / 2 + dy, max[2] + dz).project(this.camera);
    handle.hidden = ![point.x, point.y, point.z].every(Number.isFinite) || point.z < -1 || point.z > 1;
    handle.style.left = `clamp(65px, ${(point.x + 1) * 50}%, calc(100% - 65px))`;
    handle.style.top = `clamp(110px, ${(1 - point.y) * 50}%, calc(100% - 10px))`;
  }
  bedPoint(ndc) {
    this.raycaster.setFromCamera(ndc, this.camera);
    const { origin, direction } = this.raycaster.ray;
    if (Math.abs(direction.z) < .0001 || -origin.z / direction.z < 0) return null;
    return origin.clone().addScaledVector(direction, -origin.z / direction.z);
  }
  beginPlacement(event) {
    if (event.button !== 0 || this.drag || this.placement || !this.selectedPrintPart()) return;
    const w = this.workspace, parts = w.fdm.parts;
    const min = [0, 1, 2].map(axis => Math.min(...parts.map(part => part.boundsMm.min[axis])));
    const max = [0, 1].map(axis => Math.max(...parts.map(part => part.boundsMm.max[axis])));
    const center = [(min[0] + max[0]) / 2, (min[1] + max[1]) / 2];
    this.beforeRender();
    const projected = new THREE.Vector3(...center, 0).project(this.camera);
    const ndc = new THREE.Vector2(projected.x, projected.y);
    const start = this.bedPoint(ndc);
    if (!start) return;
    const parents = new Map(w.scene.space3d.nodes.map(node => [node.id, node.parentId]));
    const root = id => { while (parents.get(id)) id = parents.get(id); return id; };
    const roots = new Set(parts.map(part => root(part.nodeId)));
    const nodes = new Set(this.authorNodes.filter(node => roots.has(root(node.id))).map(node => node.id));
    this.placementHandle.setPointerCapture(event.pointerId);
    this.placement = { id: event.pointerId, x: event.clientX, y: event.clientY, center, ndc, start, nodes,
      bottom: min[2], delta: [0, 0, 0], moved: false, frozen: { workspaceId: w.id, epoch: w.epoch, expectedRevision: w.revision } };
  }
  movePlacement(event) {
    const drag = this.placement;
    if (drag?.id !== event.pointerId) return;
    const rect = this.canvas.getBoundingClientRect(), dx = event.clientX - drag.x, dy = event.clientY - drag.y;
    const point = this.bedPoint(drag.ndc.clone().add(new THREE.Vector2(2 * dx / rect.width, -2 * dy / rect.height)));
    if (!point) return;
    const x = drag.center[0] + point.x - drag.start.x, y = drag.center[1] + point.y - drag.start.y;
    if (Math.abs(x) > 10000 || Math.abs(y) > 10000) return;
    drag.moved = Math.hypot(dx, dy) > 3;
    drag.delta = drag.moved ? [x - drag.center[0], y - drag.center[1], -drag.bottom] : [0, 0, 0];
    this.draw();
  }
  endPlacement(event) {
    const drag = this.placement;
    if (drag?.id !== event.pointerId) return;
    this.movePlacement(event);
    if (!drag.moved) { this.cancelPlacement(); return; }
    this.placing = true;
    this.cancelPlacement();
    this.request('fdm.place', { ...drag.frozen, x: drag.center[0] + drag.delta[0], y: drag.center[1] + drag.delta[1] })
      .catch(this.onError).finally(() => { this.placing = false; this.draw(); });
  }
  cancelPlacement() {
    const drag = this.placement;
    if (!drag) return false;
    this.placement = null;
    if (this.placementHandle.hasPointerCapture(drag.id)) this.placementHandle.releasePointerCapture(drag.id);
    this.draw();
    return true;
  }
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
      object.matrix.fromArray(node.world);
      if (this.placement?.nodes.has(id)) {
        const elements = object.matrix.elements;
        this.placement.delta.forEach((value, axis) => { elements[12 + axis] += value; });
      }
      object.matrixWorldNeedsUpdate = true;
      object.material.color.set(id === this.workspace?.selection?.nodeId ? 0x85a6ff : object.userData.points ? 0x479fdf : this.fdm.colors.get(id) ?? 0xe0c795);
    }
    this.updatePlacementHandle();
    this.slice.value = Number.isFinite(this.pointSettings?.sliceHeight) ? this.pointSettings.sliceHeight : 1e30;
    if (this.pointObject) {
      let remaining = Math.floor(this.pointObject.children.reduce((sum, child) => sum + child.geometry.attributes.position.count, 0) * (this.pointSettings?.fraction ?? 1));
      for (const child of this.pointObject.children) { const count = Math.min(child.geometry.attributes.position.count, remaining); child.visible = count > 0; child.geometry.setDrawRange(0, count); remaining -= count; }
    }
  }
  fdmPreview(job, data, slots, show) { this.cancelPlacement(); if (job) this.fdm.show(job, data, slots, show); else this.fdm.hide(); this.draw(); }
  fdmLayer(index, show, mode) { this.fdm.layer(index, show, mode); this.draw(); }
  draw() { this.runtime.invalidate(); }
  move(event) {
    const drag = this.drag;
    if (drag?.id !== event.pointerId || this.runtime.active !== '3d') return;
    const dx = event.clientX - drag.x, dy = event.clientY - drag.y;
    if (Math.hypot(dx, dy) > 3) drag.moved = true;
    if (!drag.moved || drag.mode === 'pick') return;
    const c = drag.camera;
    if (drag.mode === 'pan') {
      const right = [Math.cos(c.yaw), Math.sin(c.yaw), 0];
      const up = [-Math.sin(c.yaw) * Math.sin(c.pitch), Math.cos(c.yaw) * Math.sin(c.pitch), Math.cos(c.pitch)];
      const units = 2 * c.distance * Math.tan(Math.PI / 8) / this.canvas.clientHeight;
      this.orbit.center = add(c.center, add(scale(right, -dx * units), scale(up, dy * units)));
    } else {
      this.orbit.yaw = c.yaw - dx * .008;
      this.orbit.pitch = Math.max(-1.5, Math.min(1.5, c.pitch + dy * .008));
    }
    this.draw();
  }
  hit(event) {
    if (this.fdm.previewing) return null;
    const rect = this.canvas.getBoundingClientRect(); this.beforeRender(); this.scene.updateMatrixWorld(true);
    this.raycaster.setFromCamera(new THREE.Vector2((event.clientX - rect.left) / rect.width * 2 - 1, 1 - (event.clientY - rect.top) / rect.height * 2), this.camera);
    return this.raycaster.intersectObjects([...this.instances.values()].filter(object => object.visible && object.isMesh), false)[0];
  }
  pick(event) {
    if (!this.workspace || this.workspace.proposalId || this.workspace.readOnly || this.fdm.previewing) return;
    const hit = this.hit(event);
    this.request('studio.select', { nodeId: hit?.object.userData.nodeId || '', objectId: '' }).catch(this.onError);
  }
  dispose() {
    this.cancelPlacement();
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
