import { Application, Container, Graphics, Sprite, Texture } from 'pixi.js';
import type { Geometry2D, LaserJob, Point, Rect, SceneObject, SceneState, Transform } from '../core/types';
import { geometryBounds, pointInPolygon, transformGeometry } from '../core/geometry';
import type { IRenderer, SceneView } from './types';
import { documentVarReader, readCanvasPalette, type CanvasPalette, type CanvasTheme } from './palette';
import { watchHostResize, type Size } from './resize';

interface ViewportState {
  zoom: number;
  offsetX: number;
  offsetY: number;
}

/** 位图对象的像素源（R9a）：由 UI 层解码（并应用图像调节）后交给渲染器，渲染器只负责画。 */
export interface BitmapSource {
  image: CanvasImageSource;
  /** 内容标识（资产 + 调节参数）；变了才重建纹理。 */
  key: string;
}

interface ObjectEntry {
  container: Container;
  graphic: Graphics;
  /** 位图像素层（在轮廓之下）；按对象缩放/旋转摆放。 */
  bitmap?: { holder: Container; sprite: Sprite; key: string };
  /** 烘焙进 graphic 的几何/变换快照；用于判断是否需要重建。 */
  geometry: Geometry2D;
  rotation: number;
  scaleX: number;
  scaleY: number;
  selected: boolean;
  paletteVersion: number;
}

export class PixiRenderer implements IRenderer {
  readonly app = new Application();
  private bitmaps = new Map<string, BitmapSource>();
  private world = new Container();
  private plate = new Graphics();
  private grid = new Graphics();
  private content = new Container();
  private overlay = new Graphics();
  private scene: SceneState | null = null;
  private selection = new Set<string>();
  private preview: LaserJob | null = null;
  private view: ViewportState = { zoom: 1, offsetX: 0, offsetY: 0 };
  private palette: CanvasPalette = readCanvasPalette(() => '', 'dark');
  private stopResize: (() => void) | null = null;
  private nodeEdit: { points: Point[]; selected: number; marked?: number[] } | null = null;
  private measure: { from: Point; to: Point } | null = null;
  private marquee: Rect | null = null;
  /** 指针悬停/拖拽中的缩放手柄：在辅助层上放大高亮。 */
  private hotHandle: { id: string; corner: 'tl' | 'tr' | 'bl' | 'br' } | null = null;
  /** 缩放预览中的对象世界包围盒（未落库），高亮手柄据此跟随鼠标。 */
  private previewBounds = new Map<string, Rect>();
  /** 正在原地编辑的文字对象：画布上暂时隐藏，由编辑框接替显示。 */
  private hidden = new Set<string>();
  private entries = new Map<string, ObjectEntry>();
  private paletteVersion = 0;
  private plateWidth = -1;
  private plateHeight = -1;
  private platePaletteVersion = -1;
  private previewMoved = new Set<string>();
  private previewRebuilt = new Set<string>();

  async init(host: HTMLElement): Promise<void> {
    await this.app.init({
      background: this.palette.appBackground,
      antialias: true,
      resolution: Math.min(window.devicePixelRatio || 1, 2),
      autoDensity: true,
      preference: 'webgl',
    });
    host.appendChild(this.app.canvas);
    this.app.stage.addChild(this.world);
    this.world.addChild(this.plate, this.grid, this.content, this.overlay);
    this.app.canvas.style.display = 'block';
    this.stopResize = watchHostResize(host, (size) => this.resizeTo(size));
  }

  dispose(): void {
    this.stopResize?.();
    this.stopResize = null;
  }

  private resizeTo(size: Size): void {
    if (this.app.screen.width === size.width && this.app.screen.height === size.height) return;
    const resolution = Math.min(window.devicePixelRatio || 1, 2);
    this.app.renderer.resize(size.width, size.height, resolution);
    this.fit();
  }

  setTheme(theme: CanvasTheme): void {
    this.palette = readCanvasPalette(documentVarReader(), theme);
    if (this.app.renderer) this.app.renderer.background.color = this.palette.appBackground;
    this.paletteVersion += 1;
    this.drawPlateAndGrid();
    this.syncScene();
    this.drawOverlay();
  }

  setScene(scene: SceneState): void {
    this.scene = scene;
    this.syncScene();
  }

