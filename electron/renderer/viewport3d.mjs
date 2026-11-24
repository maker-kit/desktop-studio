import { artworkTexture, surfaceObjects } from './artwork.mjs';
import { pointPreview } from './cbor.mjs';
import { add, cross, decodeMesh, decodePoints, dot, identity, inverse, lookAt, multiply, normalize, perspective, scale, sceneNodes, subtract, transform } from './geometry.mjs';

const vertexSource = `#version 300 es
in vec3 position; in vec2 uv; uniform mat4 model; uniform mat4 viewProjection;
out vec3 worldPosition; out vec2 textureUv;
void main(){vec4 p=model*vec4(position,1.);worldPosition=p.xyz;textureUv=uv;gl_Position=viewProjection*p;gl_PointSize=2.5;}`;
const fragmentSource = `#version 300 es
precision highp float; in vec3 worldPosition; in vec2 textureUv;
uniform vec4 color; uniform int mode; uniform sampler2D artwork; uniform float sliceHeight; out vec4 outputColor;
void main(){
 if(mode==1){vec4 t=texture(artwork,textureUv);if(t.a<.02)discard;outputColor=t;return;}
 if(mode==2){if(worldPosition.z>sliceHeight||length(gl_PointCoord-vec2(.5))>.5)discard;outputColor=color;return;}
 vec3 normal=normalize(cross(dFdx(worldPosition),dFdy(worldPosition)));
 float lighting=mode==3?1.:.50+.38*abs(dot(normal,normalize(vec3(-.4,-.5,1.))));
 outputColor=vec4(color.rgb*lighting,color.a);
}`;

