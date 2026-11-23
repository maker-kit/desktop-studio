import { objectPath, objectTransform, paintArtwork, surfaceObjects } from './artwork.mjs';
import { decodeMesh, inverse, surfaceFor, transform } from './geometry.mjs';
import { toolpathPreview } from './cbor.mjs';
import { selectedIds, artworkBounds } from './selection.mjs';

export class Canvas2d {
  constructor(canvas, { request, assets, onError, onSelection }) {
    this.canvas = canvas; this.context = canvas.getContext('2d');
    this.request = request; this.assets = assets; this.onError = onError; this.onSelection = onSelection;
    this.view = { scale: 1, x: 0, y: 0 }; this.tool = 'select'; this.space = false;
    this.observer = new ResizeObserver(() => this.resize()); this.observer.observe(canvas);
    canvas.addEventListener('wheel', event => this.wheel(event), { passive: false });
    canvas.addEventListener('pointerdown', event => this.down(event));
    canvas.addEventListener('pointermove', event => this.move(event));
    canvas.addEventListener('pointerup', event => this.up(event));
    canvas.addEventListener('pointercancel', () => { this.drag = null; this.draw(); });
    canvas.addEventListener('dblclick', event => this.doubleClick(event));
    canvas.addEventListener('contextmenu', event => event.preventDefault());
  }
  update(workspace) {
    const key = `${workspace?.id}:${workspace?.epoch}:${workspace?.proposalId || ''}:${workspace?.layout?.photo?.id || ''}:${workspace?.view?.mode === 'surface' ? workspace?.selection?.nodeId : 'canvas'}`;
    this.workspace = workspace;
    if (this.camPreview && (this.camPreview.id !== workspace?.cam?.id || workspace?.cam?.sourceRevision !== workspace?.revision)) {
      this.camPreview = null; delete this.canvas.dataset.camPreview;
    }
    this.surface = workspace?.view?.mode === 'surface' ? surfaceFor(workspace) : null;
    this.source = { id: workspace?.id, proposalId: workspace?.proposalId };
    const scene = workspace?.scene || {};
    this.photo = !this.surface ? scene.objects?.find(o => o.extensions?.cavoPhotoContext) : null;
    if (!this.photo) delete this.canvas.dataset.photoPreview;
    const bound = new Set((scene.space3d?.surfaceBindings || []).flatMap(value => value.objectIds || []));
    const visibleLayers = new Set((scene.layers || []).filter(layer => layer.visible !== false).map(layer => layer.id));
    this.objects = (this.surface ? surfaceObjects(scene, this.surface) : (scene.objects || []).filter(value => !bound.has(value.id)))
      .filter(value => !value.extensions?.cavoPhotoContext && (!scene.layers?.length || visibleLayers.has(value.layerId)));
    const photoWorkspace = this.photo?.extensions.cavoPhotoContext.calibration?.workspace;
    this.bounds = this.camPreview?.data.bounds || this.surface?.boundsMm || { min: [0, 0], max: photoWorkspace ? [photoWorkspace.width_mm, photoWorkspace.height_mm] : [scene.canvas?.width || 500, scene.canvas?.height || 300] };
    if (key !== this.key) { this.key = key; this.fit(); }
    this.loadSurface(); this.draw();
  }
  async showCam(enabled, fraction = 1) {
    this.camSequence = (this.camSequence || 0) + 1;
    const sequence = this.camSequence;
    if (!enabled) { this.camPreview = null; delete this.canvas.dataset.camPreview; this.update(this.workspace); this.needsCamFit = true; return; }
    if (!Number.isFinite(fraction) || fraction < 0 || fraction > 1) throw new Error('软件路径比例无效');
    const cam = this.workspace.cam;
    if (cam?.state !== 'ready' || cam.target === 'glass' || cam.sourceRevision !== this.workspace.revision) throw new Error('SDK 路径预览已过期');
    const first = this.camPreview?.id !== cam.id;
    if (first) {
      const source = `${this.workspace.id}:${this.workspace.epoch}:${this.workspace.revision}`;
      const data = toolpathPreview(await this.request('cam.preview', { artifactId: cam.id }), cam.plan);
      if (sequence !== this.camSequence) return;
      if (source !== `${this.workspace.id}:${this.workspace.epoch}:${this.workspace.revision}` || this.workspace.cam?.id !== cam.id) throw new Error('读取期间工程或加工计划已变化');
      this.camPreview = { id: cam.id, data };
    }
    const groups = new Map(), preview = this.camPreview;
    for (const segment of preview.data.segments.slice(0, Math.floor(preview.data.segments.length * fraction))) {
      const key = `${segment.motion}:${segment.operation}`, path = groups.get(key) || new Path2D();
      path.moveTo(...segment.from); path.lineTo(...segment.to); groups.set(key, path);
    }
    this.drag = null; preview.groups = groups; this.bounds = preview.data.bounds; this.canvas.dataset.camPreview = cam.id;
    this.canvas.dataset.camFraction = String(fraction); this.needsCamFit = first; this.draw();
  }
  async loadSurface() {
    if (!this.surface) { this.surfaceMesh = null; this.surfaceMeshKey = ''; return; }
    const scene = this.workspace.scene, definition = scene.space3d?.definitions?.find(value => value.id === this.surface.definitionId)
      || scene.space3d?.definitions?.find(value => value.id === scene.space3d?.nodes?.find(value => value.id === this.surface.nodeId)?.definitionId);
    if (!definition?.assetHash) return;
    const meshKey = `${this.key}:${definition.assetHash}:${JSON.stringify(this.surface.planeToDefinition)}`;
    if (meshKey === this.surfaceMeshKey) return;
    this.surfaceMeshKey = meshKey; this.surfaceMesh = null;
    const key = this.key, frame = this.surface.planeToDefinition;
    try {
      const mesh = decodeMesh(await this.assets.read(definition.assetHash, this.source));
      if (key !== this.key || meshKey !== this.surfaceMeshKey) return;
      const intoPlane = inverse(frame), path = new Path2D();
      for (let index = 0; index < mesh.indices.length; index += 3) {
        const points = [...mesh.indices.subarray(index, index + 3)].map(i => transform(intoPlane, mesh.positions.subarray(i * 3, i * 3 + 3)));
        if (points.some(point => Math.abs(point[2]) > 1e-3)) continue;
        const area = (points[1][0] - points[0][0]) * (points[2][1] - points[0][1]) - (points[1][1] - points[0][1]) * (points[2][0] - points[0][0]);
        if (area < 0) [points[1], points[2]] = [points[2], points[1]];
        path.moveTo(points[0][0], points[0][1]); path.lineTo(points[1][0], points[1][1]); path.lineTo(points[2][0], points[2][1]); path.closePath();
      }
      this.surfaceMesh = path; this.draw();
    } catch (error) { if (key === this.key) this.onError(error); }
  }
  resize() {
    const rect = this.canvas.getBoundingClientRect(), ratio = window.devicePixelRatio || 1;
    this.width = rect.width; this.height = rect.height;
    this.canvas.width = Math.max(1, Math.round(rect.width * ratio)); this.canvas.height = Math.max(1, Math.round(rect.height * ratio));
    if (!this.fitted && this.width > 0) this.fit(); else this.draw();
  }
  fit() {
    const { min, max } = this.bounds || { min: [0, 0], max: [500, 300] };
    if (!(this.width > 0 && this.height > 0)) return;
    const scale = Math.min((this.width - 100) / (max[0] - min[0]), (this.height - 100) / (max[1] - min[1]));
    this.view = { scale: Math.max(0.01, scale), x: this.width / 2 - (min[0] + max[0]) / 2 * scale,
      y: this.height / 2 - (min[1] + max[1]) / 2 * scale };
    this.fitted = true; this.draw();
  }
  draw() {
    if (!this.context || !this.width) return;
    this.accent = getComputedStyle(this.canvas).getPropertyValue('--primary').trim();
    const c = this.context, ratio = window.devicePixelRatio || 1, { scale, x, y } = this.view;
    c.setTransform(ratio, 0, 0, ratio, 0, 0); c.clearRect(0, 0, this.width, this.height);
    c.fillStyle = getComputedStyle(this.canvas).getPropertyValue('--canvas').trim() || '#e9edf2'; c.fillRect(0, 0, this.width, this.height);
    c.save(); c.beginPath(); c.rect(22, 22, this.width - 22, this.height - 22); c.clip();
    c.translate(x, y); c.scale(scale, scale);
    const { min, max } = this.bounds || { min: [0, 0], max: [500, 300] };
    c.fillStyle = this.workspace?.scene?.canvas?.background || '#f7f4ee'; c.shadowColor = '#20273320'; c.shadowBlur = 16 / scale;
    const surfaceMesh = this.camPreview ? null : this.surfaceMesh;
    if (surfaceMesh) c.fill(surfaceMesh); else c.fillRect(min[0], min[1], max[0] - min[0], max[1] - min[1]);
    c.shadowBlur = 0;
    if (surfaceMesh) { c.strokeStyle = '#b1a692'; c.lineWidth = 0.7 / scale; c.stroke(surfaceMesh); }
    const objects = this.drag?.objects && this.drag.moved ? this.objects.map(object => this.drag.transforms.has(object.id)
      ? { ...object, transform: this.drag.transforms.get(object.id) } : object) : this.objects || [];
    if (this.camPreview) {
      for (const [key, path] of this.camPreview.groups) {
        const [motion, operation] = key.split(':'); c.setLineDash(motion === 'move' ? [3 / scale, 3 / scale] : []);
        c.strokeStyle = motion === 'move' ? '#8e9aaa' : ({ cut: '#d15a3f', engraveLine: '#327baf', engraveFill: '#239986', raster: '#52545f', router: '#a457ac' })[operation];
        c.lineWidth = (motion === 'move' ? .7 : 1.3) / scale; c.stroke(path);
      }
      c.setLineDash([]);
    } else {
      if (this.photo && this.photoVisible !== false) {
        const image = this.assets.image(this.photo.assetHash, this.source), metadata = this.photo.extensions.cavoPhotoContext;
        if (image?.width === metadata.width_px && image?.height === metadata.height_px) {
          paintArtwork(c, [this.photo], { scale, assets: this.assets, source: this.source, alpha: this.workspace.layout?.photo?.valid ? .85 : .35 });
          this.canvas.dataset.photoPreview = this.photo.id;
        }
      }
      paintArtwork(c, objects, { scale, assets: this.assets, source: this.source });
    }
    if (this.workspace && !this.camPreview) for (const selected of objects.filter(value => selectedIds(this.workspace).includes(value.id))) this.paintSelection(c, selected);
    if (this.drag?.marquee) {
      const [start, end] = this.drag.marquee; c.strokeStyle = this.accent; c.lineWidth = 1 / scale; c.fillStyle = this.accent + '22';
      c.fillRect(start[0], start[1], end[0] - start[0], end[1] - start[1]); c.strokeRect(start[0], start[1], end[0] - start[0], end[1] - start[1]);
    }
    if (this.drag?.ink?.length > 1) {
      c.beginPath(); this.drag.ink.forEach((point, index) => index ? c.lineTo(...point) : c.moveTo(...point));
      c.strokeStyle = '#253a52'; c.lineWidth = 0.8; c.lineCap = 'round'; c.lineJoin = 'round'; c.stroke();
    }
    if (this.drag?.shape) { c.strokeStyle = this.accent; c.lineWidth = 1 / scale; c.stroke(new Path2D(this.drag.shape)); }
    c.restore(); this.rulers(c);
  }
  paintSelection(c, object) {
    c.save(); c.transform(...objectTransform(object)); c.strokeStyle = this.accent; c.lineWidth = 1.7 / this.view.scale;
    if (object.kind === 'image') c.strokeRect(0, 0, object.widthMm, object.heightMm);
    else if (objectPath(object)) { c.setLineDash([4 / this.view.scale, 2 / this.view.scale]); c.stroke(objectPath(object)); }
    c.restore();
  }
  rulers(c) {
    c.fillStyle = getComputedStyle(this.canvas).getPropertyValue('--surface').trim() || '#fff';
    c.fillRect(0, 0, this.width, 22); c.fillRect(0, 0, 22, this.height);
    c.strokeStyle = '#8d98a844'; c.fillStyle = '#697586'; c.font = '9px system-ui'; c.lineWidth = 1;
    const raw = 65 / this.view.scale, magnitude = 10 ** Math.floor(Math.log10(raw)), step = [1, 2, 5, 10].find(value => value * magnitude >= raw) * magnitude;
    const startX = Math.floor(-this.view.x / this.view.scale / step) * step;
    const startY = Math.floor(-this.view.y / this.view.scale / step) * step;
    c.beginPath();
    for (let value = startX; ; value += step) {
      const x = this.view.x + value * this.view.scale; if (x > this.width) break; if (x < 22) continue;
      c.moveTo(x, 16); c.lineTo(x, 22); c.fillText(Number(value.toPrecision(5)).toString(), x + 3, 12);
    }
    for (let value = startY; ; value += step) {
      const y = this.view.y + value * this.view.scale; if (y > this.height) break; if (y < 22) continue;
      c.moveTo(16, y); c.lineTo(22, y); c.save(); c.translate(11, y - 3); c.rotate(-Math.PI / 2); c.fillText(Number(value.toPrecision(5)).toString(), 0, 0); c.restore();
    }
    c.stroke(); c.fillText('mm', 3, 12);
  }
  point(event) { const r = this.canvas.getBoundingClientRect(); return [event.clientX - r.left, event.clientY - r.top]; }
  world(point) { return [(point[0] - this.view.x) / this.view.scale, (point[1] - this.view.y) / this.view.scale]; }
  hit(point) {
    const c = this.context;
    c.save(); c.setTransform(1, 0, 0, 1, 0, 0);
    for (const object of [...(this.objects || [])].reverse()) {
      const matrix = new DOMMatrix(objectTransform(object)), local = new DOMPoint(...point).matrixTransform(matrix.inverse());
      if (object.kind === 'image' && local.x >= 0 && local.y >= 0 && local.x <= object.widthMm && local.y <= object.heightMm) { c.restore(); return object; }
      const path = objectPath(object); c.lineWidth = 8 / this.view.scale;
      if (path && (c.isPointInPath(path, local.x, local.y, object.fillRule === 'evenodd' ? 'evenodd' : 'nonzero') || c.isPointInStroke(path, local.x, local.y))) { c.restore(); return object; }
    }
    c.restore(); return null;
  }
  wheel(event) {
    event.preventDefault(); const point = this.point(event), world = this.world(point);
    if (event.ctrlKey || event.metaKey) {
      this.view.scale = Math.max(0.01, Math.min(500, this.view.scale * Math.exp(-event.deltaY * 0.008)));
      this.view.x = point[0] - world[0] * this.view.scale; this.view.y = point[1] - world[1] * this.view.scale;
    } else { this.view.x -= event.deltaX; this.view.y -= event.deltaY; }
    this.draw();
  }
  down(event) {
    if (!this.workspace) return;
    const pixel = this.point(event), point = this.world(pixel);
    this.canvas.setPointerCapture(event.pointerId);
    if (event.button === 1 || event.button === 2 || this.space || this.tool === 'pan') { this.drag = { pan: true, pixel, view: { ...this.view } }; return; }
    if (this.workspace.readOnly || this.workspace.proposalId || this.camPreview) return;
    if (this.tool === 'ink') { this.drag = { ink: [[...point, event.pressure || 0.5]], workspaceId: this.workspace.id, epoch: this.workspace.epoch, revision: this.workspace.revision }; return; }
    if (['rectangle', 'ellipse'].includes(this.tool)) { this.drag = { shapeStart: point, pixel, tool: this.tool, workspaceId: this.workspace.id, epoch: this.workspace.epoch, revision: this.workspace.revision }; return; }
    const object = this.hit(point);
    if (object?.extensions?.cavoRole === 'nameplate' && this.workspace.layout?.locked) return;
    this.onSelection?.(object);
    const selected = selectedIds(this.workspace), toggle = event.shiftKey || event.metaKey;
    const ids = object ? toggle ? selected.includes(object.id) ? selected.filter(id => id !== object.id) : [...selected, object.id]
      : selected.includes(object.id) ? [...selected.filter(id => id !== object.id), object.id] : [object.id] : toggle ? selected : [];
    this.request('studio.select', { objectIds: ids, nodeId: object?.extensions?.partId || '' }).catch(this.onError);
    const frozen = { workspaceId: this.workspace.id, epoch: this.workspace.epoch, revision: this.workspace.revision };
    if (object && !toggle) this.drag = { objects: this.objects.filter(o => ids.includes(o.id)), pixel, point, transforms: new Map(), ...frozen };
    else if (!object) this.drag = { marquee: [point, point], pixel, baseIds: ids, ...frozen };
  }
  move(event) {
    if (!this.drag) { this.canvas.style.cursor = this.tool === 'pan' ? 'grab' : this.tool === 'select' ? 'default' : 'crosshair'; return; }
    const pixel = this.point(event), point = this.world(pixel), drag = this.drag;
    if (drag.pan) { this.view.x = drag.view.x + pixel[0] - drag.pixel[0]; this.view.y = drag.view.y + pixel[1] - drag.pixel[1]; }
    else if (drag.ink) drag.ink.push([...point, event.pressure || 0.5]);
    else if (drag.shapeStart) {
      const [x, y] = drag.shapeStart, w = point[0] - x, h = point[1] - y;
      const k = 0.5522847498307936, cx = x + w / 2, cy = y + h / 2, rx = w / 2, ry = h / 2;
      drag.shape = drag.tool === 'rectangle' ? `M${x} ${y} L${x+w} ${y} L${x+w} ${y+h} L${x} ${y+h} Z`
        : `M${cx+rx} ${cy} C${cx+rx} ${cy+k*ry} ${cx+k*rx} ${cy+ry} ${cx} ${cy+ry} C${cx-k*rx} ${cy+ry} ${cx-rx} ${cy+k*ry} ${cx-rx} ${cy} C${cx-rx} ${cy-k*ry} ${cx-k*rx} ${cy-ry} ${cx} ${cy-ry} C${cx+k*rx} ${cy-ry} ${cx+rx} ${cy-k*ry} ${cx+rx} ${cy} Z`;
    } else if (drag.marquee) { drag.marquee[1] = point; drag.moved = Math.hypot(pixel[0] - drag.pixel[0], pixel[1] - drag.pixel[1]) > 2;
    } else if (drag.objects && Math.hypot(pixel[0] - drag.pixel[0], pixel[1] - drag.pixel[1]) > 2) {
      drag.moved = true; drag.dxMm = point[0] - drag.point[0]; drag.dyMm = point[1] - drag.point[1];
      for (const object of drag.objects) { const transform = [...objectTransform(object)]; transform[4] += drag.dxMm; transform[5] += drag.dyMm; drag.transforms.set(object.id, transform); }
    }
    this.draw();
  }
  async up() {
    const drag = this.drag; this.drag = null; this.draw(); if (!drag) return;
    try {
      if (drag.objects && drag.moved) {
        if (drag.workspaceId !== this.workspace?.id || drag.epoch !== this.workspace?.epoch || drag.revision !== this.workspace?.revision) throw new Error('拖动期间工程已变化，请重新调整');
        await this.request('artwork.batch', { action: 'translate', ids: drag.objects.map(o => o.id), dxMm: drag.dxMm, dyMm: drag.dyMm,
          workspaceId: drag.workspaceId, epoch: drag.epoch, expectedRevision: drag.revision });
      } else if (drag.marquee && drag.moved) {
        if (drag.workspaceId !== this.workspace?.id || drag.epoch !== this.workspace?.epoch || drag.revision !== this.workspace?.revision) throw new Error('框选期间工程已变化');
        const [a, b] = drag.marquee, min = [Math.min(a[0], b[0]), Math.min(a[1], b[1])], max = [Math.max(a[0], b[0]), Math.max(a[1], b[1])];
        const ids = this.objects.filter(object => { const r = artworkBounds(object); return r.x <= max[0] && r.y <= max[1] && r.x + r.width >= min[0] && r.y + r.height >= min[1]; }).map(o => o.id);
        await this.request('studio.select', { objectIds: [...new Set([...drag.baseIds, ...ids])].slice(0, 256) });
      } else if (drag.ink?.length > 1) {
        if (drag.workspaceId !== this.workspace?.id || drag.epoch !== this.workspace?.epoch || drag.revision !== this.workspace?.revision) throw new Error('绘制期间工程已变化，请重新绘制');
        const { min, max } = this.bounds;
        await this.request('artwork.ink', { boundsMm: [min[0], min[1], max[0] - min[0], max[1] - min[1]], strokes: [{ points: drag.ink, widthMm: 0.8, rgba16: [9500, 14500, 21000, 65535], eraser: false }], expectedRevision: drag.revision });
      } else if (drag.shape) await this.request('artwork.addPath', { pathD: drag.shape, workspaceId: drag.workspaceId, epoch: drag.epoch, expectedRevision: drag.revision });
    } catch (error) { this.onError(error); }
  }
  doubleClick(event) { if (this.camPreview) return; const object = this.hit(this.world(this.point(event))); if (object?.kind === 'text') this.onSelection?.(object, true); }
  dispose() { this.observer.disconnect(); }
}