  render(view: SceneView): void {
    this.scene = view.scene;
    this.selection = new Set(view.selection);
    this.syncScene();
  }

  previewLaserJob(job: LaserJob | null): void {
    this.setPreview(job);
  }

  setSelection(ids: string[]): void {
    this.selection = new Set(ids);
    this.syncScene();
  }

  setPreview(job: LaserJob | null): void {
    this.preview = job;
    this.drawOverlay();
  }

  fit(): void {
    if (!this.scene) return;
    const screenWidth = this.app.screen.width;
    const screenHeight = this.app.screen.height;
    const canvas = this.scene.canvas;
    const zoom = Math.min((screenWidth - 80) / canvas.width, (screenHeight - 80) / canvas.height);
    this.view = {
      zoom: Math.max(0.2, zoom),
      offsetX: (screenWidth - canvas.width * zoom) / 2,
      offsetY: (screenHeight - canvas.height * zoom) / 2,
    };
    this.applyView();
    this.drawPlateAndGrid();
    this.refreshSelected();
    this.drawOverlay();
  }

  zoomBy(factor: number, anchor?: Point): void {
    if (!this.scene) return;
    const screenAnchor = anchor ?? { x: this.app.screen.width / 2, y: this.app.screen.height / 2 };
    const worldAnchor = this.screenToWorld(screenAnchor.x, screenAnchor.y);
    const nextZoom = Math.max(0.2, Math.min(8, this.view.zoom * factor));
    this.view.zoom = nextZoom;
    this.view.offsetX = screenAnchor.x - worldAnchor.x * nextZoom;
    this.view.offsetY = screenAnchor.y - worldAnchor.y * nextZoom;
    this.applyView();
    this.refreshSelected();
    this.drawOverlay();
  }

  panBy(deltaX: number, deltaY: number): void {
    this.view.offsetX += deltaX;
    this.view.offsetY += deltaY;
    this.applyView();
  }

  setNodeEdit(state: { points: Point[]; selected: number; marked?: number[] } | null): void {
    this.nodeEdit = state;
    this.drawOverlay();
  }

  /** 测距辅助层：画两点连线（只读，不入场景）。null 清除。 */
  setMeasure(state: { from: Point; to: Point } | null): void {
    this.measure = state;
    this.drawOverlay();
  }

  setHidden(ids: string[]): void {
    this.hidden = new Set(ids);
    this.syncScene();
  }

  setHotHandle(handle: { id: string; corner: 'tl' | 'tr' | 'bl' | 'br' } | null): void {
    if (handle?.id === this.hotHandle?.id && handle?.corner === this.hotHandle?.corner) return;
    this.hotHandle = handle;
    this.drawOverlay();
  }

  /** 高亮手柄此刻画在哪里（client 坐标；E2E 断言“跟随鼠标”用）。 */
  hotHandleClient(): Point | null {
    const object = this.hotHandle ? this.scene?.objects.get(this.hotHandle.id) : undefined;
    if (!object || !this.hotHandle) return null;
    const b = this.previewBounds.get(object.id) ?? this.objectWorldBounds(object);
    const c = this.hotHandle.corner;
    return this.worldToClient({
      x: c === 'tl' || c === 'bl' ? b.x : b.x + b.width,
      y: c === 'tl' || c === 'tr' ? b.y : b.y + b.height,
    });
  }

  /** 当前高亮的手柄（E2E 断言用）。 */
  hotHandleCorner(): string | null {
    return this.hotHandle?.corner ?? null;
  }

  /** 框选的临时矩形（世界坐标）。null 清除。 */
  setMarquee(rect: Rect | null): void {
    this.marquee = rect;
    this.drawOverlay();
  }

  /** 交互预览：只平移受影响对象的容器，不重建任何 Graphics。 */
  previewTranslate(ids: string[], dx: number, dy: number): void {
    if (!this.scene) return;
    for (const id of ids) {
      const entry = this.entries.get(id);
      const object = this.scene.objects.get(id);
      if (!entry || !object) continue;
      entry.container.position.set(object.transform.x + dx, object.transform.y + dy);
      this.previewMoved.add(id);
    }
  }

