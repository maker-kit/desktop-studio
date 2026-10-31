import { Application, Container, Graphics } from 'pixi.js';
import type { Geometry2D, LaserJob, Point, Rect, SceneObject, SceneState } from '../core/types';
import { geometryBounds, pointInPolygon, transformGeometry } from '../core/geometry';
import type { IRenderer, SceneView } from './types';
import { documentVarReader, readCanvasPalette, type CanvasPalette, type CanvasTheme } from './palette';
import { watchHostResize, type Size } from './resize';

interface ViewportState {
  zoom: number;
  offsetX: number;
  offsetY: number;
}

export class PixiRenderer implements IRenderer {
  readonly app = new Application();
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
    this.draw();
  }

  setScene(scene: SceneState): void {
    this.scene = scene;
    this.draw();
  }

  render(view: SceneView): void {
    this.scene = view.scene;
    this.selection = new Set(view.selection);
    this.draw();
  }

  previewLaserJob(job: LaserJob | null): void {
    this.setPreview(job);
  }

  setSelection(ids: string[]): void {
    this.selection = new Set(ids);
    this.draw();
  }

  setPreview(job: LaserJob | null): void {
    this.preview = job;
    this.draw();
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
    this.draw();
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
    this.draw();
  }

  panBy(deltaX: number, deltaY: number): void {
    this.view.offsetX += deltaX;
    this.view.offsetY += deltaY;
    this.applyView();
    this.draw();
  }

  setNodeEdit(state: { points: Point[]; selected: number; marked?: number[] } | null): void {
    this.nodeEdit = state;
    this.draw();
  }

  /** 测距辅助层：画两点连线（只读，不入场景）。null 清除。 */
  setMeasure(state: { from: Point; to: Point } | null): void {
    this.measure = state;
    this.draw();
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
      if (pointInObject(point, transformGeometry(object.geometry, object.transform), 2 / this.view.zoom)) return object;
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
    const radius = 6 / this.view.zoom;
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

  private draw(): void {
    if (!this.scene) return;
    const canvas = this.scene.canvas;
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

    this.content.removeChildren().forEach((child) => child.destroy());
    for (const object of this.scene.objects.values()) {
      const layer = this.scene.layers.find((item) => item.id === object.layerId);
      if (!layer?.visible) continue;
      const selected = this.selection.has(object.id);
      const geometry = transformGeometry(object.geometry, object.transform);
      const graphics = new Graphics();
      drawGeometry(graphics, geometry, selected, this.palette);
      this.content.addChild(graphics);
      if (selected) this.drawSelection(graphics, object);
    }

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
      this.overlay.moveTo(from.x, from.y).lineTo(to.x, to.y)
        .stroke({ color: '#ffb703', width: 1.4 / this.view.zoom, alpha: 0.95 });
      const dot = 5 / this.view.zoom;
      for (const point of [from, to]) {
        this.overlay.circle(point.x, point.y, dot / 2).fill({ color: '#ffb703' });
      }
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

  private drawSelection(graphics: any, object: SceneObject): void {
    const bounds = this.objectWorldBounds(object);
    const pad = 2 / this.view.zoom;
    graphics.rect(bounds.x - pad, bounds.y - pad, bounds.width + pad * 2, bounds.height + pad * 2)
      .stroke({ color: this.palette.selection, width: 1.2 / this.view.zoom });
    const handleSize = 4 / this.view.zoom;
    for (const [x, y] of [
      [bounds.x, bounds.y],
      [bounds.x + bounds.width, bounds.y],
      [bounds.x, bounds.y + bounds.height],
      [bounds.x + bounds.width, bounds.y + bounds.height],
    ]) {
      graphics.rect(x - handleSize / 2, y - handleSize / 2, handleSize, handleSize).fill({ color: this.palette.selection });
    }
  }
}

function drawGeometry(graphics: any, geometry: Geometry2D, selected: boolean, palette: CanvasPalette): void {
  const fill = selected ? { color: palette.shapeFillSelected, alpha: 0.22 } : { color: palette.shapeFill, alpha: 0.12 };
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