function shader(gl, type, source) {
  const value = gl.createShader(type); gl.shaderSource(value, source); gl.compileShader(value);
  if (!gl.getShaderParameter(value, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(value));
  return value;
}
function program(gl) {
  const value = gl.createProgram(), vertex = shader(gl, gl.VERTEX_SHADER, vertexSource), fragment = shader(gl, gl.FRAGMENT_SHADER, fragmentSource);
  gl.attachShader(value, vertex); gl.attachShader(value, fragment); gl.linkProgram(value); gl.deleteShader(vertex); gl.deleteShader(fragment);
  if (!gl.getProgramParameter(value, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(value));
  return value;
}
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
function rayTriangle(origin, direction, a, b, c) {
  const e1 = subtract(b, a), e2 = subtract(c, a), p = cross(direction, e2), det = dot(e1, p);
  if (Math.abs(det) < 1e-9) return Infinity;
  const inv = 1 / det, t = subtract(origin, a), u = dot(t, p) * inv;
  if (u < 0 || u > 1) return Infinity;
  const q = cross(t, e1), v = dot(direction, q) * inv;
  if (v < 0 || u + v > 1) return Infinity;
  const distance = dot(e2, q) * inv; return distance > 1e-8 ? distance : Infinity;
}

export class Viewport3d {
  constructor(canvas, { request, assets, onError }) {
    this.canvas = canvas; this.request = request; this.assets = assets; this.onError = onError;
    this.meshes = new Map(); this.loading = new Map(); this.textures = [];
    this.camera = { yaw: 0.55, pitch: 0.48, distance: 800, center: [0, 0, 0] };
    this.gl = canvas.getContext('webgl2', { antialias: true, alpha: false, preserveDrawingBuffer: false });
    if (!this.gl) throw new Error('此设备未提供 WebGL2 三维视口');
    const gl = this.gl; this.program = program(gl);
    this.locations = Object.fromEntries(['model', 'viewProjection', 'color', 'mode', 'artwork', 'sliceHeight'].map(key => [key, gl.getUniformLocation(this.program, key)]));
    this.attributes = { position: gl.getAttribLocation(this.program, 'position'), uv: gl.getAttribLocation(this.program, 'uv') };
    gl.enable(gl.DEPTH_TEST); gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA); gl.disable(gl.CULL_FACE);
    this.observer = new ResizeObserver(() => this.resize()); this.observer.observe(canvas);
    canvas.addEventListener('pointerdown', event => { canvas.setPointerCapture(event.pointerId); this.drag = { x: event.clientX, y: event.clientY, camera: structuredClone(this.camera), pan: event.button === 2 || event.shiftKey, moved: false }; });
    canvas.addEventListener('pointermove', event => this.move(event));
    canvas.addEventListener('pointerup', event => { const drag = this.drag; this.drag = null; if (drag && !drag.moved) this.pick(event); });
    canvas.addEventListener('pointercancel', () => { this.drag = null; });
    canvas.addEventListener('contextmenu', event => event.preventDefault());
    canvas.addEventListener('wheel', event => { event.preventDefault(); this.camera.distance = Math.max(0.1, Math.min(1e7, this.camera.distance * Math.exp(event.deltaY * 0.002))); this.draw(); }, { passive: false });
    canvas.addEventListener('dblclick', () => this.fit());
  }
  update(workspace) {
    this.workspace = workspace; this.source = { id: workspace?.id, proposalId: workspace?.proposalId };
    try { this.authorNodes = sceneNodes(workspace?.scene?.space3d); this.nodes = viewNodes(this.authorNodes, workspace?.view); }
    catch (error) { this.nodes = []; this.onError(error); }
    this.updateGlass(workspace);
    const key = `${workspace?.id}:${workspace?.epoch}:${workspace?.proposalId || ''}`;
    if (key !== this.key) { this.key = key; this.fit(); }
    for (const node of this.nodes) this.loadMesh(node);
    this.updatePointPreview(workspace);
    this.rebuildArtworks(); this.draw();
  }
  pointView(value) { this.pointSettings = { ...this.pointSettings, ...value }; this.draw(); }
  async updatePointPreview(workspace) {
    const cam = workspace?.cam, key = cam?.state === 'ready' && cam.target === 'glass' && cam.sourceRevision === workspace.revision ? `${workspace.id}:${cam.id}` : '';
    if (key === this.pointKey) return;
    this.pointKey = key; this.pointSettings = { fraction: 1, sliceHeight: Infinity };
    delete this.canvas.dataset.pointPreview;
    if (this.pointGpu) { this.deleteGpu(this.pointGpu); this.pointGpu = null; }
    if (!key) return;
    try {
      const value = await this.request('cam.preview', { artifactId: cam.id });
      const data = pointPreview(value, cam.plan);
      if (this.pointKey !== key) return;
      this.pointGpu = this.upload(data); this.canvas.dataset.pointPreview = cam.id; this.draw();
    } catch (error) { if (this.pointKey === key) this.onError(error); }
  }
  updateGlass(workspace) {
    const space = workspace?.scene?.space3d, setup = space?.pointEngravingSetups?.find(s => s.nodeId === workspace.selection?.nodeId)
      || space?.pointEngravingSetups?.[0];
    const key = JSON.stringify(setup?.materialBoundsMm || null);
    if (key === this.glassKey) return;
    this.glassKey = key; if (this.glassGpu) this.deleteGpu(this.glassGpu); this.glassGpu = null; this.glassBounds = setup?.materialBoundsMm;
    if (!setup) return;
    const { min, max } = setup.materialBoundsMm;
    const corners = Array.from({ length: 8 }, (_, i) => [i & 1 ? max[0] : min[0], i & 2 ? max[1] : min[1], i & 4 ? max[2] : min[2]]), positions = [];
    for (let i = 0; i < 8; i++) for (const bit of [1, 2, 4]) if (!(i & bit)) positions.push(...corners[i], ...corners[i | bit]);
    this.glassGpu = this.upload({ positions: Float32Array.from(positions), lines: true }); this.glassGpu.lines = true;
  }
  async loadMesh(node) {
    const { assetHash, kind } = node.definition;
    if (!assetHash || !['mesh', 'pointSet'].includes(kind) || this.meshes.has(assetHash) || this.loading.has(assetHash)) return;
    const promise = this.assets.read(assetHash, this.source).then(bytes => kind === 'mesh' ? decodeMesh(bytes) : decodePoints(bytes));
    this.loading.set(assetHash, promise);
    try { const data = await promise; this.meshes.set(assetHash, { data, gpu: this.upload(data) }); this.draw(); }
    catch (error) { this.onError(error); }
    finally { this.loading.delete(assetHash); }
  }
  upload(data) {
    const gl = this.gl, vao = gl.createVertexArray(); gl.bindVertexArray(vao);
    const position = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, position); gl.bufferData(gl.ARRAY_BUFFER, data.positions, gl.STATIC_DRAW);
    gl.enableVertexAttribArray(this.attributes.position); gl.vertexAttribPointer(this.attributes.position, 3, gl.FLOAT, false, 0, 0);
    let uv;
    if (data.uv) { uv = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, uv); gl.bufferData(gl.ARRAY_BUFFER, data.uv, gl.STATIC_DRAW); gl.enableVertexAttribArray(this.attributes.uv); gl.vertexAttribPointer(this.attributes.uv, 2, gl.FLOAT, false, 0, 0); }
    else { gl.disableVertexAttribArray(this.attributes.uv); gl.vertexAttrib2f(this.attributes.uv, 0, 0); }
    let indices;
    if (data.indices) { indices = gl.createBuffer(); gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, indices); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, data.indices, gl.STATIC_DRAW); }
    gl.bindVertexArray(null); return { vao, position, uv, indices, count: data.indices?.length || data.positions.length / 3, points: data.points };
  }
  deleteGpu(gpu) { const gl = this.gl; gl.deleteVertexArray(gpu.vao); for (const buffer of [gpu.position, gpu.uv, gpu.indices]) if (buffer) gl.deleteBuffer(buffer); }
  previewView(patch = {}) {
    if (!this.workspace || this.workspace.readOnly || this.workspace.proposalId) return;
    this.nodes = viewNodes(this.authorNodes, { ...this.workspace.view, ...patch });
    this.updateArtworkWorlds(); this.draw();
  }
  updateArtworkWorlds() {
    for (const item of this.textures) {
      const binding = item.binding;
      item.worlds = this.nodes.filter(node => binding.scope === 'definition' ? node.definitionId === binding.definitionId : node.id === binding.nodeId)
        .map(node => multiply(node.world, binding.planeToDefinition));
    }
  }
  rebuildArtworks(force = false) {
    const key = `${this.workspace?.id}:${this.workspace?.epoch}:${this.workspace?.proposalId || ''}:${this.workspace?.revision}`;
    if (!force && key === this.artworkKey) { this.updateArtworkWorlds(); return; }
    this.artworkKey = key;
    const gl = this.gl;
    for (const item of this.textures) { gl.deleteTexture(item.texture); this.deleteGpu(item.gpu); }
    this.textures = [];
    const scene = this.workspace?.scene || {};
    for (const binding of scene.space3d?.surfaceBindings || []) {
      const objects = surfaceObjects(scene, binding), canvas = objects.length ? artworkTexture(objects, binding.boundsMm, this.assets, this.source) : null;
      if (!canvas || binding.planeToDefinition?.length !== 16) continue;
      const nodes = this.nodes.filter(node => binding.scope === 'definition' ? node.definitionId === binding.definitionId : node.id === binding.nodeId);
      const { min: a, max: b } = binding.boundsMm;
      const gpu = this.upload({ positions: new Float32Array([a[0], a[1], 0.1, b[0], a[1], 0.1, a[0], b[1], 0.1, b[0], b[1], 0.1]),
        uv: new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), indices: new Uint32Array([0, 2, 1, 1, 2, 3]) });
      const texture = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, texture);
      gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false); gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, canvas);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      this.textures.push({ gpu, texture, binding, worlds: nodes.map(node => multiply(node.world, binding.planeToDefinition)) });
    }
  }
  assetsChanged() { this.rebuildArtworks(true); this.draw(); }
  resize() {
    const rect = this.canvas.getBoundingClientRect(), ratio = window.devicePixelRatio || 1;
    this.canvas.width = Math.max(1, Math.round(rect.width * ratio)); this.canvas.height = Math.max(1, Math.round(rect.height * ratio)); this.draw();
  }
  fit() {
    const points = (this.nodes || []).flatMap(cornerBounds);
    if (this.glassBounds) points.push(this.glassBounds.min, this.glassBounds.max);
    if (!points.length) { this.draw(); return; }
    const min = [0, 1, 2].map(axis => Math.min(...points.map(point => point[axis]))), max = [0, 1, 2].map(axis => Math.max(...points.map(point => point[axis])));
    this.camera.center = scale(add(min, max), 0.5); this.camera.distance = Math.max(1, Math.hypot(...subtract(max, min)) * 1.8); this.draw();
  }
  orient(direction) {
    if (direction === 'front') { this.camera.yaw = 0; this.camera.pitch = 0.001; }
    if (direction === 'top') { this.camera.yaw = 0; this.camera.pitch = Math.PI / 2 - 0.001; }
    if (direction === 'iso') { this.camera.yaw = 0.55; this.camera.pitch = 0.48; }
    this.draw();
  }
  matrices() {
    const camera = this.camera, eye = add(camera.center, scale([Math.sin(camera.yaw) * Math.cos(camera.pitch), -Math.cos(camera.yaw) * Math.cos(camera.pitch), Math.sin(camera.pitch)], camera.distance));
    const projection = perspective(Math.PI / 4, this.canvas.width / this.canvas.height, Math.max(0.01, camera.distance / 1000), Math.max(100, camera.distance * 100));
    return multiply(projection, lookAt(eye, camera.center));
  }
  drawGpu(gpu, world, color, mode = 0) {
    const gl = this.gl; gl.bindVertexArray(gpu.vao); gl.uniformMatrix4fv(this.locations.model, false, new Float32Array(world));
    gl.uniform4fv(this.locations.color, color); gl.uniform1i(this.locations.mode, mode);
    if (gpu.lines) gl.drawArrays(gl.LINES, 0, gpu.count);
    else if (gpu.points) gl.drawArrays(gl.POINTS, 0, gpu === this.pointGpu ? Math.floor(gpu.count * (this.pointSettings?.fraction ?? 1)) : gpu.count);
    else gl.drawElements(gl.TRIANGLES, gpu.count, gl.UNSIGNED_INT, 0);
  }
  draw() {
    if (!this.gl || !this.canvas.width) return;
    const gl = this.gl, dark = document.documentElement.dataset.mode === 'dark';
    gl.viewport(0, 0, this.canvas.width, this.canvas.height); gl.clearColor(...(dark ? [0.11, 0.12, 0.15] : [0.91, 0.93, 0.95]), 1); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.useProgram(this.program); this.viewProjection = this.matrices(); gl.uniformMatrix4fv(this.locations.viewProjection, false, new Float32Array(this.viewProjection));
    gl.uniform1f(this.locations.sliceHeight, Number.isFinite(this.pointSettings?.sliceHeight) ? this.pointSettings.sliceHeight : 1e30);
    for (const node of this.nodes || []) {
      const mesh = this.meshes.get(node.definition.assetHash); if (!mesh) continue;
      if (this.pointGpu && node.id === this.workspace?.cam?.plan?.sourceNodeId) continue;
      const selected = node.id === this.workspace?.selection?.nodeId;
      this.drawGpu(mesh.gpu, node.world, selected ? [0.52, 0.65, 1, 1] : mesh.data.points ? [0.28, 0.65, 0.91, 0.85] : [0.88, 0.78, 0.59, 1], mesh.data.points ? 2 : 0);
    }
    if (this.pointGpu) this.drawGpu(this.pointGpu, identity(), [0.18, 0.58, 0.92, 1], 2);
    if (this.glassGpu) this.drawGpu(this.glassGpu, identity(), [0.25, 0.65, 0.82, 0.6], 3);
    gl.depthMask(false);
    for (const item of this.textures) { gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, item.texture); gl.uniform1i(this.locations.artwork, 0); for (const world of item.worlds) this.drawGpu(item.gpu, world, [1, 1, 1, 1], 1); }
    gl.depthMask(true); gl.bindVertexArray(null);
  }
  move(event) {
    if (!this.drag) return;
    const dx = event.clientX - this.drag.x, dy = event.clientY - this.drag.y;
    if (Math.hypot(dx, dy) > 3) this.drag.moved = true;
    if (this.drag.pan) {
      const camera = this.drag.camera, right = [Math.cos(camera.yaw), Math.sin(camera.yaw), 0], up = [-Math.sin(camera.yaw) * Math.sin(camera.pitch), Math.cos(camera.yaw) * Math.sin(camera.pitch), Math.cos(camera.pitch)];
      this.camera.center = add(camera.center, add(scale(right, -dx * camera.distance / this.canvas.clientHeight), scale(up, dy * camera.distance / this.canvas.clientHeight)));
    } else { this.camera.yaw = this.drag.camera.yaw - dx * 0.008; this.camera.pitch = Math.max(-1.5, Math.min(1.5, this.drag.camera.pitch + dy * 0.008)); }
    this.draw();
  }
  pick(event) {
    if (!this.workspace || this.workspace.proposalId) return;
    const rect = this.canvas.getBoundingClientRect(), x = (event.clientX - rect.left) / rect.width * 2 - 1, y = 1 - (event.clientY - rect.top) / rect.height * 2;
    const inv = inverse(this.viewProjection), near = transform(inv, [x, y, -1]), far = transform(inv, [x, y, 1]);
    const origin = scale(near.slice(0, 3), 1 / near[3]), end = scale(far.slice(0, 3), 1 / far[3]), direction = normalize(subtract(end, origin));
    let closest = Infinity, selected = null;
    for (const node of this.nodes) {
      const mesh = this.meshes.get(node.definition.assetHash)?.data;
      if (!mesh?.indices) continue;
      const worldInverse = inverse(node.world), localOrigin = transform(worldInverse, origin).slice(0, 3), localDirection = transform(worldInverse, direction, 0).slice(0, 3);
      for (let i = 0; i < mesh.indices.length; i += 3) {
        const points = [...mesh.indices.subarray(i, i + 3)].map(index => [...mesh.positions.subarray(index * 3, index * 3 + 3)]);
        const distance = rayTriangle(localOrigin, localDirection, ...points);
        if (distance < closest) { closest = distance; selected = node; }
      }
    }
    this.request('studio.select', { nodeId: selected?.id || '', objectId: '' }).catch(this.onError);
  }
  dispose() { this.observer.disconnect(); for (const value of this.meshes.values()) this.deleteGpu(value.gpu); for (const value of this.textures) { this.gl.deleteTexture(value.texture); this.deleteGpu(value.gpu); } if (this.pointGpu) this.deleteGpu(this.pointGpu); if (this.glassGpu) this.deleteGpu(this.glassGpu); this.gl.deleteProgram(this.program); }
}