  /** 设置/清除某对象的位图像素（R9a）。图像调节的实时预览也走这里。 */
  setBitmap(id: string, source: BitmapSource | null): void {
    if (source) this.bitmaps.set(id, source);
    else this.bitmaps.delete(id);
    const entry = this.entries.get(id);
    const object = this.scene?.objects.get(id);
    if (entry && object) this.syncBitmap(entry, object, object.transform);
  }

  /** 对象此刻在画布上的绘制位置（容器平移量；E2E 断言“松手不弹回”用）。 */
  renderedPosition(id: string): Point | null {
    const entry = this.entries.get(id);
    return entry ? { x: entry.container.position.x, y: entry.container.position.y } : null;
  }

  /** 已画出像素的位图对象数（E2E 断言用）。 */
  bitmapCount(): number {
    let count = 0;
    for (const entry of this.entries.values()) if (entry.bitmap) count += 1;
    return count;
  }

  private syncBitmap(entry: ObjectEntry, object: SceneObject, transform: Transform): void {
    const source = this.bitmaps.get(object.id);
    if (!source) {
      if (entry.bitmap) {
        entry.bitmap.holder.destroy({ children: true, texture: true, textureSource: true });
        entry.bitmap = undefined;
      }
      return;
    }
    if (!entry.bitmap || entry.bitmap.key !== source.key) {
      entry.bitmap?.holder.destroy({ children: true, texture: true, textureSource: true });
      const holder = new Container();
      const sprite = new Sprite(Texture.from(source.image as any));
      holder.addChild(sprite);
      entry.container.addChildAt(holder, 0);
      entry.bitmap = { holder, sprite, key: source.key };
    }
    // 几何是图片外框（局部 mm，从 0,0 起）；容器的缩放→旋转顺序与 transformPoint 一致。
    const local = geometryBounds(object.geometry);
    const { holder, sprite } = entry.bitmap;
    sprite.position.set(local.x, local.y);
    sprite.width = local.width;
    sprite.height = local.height;
    holder.scale.set(transform.scaleX, transform.scaleY);
    holder.rotation = (transform.rotation * Math.PI) / 180;
  }

  /** 交互预览：只重建被缩放的单个对象（旋转/缩放无法用容器平移表达）。 */
  previewTransform(id: string, transform: Transform): void {
    if (!this.scene) return;
    const entry = this.entries.get(id);
    const object = this.scene.objects.get(id);
    if (!entry || !object) return;
    const geometry = transformGeometry(object.geometry, { ...transform, x: 0, y: 0 });
    entry.graphic.clear();
    drawGeometry(entry.graphic, geometry, entry.selected, this.palette, !this.bitmaps.has(id));
    this.syncBitmap(entry, object, transform);
    if (entry.selected) this.drawSelection(entry.graphic, geometryBounds(geometry));
    entry.container.position.set(transform.x, transform.y);
    this.previewRebuilt.add(id);
    const local = geometryBounds(geometry);
    this.previewBounds.set(id, { ...local, x: local.x + transform.x, y: local.y + transform.y });
    if (this.hotHandle?.id === id) this.drawOverlay();
  }

  /** 结束交互预览，回到 store 里的真实状态。 */
  clearPreview(): void {
    for (const id of this.previewRebuilt) {
      const entry = this.entries.get(id);
      const object = this.scene?.objects.get(id);
      if (entry && object) this.rebuildEntry(entry, object, this.selection.has(id));
    }
    for (const id of this.previewMoved) {
      const entry = this.entries.get(id);
      const object = this.scene?.objects.get(id);
      if (entry && object) entry.container.position.set(object.transform.x, object.transform.y);
    }
    this.previewRebuilt.clear();
    this.previewMoved.clear();
    if (this.previewBounds.size > 0) {
      this.previewBounds.clear();
      this.drawOverlay();
    }
  }

  worldToScreen(point: Point): Point {
    return {
      x: point.x * this.view.zoom + this.view.offsetX,
      y: point.y * this.view.zoom + this.view.offsetY,
    };
  }

  screenToWorld(screenX: number, screenY: number): Point {
    return {
      x: (screenX - this.view.offsetX) / this.view.zoom,
      y: (screenY - this.view.offsetY) / this.view.zoom,
    };
  }

  clientToWorld(clientX: number, clientY: number): Point {
    const rect = this.app.canvas.getBoundingClientRect();
    return this.screenToWorld(clientX - rect.left, clientY - rect.top);
  }

  /** 世界坐标 → 浏览器 client 坐标（只读，供 e2e 定位手柄做拖拽）。 */
  worldToClient(point: Point): Point {
    const rect = this.app.canvas.getBoundingClientRect();
    const screen = this.worldToScreen(point);
    return { x: screen.x + rect.left, y: screen.y + rect.top };
  }

  getZoom(): number {
    return this.view.zoom;
  }

  backgroundHex(): number {
    return this.palette.appBackground;
  }

  screenSize(): { width: number; height: number } {
    return { width: this.app.screen.width, height: this.app.screen.height };
  }

  hitTest(point: Point): SceneObject | null {
    if (!this.scene) return null;
    const objects = [...this.scene.objects.values()];
    for (let index = objects.length - 1; index >= 0; index -= 1) {
      const object = objects[index];
      const layer = this.scene.layers.find((item) => item.id === object.layerId);
      if (!layer?.visible || layer.locked) continue;
      const world = transformGeometry(object.geometry, object.transform);
      // 文字按整块包围盒命中：字与字、词与词之间的空隙也能点中（否则点空格处会落空）。
      if (object.text) {
        const box = geometryBounds(world);
        const pad = 2 / this.view.zoom;
        if (point.x >= box.x - pad && point.x <= box.x + box.width + pad && point.y >= box.y - pad && point.y <= box.y + box.height + pad) return object;
        continue;
      }
      if (pointInObject(point, world, 2 / this.view.zoom)) return object;
    }
    return null;
  }

  objectWorldBounds(object: SceneObject): Rect {
    return geometryBounds(transformGeometry(object.geometry, object.transform));
  }

  /**
   * 命中选中框四角手柄（只读，供交互层做拖拽缩放）。仅单选时有效。
   * 命中半径按 zoom 换算（屏幕恒定像素），与 drawSelection 画的四角一致。
   * 旋转对象（rotation≠0）不命中：缩放数学按无旋转 AABB 推导，旋转下角点不跟手，
   * 故本期对旋转对象不启用手柄缩放（spec：不做旋转手柄）。
   */
  hitTestHandle(point: Point): { id: string; corner: 'tl' | 'tr' | 'bl' | 'br' } | null {
    if (!this.scene || this.selection.size !== 1) return null;
    const id = [...this.selection][0];
    const object = this.scene.objects.get(id);
    if (!object) return null;
    if (object.transform.rotation !== 0) return null;
    const layer = this.scene.layers.find((item) => item.id === object.layerId);
    if (!layer?.visible || layer.locked) return null;
    const bounds = this.objectWorldBounds(object);
    // 命中范围略大于手柄（屏幕 8px），更容易抓住。
    const radius = 8 / this.view.zoom;
    const corners: Array<{ corner: 'tl' | 'tr' | 'bl' | 'br'; x: number; y: number }> = [
      { corner: 'tl', x: bounds.x, y: bounds.y },
      { corner: 'tr', x: bounds.x + bounds.width, y: bounds.y },
      { corner: 'bl', x: bounds.x, y: bounds.y + bounds.height },
      { corner: 'br', x: bounds.x + bounds.width, y: bounds.y + bounds.height },
    ];
    for (const handle of corners) {
      if (Math.abs(point.x - handle.x) <= radius && Math.abs(point.y - handle.y) <= radius) {
        return { id, corner: handle.corner };
      }
    }
    return null;
  }

  private applyView(): void {
    this.world.position.set(this.view.offsetX, this.view.offsetY);
    this.world.scale.set(this.view.zoom);
  }

  /** 底板与网格只随画布尺寸/主题变化重画，平移缩放不再触碰。 */
  private drawPlateAndGrid(): void {
    const scene = this.scene;
    if (!scene) return;
    const canvas = scene.canvas;
    if (
      this.plateWidth === canvas.width
      && this.plateHeight === canvas.height
      && this.platePaletteVersion === this.paletteVersion
    ) return;
    this.plateWidth = canvas.width;
    this.plateHeight = canvas.height;
    this.platePaletteVersion = this.paletteVersion;

    this.plate.clear();
    this.plate.rect(0, 0, canvas.width, canvas.height).fill({ color: this.palette.plate }).stroke({ color: this.palette.plateStroke, width: 1 });

    this.grid.clear();
    for (let x = 0; x <= canvas.width; x += 10) {
      const major = x % 50 === 0;
      this.grid.moveTo(x, 0).lineTo(x, canvas.height).stroke({ color: major ? this.palette.gridMajor : this.palette.gridMinor, width: major ? 1 : 0.6 });
    }
    for (let y = 0; y <= canvas.height; y += 10) {
      const major = y % 50 === 0;
      this.grid.moveTo(0, y).lineTo(canvas.width, y).stroke({ color: major ? this.palette.gridMajor : this.palette.gridMinor, width: major ? 1 : 0.6 });
    }
  }

  /** 场景差分：只增删/重建发生变化的单个对象，平移只改容器位置。 */
  private syncScene(): void {
    const scene = this.scene;
    if (!scene) return;
    this.drawPlateAndGrid();

    const layerVisible = new Map<string, boolean>();
    for (const layer of scene.layers) layerVisible.set(layer.id, layer.visible);

    const seen = new Set<string>();
    let index = 0;
    for (const object of scene.objects.values()) {
      seen.add(object.id);
      const selected = this.selection.has(object.id);
      let entry = this.entries.get(object.id);
      if (!entry) {
        entry = this.createEntry();
        this.entries.set(object.id, entry);
        if (index < this.content.children.length) this.content.addChildAt(entry.container, index);
        else this.content.addChild(entry.container);
        this.rebuildEntry(entry, object, selected);
      } else if (
        entry.geometry !== object.geometry
        || entry.rotation !== object.transform.rotation
        || entry.scaleX !== object.transform.scaleX
        || entry.scaleY !== object.transform.scaleY
        || entry.selected !== selected
        || entry.paletteVersion !== this.paletteVersion
      ) {
        this.rebuildEntry(entry, object, selected);
      }
      // 平移不触发重建，位置每次同步都按当前坐标写回（交互预览中的对象除外）。
      if (!this.previewMoved.has(object.id) && !this.previewRebuilt.has(object.id)) {
        entry.container.position.set(object.transform.x, object.transform.y);
      }
      entry.container.visible = Boolean(layerVisible.get(object.layerId)) && !this.hidden.has(object.id);
      // “执行”关闭的对象仍可见、可编辑，但淡化以区分（R4）。
      entry.container.alpha = object.output === false ? 0.35 : 1;
      index += 1;
    }

    for (const [id, entry] of this.entries) {
      if (seen.has(id)) continue;
      entry.container.removeFromParent();
      entry.bitmap?.holder.destroy({ children: true, texture: true, textureSource: true });
      entry.container.destroy({ children: true });
      this.entries.delete(id);
      this.bitmaps.delete(id);
      this.previewMoved.delete(id);
      this.previewRebuilt.delete(id);
    }
  }

  private createEntry(): ObjectEntry {
    const container = new Container();
    const graphic = new Graphics();
    container.addChild(graphic);
    return {
      container,
      graphic,
      geometry: { closed: [], open: [], unit: 'mm', origin: { x: 0, y: 0 } },
      rotation: 0,
      scaleX: 1,
      scaleY: 1,
      selected: false,
      paletteVersion: -1,
    };
  }

  /** 平移烘焙进 container.position，旋转/缩放烘焙进图形坐标，与旧全量渲染一致。 */
  private rebuildEntry(entry: ObjectEntry, object: SceneObject, selected: boolean): void {
    const geometry = transformGeometry(object.geometry, {
      x: 0,
      y: 0,
      rotation: object.transform.rotation,
      scaleX: object.transform.scaleX,
      scaleY: object.transform.scaleY,
    });
    entry.graphic.clear();
    drawGeometry(entry.graphic, geometry, selected, this.palette, !this.bitmaps.has(object.id));
    if (selected) this.drawSelection(entry.graphic, geometryBounds(geometry));
    this.syncBitmap(entry, object, object.transform);
    entry.container.position.set(object.transform.x, object.transform.y);
    entry.geometry = object.geometry;
    entry.rotation = object.transform.rotation;
    entry.scaleX = object.transform.scaleX;
    entry.scaleY = object.transform.scaleY;
    entry.selected = selected;
    entry.paletteVersion = this.paletteVersion;
  }

  /** 缩放只影响选中框线宽，重画选中对象即可。 */
  private refreshSelected(): void {
    if (!this.scene) return;
    for (const id of this.selection) {
      const entry = this.entries.get(id);
      const object = this.scene.objects.get(id);
      if (entry && object) this.rebuildEntry(entry, object, true);
    }
  }

  private drawOverlay(): void {
    this.overlay.clear();
    if (this.nodeEdit) {
      const size = 7 / this.view.zoom;
      const marked = new Set(this.nodeEdit.marked ?? []);
      this.nodeEdit.points.forEach((point, index) => {
        const selected = index === this.nodeEdit!.selected;
        const isMarked = marked.has(index);
        const fill = selected ? '#ffd166' : isMarked ? '#8ecae6' : this.palette.plate;
        const stroke = selected ? '#ffb703' : isMarked ? '#219ebc' : this.palette.selection;
        this.overlay
          .rect(point.x - size / 2, point.y - size / 2, size, size)
          .fill({ color: fill })
          .stroke({ color: stroke, width: 1.2 / this.view.zoom });
      });
    }
    if (this.measure) {
      const { from, to } = this.measure;
      dashedPolyline(this.overlay, [from, to], false, this.view.zoom);
      this.overlay.stroke({ color: this.palette.guide, width: 1 / this.view.zoom, alpha: 0.9 });
      const dot = 5 / this.view.zoom;
      for (const point of [from, to]) {
        this.overlay.circle(point.x, point.y, dot / 2).fill({ color: this.palette.guide, alpha: 0.9 });
      }
    }
    if (this.hotHandle) {
      const object = this.scene?.objects.get(this.hotHandle.id);
      if (object && this.selection.has(object.id)) {
        const b = this.previewBounds.get(object.id) ?? this.objectWorldBounds(object);
        const c = this.hotHandle.corner;
        const x = c === 'tl' || c === 'bl' ? b.x : b.x + b.width;
        const y = c === 'tl' || c === 'tr' ? b.y : b.y + b.height;
        const size = 9 / this.view.zoom;
        this.overlay.rect(x - size / 2, y - size / 2, size, size)
          .fill({ color: this.palette.selection })
          .stroke({ color: this.palette.plate, width: 1.5 / this.view.zoom });
      }
    }
    if (this.marquee) {
      const { x, y, width, height } = this.marquee;
      this.overlay.rect(x, y, width, height).fill({ color: this.palette.guide, alpha: 0.08 });
      dashedPolyline(this.overlay, [{ x, y }, { x: x + width, y }, { x: x + width, y: y + height }, { x, y: y + height }], true, this.view.zoom);
      this.overlay.stroke({ color: this.palette.guide, width: 1 / this.view.zoom, alpha: 0.9 });
    }
    if (this.preview) {
      for (const pass of this.preview.passes) {
        for (const path of pass.paths) {
          if (path.length < 2) continue;
          this.overlay.moveTo(path[0].x, path[0].y);
          for (let index = 1; index < path.length; index += 1) {
            this.overlay.lineTo(path[index].x, path[index].y);
          }
          this.overlay.stroke({ color: pass.mode === 'cut' ? this.palette.previewCut : this.palette.previewEngrave, width: 0.7, alpha: 0.8 });
        }
        for (const row of pass.rasterRows ?? []) {
          for (const segment of row.segments) {
            this.overlay.moveTo(segment.x0, row.y).lineTo(segment.x1, row.y)
              .stroke({ color: this.palette.previewEngrave, width: 0.7, alpha: 0.8 });
          }
        }
      }
    }
  }

  private drawSelection(graphics: any, bounds: Rect): void {
    // 选中框是辅助线：虚线 + 辅助色，与选中图形的实线描边区分开。
    const pad = 2 / this.view.zoom;
    const x0 = bounds.x - pad;
    const y0 = bounds.y - pad;
    const x1 = bounds.x + bounds.width + pad;
    const y1 = bounds.y + bounds.height + pad;
    dashedPolyline(graphics, [{ x: x0, y: y0 }, { x: x1, y: y0 }, { x: x1, y: y1 }, { x: x0, y: y1 }], true, this.view.zoom);
    graphics.stroke({ color: this.palette.guide, width: 1 / this.view.zoom, alpha: 0.85 });
    const handleSize = 5 / this.view.zoom;
    for (const [x, y] of [
      [bounds.x, bounds.y],
      [bounds.x + bounds.width, bounds.y],
      [bounds.x, bounds.y + bounds.height],
      [bounds.x + bounds.width, bounds.y + bounds.height],
    ]) {
      graphics.rect(x - handleSize / 2, y - handleSize / 2, handleSize, handleSize)
        .fill({ color: this.palette.plate })
        .stroke({ color: this.palette.guide, width: 1 / this.view.zoom });
    }
  }
}

function drawGeometry(graphics: any, geometry: Geometry2D, selected: boolean, palette: CanvasPalette, filled = true): void {
  // 位图对象不铺底色，避免罩在像素上。
  const fill = !filled
    ? { color: palette.shapeFill, alpha: 0 }
    : selected ? { color: palette.shapeFillSelected, alpha: 0.22 } : { color: palette.shapeFill, alpha: 0.12 };
  const stroke = selected ? palette.shapeStrokeSelected : palette.shapeStroke;
  const drawNode = (node: any) => {
    if (node.contour.length > 2) {
      graphics.poly(toNumbers(node.contour)).fill(fill);
      for (const hole of node.holes) {
        if (hole.contour.length > 2) {
          if (typeof graphics.cut === 'function') {
            graphics.poly(toNumbers(hole.contour));
            graphics.cut();
          } else {
            graphics.poly(toNumbers(hole.contour)).fill({ color: palette.plate });
          }
        }
      }
      graphics.poly(toNumbers(node.contour)).stroke({ color: stroke, width: 1.1 });
      for (const hole of node.holes) {
        if (hole.contour.length > 2) graphics.poly(toNumbers(hole.contour)).stroke({ color: stroke, width: 1.1 });
      }
    }
  };
  for (const node of geometry.closed) drawNode(node);
  for (const path of geometry.open) {
    if (path.length < 2) continue;
    graphics.moveTo(path[0].x, path[0].y);
    for (let index = 1; index < path.length; index += 1) graphics.lineTo(path[index].x, path[index].y);
    graphics.stroke({ color: stroke, width: 1.1 });
  }
}

/** 虚线（屏幕上 5px 实 / 4px 空，不随缩放变化）。只建路径，调用方再 stroke。 */
function dashedPolyline(graphics: any, points: Point[], closed: boolean, zoom: number): void {
  const dash = 5 / zoom;
  const gap = 4 / zoom;
  const vertices = closed ? [...points, points[0]] : points;
  for (let index = 0; index + 1 < vertices.length; index += 1) {
    const a = vertices[index];
    const b = vertices[index + 1];
    const length = Math.hypot(b.x - a.x, b.y - a.y);
    if (length === 0) continue;
    const ux = (b.x - a.x) / length;
    const uy = (b.y - a.y) / length;
    for (let start = 0; start < length; start += dash + gap) {
      const end = Math.min(length, start + dash);
      graphics.moveTo(a.x + ux * start, a.y + uy * start).lineTo(a.x + ux * end, a.y + uy * end);
    }
  }
}

function toNumbers(points: Point[]): number[] {
  return points.flatMap((point) => [point.x, point.y]);
}

function pointInObject(point: Point, geometry: Geometry2D, tolerance: number): boolean {
  let crossings = 0;
  const contours = flatten(geometry);
  for (const contour of contours) {
    if (pointInPolygon(point, contour)) crossings += 1;
  }
  if (crossings % 2 === 1) return true;
  for (const path of geometry.open) {
    for (let index = 1; index < path.length; index += 1) {
      if (distanceToSegment(point, path[index - 1], path[index]) <= tolerance) return true;
    }
  }
  return false;
}

function flatten(geometry: Geometry2D): Point[][] {
  const result: Point[][] = [];
  const visit = (node: any) => {
    result.push(node.contour);
    for (const hole of node.holes) visit(hole);
  };
  for (const node of geometry.closed) visit(node);
  return result;
}

function distanceToSegment(point: Point, a: Point, b: Point): number {
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const lengthSquared = dx * dx + dy * dy;
  if (lengthSquared === 0) return Math.hypot(point.x - a.x, point.y - a.y);
  const t = Math.max(0, Math.min(1, ((point.x - a.x) * dx + (point.y - a.y) * dy) / lengthSquared));
  return Math.hypot(point.x - (a.x + t * dx), point.y - (a.y + t * dy));
}
