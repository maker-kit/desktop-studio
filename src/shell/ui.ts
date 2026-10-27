import type { LaserAttr, LaserJob, SceneObject, SceneState } from '../core/types';
import { DEFAULT_LASER } from '../core/types';
import { SceneStore } from '../core/store';
import {
  AddObjectsCommand,
  ArrangeCommand,
  ArrangeMode,
  BooleanCommand,
  DeleteObjectsCommand,
  ImportCommand,
  MutateCommand,
  OffsetCommand,
  SetLaserAttrCommand,
  TransformObjectsCommand,
  TranslateObjectsCommand,
  createObject,
  resolvedLaser,
} from '../core/commands';
import { geometryFromCircle, geometryFromRect } from '../core/geometry';
import { addAsset } from '../core/assets';
import { laserCAM, laserJobToGcode } from '../core/cam';
import { initGeometryOps } from '../core/geometryOps';
import { downloadBytes, loadCavo, saveCavo } from '../core/project';
import { formatFromName, loadImportFile, mimeForName, textToFragment } from '../core/loaders';
import { PixiRenderer } from '../render/pixiRenderer';
import { applyDom, changeLanguage, currentLanguage, LANGUAGES, t } from './i18n';
import { syncNativeMenu } from './nativeMenu';
import { CavoError } from '../core/errors';
import { getResolvedTheme, getThemeChoice, onThemeChange, setThemeChoice } from './theme';
import { saveLanguage, type ThemeChoice } from './preference';

type Tool = 'select' | 'rect' | 'circle' | 'text';

interface ImportInput {
  name: string;
  data: Uint8Array;
  path?: string;
}

interface DragState {
  ids: string[];
  start: { x: number; y: number };
  originals: Map<string, { x: number; y: number }>;
  moved: boolean;
}

const ICONS: Record<string, string> = {
  select: '<path d="M5 3l14 8-6 1.6L10 19 5 3z"/>',
  rect: '<rect x="4" y="5" width="16" height="14" rx="2"/>',
  circle: '<circle cx="12" cy="12" r="7"/>',
  text: '<path d="M5 5h14M12 5v14M8 19h8"/>',
  import: '<path d="M12 3v12m0 0l-4-4m4 4l4-4M4 17v3h16v-3"/>',
  spark: '<path d="M12 3l1.7 5.3L19 10l-5.3 1.7L12 17l-1.7-5.3L5 10l5.3-1.7L12 3z"/><path d="M19 16l.7 2.3L22 19l-2.3.7L19 22l-.7-2.3L16 19l2.3-.7L19 16z"/>',
  undo: '<path d="M9 7H5V3M5 7a8 8 0 1 1-1.5 8"/>',
  redo: '<path d="M15 7h4V3M19 7a8 8 0 1 0 1.5 8"/>',
  folder: '<path d="M3 7h7l2 2h9v10H3V7z"/>',
  save: '<path d="M5 4h11l3 3v13H5V4z"/><path d="M8 4v5h7V4M8 20v-6h8v6"/>',
  play: '<path d="M8 5l11 7-11 7V5z"/>',
  code: '<path d="M8 6l-4 6 4 6M16 6l4 6-4 6"/>',
  fit: '<path d="M8 3H3v5M16 3h5v5M8 21H3v-5M16 21h5v-5"/>',
  plus: '<path d="M12 5v14M5 12h14"/>',
  minus: '<path d="M5 12h14"/>',
  trash: '<path d="M4 7h16M9 7V4h6v3M7 7l1 13h8l1-13M10 11v5M14 11v5"/>',
  layers: '<path d="M12 3l9 5-9 5-9-5 9-5z"/><path d="M3 12l9 5 9-5M3 16l9 5 9-5"/>',
  chevron: '<path d="M8 10l4 4 4-4"/>',
  eye: '<path d="M2 12s3.5-6 10-6 10 6 10 6-3.5 6-10 6S2 12 2 12z"/><circle cx="12" cy="12" r="2.5"/>',
  eyeoff: '<path d="M3 3l18 18M10.6 6.2A11.8 11.8 0 0 1 12 6c6.5 0 10 6 10 6a18 18 0 0 1-3 3.4M6.3 6.8C3.7 8.4 2 12 2 12s3.5 6 10 6c1.3 0 2.5-.2 3.6-.6"/>',
};

function icon(name: string): string {
  return `<svg viewBox="0 0 24 24" aria-hidden="true">${ICONS[name] ?? ''}</svg>`;
}

export class App {
  private readonly store = new SceneStore();
  private readonly renderer = new PixiRenderer();
  private selected = new Set<string>();
  private activeTool: Tool = 'select';
  private previewActive = false;
  private currentJob: LaserJob | null = null;
  private drag: DragState | null = null;
  private pan: { x: number; y: number } | null = null;
  private spaceDown = false;
  private layerTargetId = 'layer_1';
  private toastTimer: number | null = null;
  private textDialogResolve: ((value: string | null) => void) | null = null;
  private offTheme: (() => void) | null = null;
  private documentName: string | null = null;

  async start(host: HTMLElement): Promise<void> {
    host.innerHTML = this.shellMarkup();
    applyDom(host);
    syncNativeMenu();
    const viewport = host.querySelector<HTMLElement>('#viewport');
    if (!viewport) throw new Error('Viewport host missing');
    await initGeometryOps();
    this.renderer.setTheme(getResolvedTheme());
    await this.renderer.init(viewport);
    this.offTheme = onThemeChange((theme) => this.renderer.setTheme(theme));
    this.bindEvents(host);
    this.store.subscribe(() => this.refresh());
    this.refresh();
    this.renderer.fit();
    this.installTestHook();
  }

  private installTestHook(): void {
    window.__cavoTest = {
      objectCount: () => this.store.scene.objects.size,
      selectionCount: () => this.selected.size,
      backgroundHex: () => this.renderer.backgroundHex(),
      screen: () => this.renderer.screenSize(),
      zoom: () => this.renderer.getZoom(),
      theme: () => getResolvedTheme(),
      language: () => currentLanguage(),
    };
  }

  private shellMarkup(): string {
    return `
      <div class="app-shell">
        <header class="titlebar">
          <div class="titlebar-drag">
            <div class="brand"><span class="brand-mark">C</span><span class="brand-name">Cavo</span></div>
            <div class="file-name"><span id="file-title" data-testid="file-title" data-i18n="app.untitledName">${t('app.untitledName')}</span><span class="file-dot"></span><span class="muted">MVP</span></div>
          </div>
          <div class="titlebar-actions">
            <button class="tb-btn" data-action="open" data-testid="toolbar-open" title="${t('toolbar.openTitle')}" data-i18n-title="toolbar.openTitle">${icon('folder')}<span data-i18n="toolbar.open">${t('toolbar.open')}</span></button>
            <button class="tb-btn" data-action="save" data-testid="toolbar-save" title="${t('toolbar.saveTitle')}" data-i18n-title="toolbar.saveTitle">${icon('save')}<span data-i18n="toolbar.save">${t('toolbar.save')}</span></button>
            <span class="tb-divider"></span>
            <button class="icon-btn" data-action="undo" data-testid="toolbar-undo" title="${t('toolbar.undoTitle')}" data-i18n-title="toolbar.undoTitle">${icon('undo')}</button>
            <button class="icon-btn" data-action="redo" data-testid="toolbar-redo" title="${t('toolbar.redoTitle')}" data-i18n-title="toolbar.redoTitle">${icon('redo')}</button>
            <span class="tb-divider"></span>
            <button class="tb-btn" data-action="preview" data-testid="toolbar-preview" title="${t('toolbar.previewTitle')}" data-i18n-title="toolbar.previewTitle">${icon('play')}<span data-i18n="toolbar.preview">${t('toolbar.preview')}</span></button>
            <button class="tb-btn primary" data-action="export-gcode" data-testid="toolbar-export" title="${t('toolbar.exportTitle')}" data-i18n-title="toolbar.exportTitle">${icon('code')}<span data-i18n="toolbar.export">${t('toolbar.export')}</span></button>
            <span class="tb-divider"></span>
            <select class="pref-select" data-pref="lang" data-testid="pref-lang" aria-label="${t('toolbar.languageAria')}" data-i18n-aria="toolbar.languageAria">
              ${LANGUAGES.map((language) => `<option value="${language.value}" ${currentLanguage() === language.value ? 'selected' : ''}>${language.label}</option>`).join('')}
            </select>
            <select class="pref-select" data-pref="theme" data-testid="pref-theme" aria-label="${t('toolbar.themeAria')}" data-i18n-aria="toolbar.themeAria">
              <option value="auto" ${getThemeChoice() === 'auto' ? 'selected' : ''} data-i18n="theme.auto">${t('theme.auto')}</option>
              <option value="light" ${getThemeChoice() === 'light' ? 'selected' : ''} data-i18n="theme.light">${t('theme.light')}</option>
              <option value="dark" ${getThemeChoice() === 'dark' ? 'selected' : ''} data-i18n="theme.dark">${t('theme.dark')}</option>
            </select>
          </div>
        </header>

        <div class="workspace">
          <aside class="toolrail">
            <div class="rail-group">
              <button class="tool-btn active" data-tool="select" title="${t('tools.selectTitle')}" data-i18n-title="tools.selectTitle">${icon('select')}<span data-i18n="tools.select">${t('tools.select')}</span></button>
              <button class="tool-btn" data-tool="rect" title="${t('tools.rectTitle')}" data-i18n-title="tools.rectTitle">${icon('rect')}<span data-i18n="tools.rect">${t('tools.rect')}</span></button>
              <button class="tool-btn" data-tool="circle" title="${t('tools.circleTitle')}" data-i18n-title="tools.circleTitle">${icon('circle')}<span data-i18n="tools.circle">${t('tools.circle')}</span></button>
              <button class="tool-btn" data-tool="text" title="${t('tools.textTitle')}" data-i18n-title="tools.textTitle">${icon('text')}<span data-i18n="tools.text">${t('tools.text')}</span></button>
            </div>
            <div class="rail-divider"></div>
            <button class="tool-btn" data-action="import" data-testid="rail-import" title="${t('rail.importTitle')}" data-i18n-title="rail.importTitle">${icon('import')}<span data-i18n="rail.import">${t('rail.import')}</span></button>
            <button class="tool-btn" data-action="sample" data-testid="rail-sample" title="${t('rail.sampleTitle')}" data-i18n-title="rail.sampleTitle">${icon('spark')}<span data-i18n="rail.sample">${t('rail.sample')}</span></button>
            <div class="rail-spacer"></div>
            <button class="tool-btn" data-action="fit" data-testid="rail-fit" title="${t('rail.fitTitle')}" data-i18n-title="rail.fitTitle">${icon('fit')}<span data-i18n="rail.fit">${t('rail.fit')}</span></button>
          </aside>

          <main class="stage">
            <div class="stage-bar">
              <div class="crumbs"><span class="crumb active" data-i18n="stage.design">${t('stage.design')}</span><span class="crumb" data-i18n="stage.laserPreview">${t('stage.laserPreview')}</span></div>
              <div class="stage-meta"><span id="preview-badge" class="pill">2D</span><span class="muted" id="stage-size">${this.sizeLabel()}</span></div>
            </div>
            <div id="viewport" class="viewport" data-testid="viewport"></div>
            <div class="viewport-hud left"><span class="hud-label" data-i18n="stage.canvas">${t('stage.canvas')}</span><strong id="canvas-label">400 × 400 mm</strong></div>
            <div class="viewport-hud right">
              <button data-action="zoom-out" title="${t('stage.zoomOut')}" data-i18n-title="stage.zoomOut">${icon('minus')}</button>
              <button data-action="fit" class="zoom-fit" data-i18n="rail.fit">${t('rail.fit')}</button>
              <button data-action="zoom-in" title="${t('stage.zoomIn')}" data-i18n-title="stage.zoomIn">${icon('plus')}</button>
            </div>
            <div id="toast" class="toast" role="status"></div>
          </main>

          <aside class="inspector">
            <div class="inspector-head">
              <div><div class="eyebrow" data-i18n="stage.inspector">${t('stage.inspector')}</div><h2 id="inspector-title" data-testid="inspector-title">${t('stage.nothingSelected')}</h2></div>
              <span id="selection-badge" class="count-badge">0</span>
            </div>
            <div id="inspector-body" class="inspector-body" data-testid="inspector-body"></div>
          </aside>
        </div>

        <footer class="statusbar">
          <span id="status-objects" data-testid="status-objects">${t('status.objectsMany', { count: 0 })}</span>
          <span class="status-sep"></span>
          <span id="status-selection" data-testid="status-selection">${t('status.selected', { count: 0 })}</span>
          <span class="status-sep"></span>
          <span id="status-zoom" data-testid="status-zoom">100%</span>
          <span class="status-spacer"></span>
          <span class="status-hint" data-i18n="stage.hint">${t('stage.hint')}</span>
        </footer>
      </div>
      <input id="browser-file" type="file" hidden accept=".svg,.dxf,.png,.jpg,.jpeg,.webp,.bmp,.cavo">
      <div id="text-dialog" class="modal-backdrop" hidden>
        <div class="modal" role="dialog" aria-modal="true" aria-labelledby="text-dialog-title">
          <h3 id="text-dialog-title" data-i18n="dialog.title">${t('dialog.title')}</h3>
          <input id="text-dialog-input" data-testid="text-dialog-input" value="CAVO" maxlength="64" autocomplete="off">
          <div class="modal-actions">
            <button data-action="text-cancel" data-i18n="dialog.cancel">${t('dialog.cancel')}</button>
            <button class="primary" data-action="text-confirm" data-testid="text-dialog-confirm" data-i18n="dialog.create">${t('dialog.create')}</button>
          </div>
        </div>
      </div>
    `;
  }

  private bindEvents(host: HTMLElement): void {
    host.addEventListener('click', (event) => this.onClick(event));
    host.addEventListener('change', (event) => this.onChange(event));
    host.addEventListener('pointerdown', (event) => this.onPointerDown(event));
    host.addEventListener('pointermove', (event) => this.onPointerMove(event));
    host.addEventListener('pointerup', (event) => this.onPointerUp(event));
    host.addEventListener('pointercancel', (event) => this.onPointerUp(event));
    host.addEventListener('wheel', (event) => this.onWheel(event), { passive: false });
    window.addEventListener('keydown', (event) => this.onKeyDown(event));
    window.addEventListener('keyup', (event) => {
      if (event.code === 'Space') this.spaceDown = false;
    });
  }

  private refresh(): void {
    this.renderer.render({ scene: this.store.scene, selection: [...this.selected] });
    if (this.previewActive) {
      this.currentJob = laserCAM.generate(this.store.scene);
      this.renderer.previewLaserJob(this.currentJob);
    } else {
      this.renderer.previewLaserJob(null);
    }
    this.refreshInspector();
    this.refreshStatus();
    this.refreshButtons();
  }

  private refreshInspector(): void {
    const title = document.querySelector<HTMLElement>('#inspector-title');
    const badge = document.querySelector<HTMLElement>('#selection-badge');
    const body = document.querySelector<HTMLElement>('#inspector-body');
    if (!title || !badge || !body) return;
    const objects = this.selectedObjects();
    title.textContent = objects.length === 0
      ? t('stage.nothingSelected')
      : objects.length === 1
        ? objects[0].name
        : t('status.objectsMany', { count: objects.length });
    badge.textContent = String(objects.length);
    body.innerHTML = objects.length === 0 ? this.emptyInspector() : this.selectionInspector(objects);
  }

  private emptyInspector(): string {
    const layers = this.layerMarkup();
    const layer = this.store.scene.layers.find((item) => item.id === this.layerTargetId) ?? this.store.scene.layers[0];
    const layerLaser = { ...DEFAULT_LASER, ...(layer?.laser ?? {}) };
    return `
      <div class="empty-state">
        <div class="empty-orb">${icon('spark')}</div>
        <h3>${t('empty.title')}</h3>
        <p>${t('empty.body')}</p>
        <div class="quick-grid">
          <button data-action="import">${icon('import')}<span>${t('rail.import')}</span></button>
          <button data-action="add-rect">${icon('rect')}<span>${t('names.rectangle')}</span></button>
          <button data-action="add-circle">${icon('circle')}<span>${t('tools.circle')}</span></button>
          <button data-action="sample">${icon('spark')}<span>${t('empty.demo')}</span></button>
        </div>
      </div>
      <div class="section">
        <div class="section-title"><span>${t('canvas.title')}</span><span class="section-meta">mm</span></div>
        <div class="kv"><span>${t('canvas.width')}</span><strong>${this.store.scene.canvas.width} mm</strong></div>
        <div class="kv"><span>${t('canvas.height')}</span><strong>${this.store.scene.canvas.height} mm</strong></div>
        <div class="kv"><span>${t('canvas.mode')}</span><strong>${this.store.scene.canvas.mode}</strong></div>
      </div>
      <div class="section">
        <div class="section-title"><span>${t('layers.title')}</span><span class="section-meta">${this.store.scene.layers.length}</span></div>
        ${layers}
      </div>
      ${layer ? `
      <div class="section">
        <div class="section-title"><span>${t('layers.layerLaser')}</span><span class="section-meta">${escapeHtml(layer.name)}</span></div>
        <label class="field"><span>${t('layers.layer')}</span><select data-layer-target>${this.store.scene.layers.map((item) => `<option value="${escapeAttr(item.id)}" ${item.id === layer.id ? 'selected' : ''}>${escapeHtml(item.name)}</option>`).join('')}</select></label>
        <label class="field"><span>${t('laser.mode')}</span><select data-layer-laser="mode"><option value="cut" ${layerLaser.mode === 'cut' ? 'selected' : ''}>${t('laser.cut')}</option><option value="engrave" ${layerLaser.mode === 'engrave' ? 'selected' : ''}>${t('laser.engrave')}</option><option value="depth" ${layerLaser.mode === 'depth' ? 'selected' : ''}>${t('laser.depth25')}</option></select></label>
        <div class="field-grid two">
          ${laserField(t('laser.power'), 'power', layerLaser.power, 1, 'layer-laser')}
          ${laserField(t('laser.speed'), 'speed', layerLaser.speed, 10, 'layer-laser')}
        </div>
        <div class="field-grid two">
          ${laserField(t('laser.repeat'), 'repeat', layerLaser.repeat, 1, 'layer-laser')}
          ${laserField(t('laser.depth'), 'depth', layerLaser.depth ?? 0, 0.1, 'layer-laser')}
        </div>
        ${laserField(t('laser.grayPower'), 'grayscale', layerLaser.grayscale ?? 100, 5, 'layer-laser')}
        <button class="wide-btn" data-action="apply-layer-laser">${t('laser.applyToLayer')}</button>
      </div>` : ''}
    `;
  }

  private selectionInspector(objects: SceneObject[]): string {
    const first = objects[0];
    const single = objects.length === 1;
    const laser = single ? resolvedLaser(this.store.project, first) : DEFAULT_LASER;
    return `
      <div class="selection-card">
        <div class="selection-swatch"></div>
        <div><div class="eyebrow">${t('selection.title')}</div><div class="selection-name">${escapeHtml(single ? first.name : t(objects.length === 1 ? 'selection.shapesOne' : 'selection.shapesMany', { count: objects.length }))}</div></div>
      </div>
      ${single ? `
        <div class="section">
          <div class="section-title"><span>${t('selection.object')}</span><span class="section-meta">${escapeHtml(first.layerId)}</span></div>
          <label class="field"><span>${t('selection.name')}</span><input data-field="name" value="${escapeAttr(first.name)}"></label>
          <div class="field-grid two">
            ${numberField('X', 'x', first.transform.x)}
            ${numberField('Y', 'y', first.transform.y)}
          </div>
          <div class="field-grid two">
            ${numberField(t('selection.scaleX'), 'scaleX', first.transform.scaleX, 0.1)}
            ${numberField(t('selection.scaleY'), 'scaleY', first.transform.scaleY, 0.1)}
          </div>
          <div class="field-grid two">
            ${numberField(t('selection.rotation'), 'rotation', first.transform.rotation, 1)}
            <label class="field"><span>${t('layers.layer')}</span><select data-field="layerId">${this.store.scene.layers.map((layer) => `<option value="${escapeAttr(layer.id)}" ${layer.id === first.layerId ? 'selected' : ''}>${escapeHtml(layer.name)}</option>`).join('')}</select></label>
          </div>
        </div>
        <div class="section">
          <div class="section-title"><span>${t('selection.laser')}</span><span class="section-meta">${t('selection.meta', { mode: t(laser.mode === 'cut' ? 'laser.cut' : laser.mode === 'engrave' ? 'laser.engrave' : 'laser.depth25') })}</span></div>
          <label class="field"><span>${t('laser.mode')}</span><select data-laser="mode"><option value="cut" ${laser.mode === 'cut' ? 'selected' : ''}>${t('laser.cut')}</option><option value="engrave" ${laser.mode === 'engrave' ? 'selected' : ''}>${t('laser.engrave')}</option><option value="depth" ${laser.mode === 'depth' ? 'selected' : ''}>${t('laser.depth25')}</option></select></label>
          <div class="field-grid two">
            ${laserField(t('laser.power'), 'power', laser.power, 1)}
            ${laserField(t('laser.speed'), 'speed', laser.speed, 10)}
          </div>
          <div class="field-grid two">
            ${laserField(t('laser.repeat'), 'repeat', laser.repeat, 1)}
            ${laserField(t('laser.depth'), 'depth', laser.depth ?? 0, 0.1)}
          </div>
          ${laserField(t('laser.grayPower'), 'grayscale', laser.grayscale ?? 100, 5)}
          <button class="wide-btn" data-action="apply-laser">${t('laser.applyToObject')}</button>
        </div>
      ` : ''}
      <div class="section">
        <div class="section-title"><span>${t('selection.edit')}</span><span class="section-meta">${t('selection.commands')}</span></div>
        <div class="action-grid">
          <button data-action="boolean-union" data-testid="action-union" ${objects.length < 2 ? 'disabled' : ''}>${t('selection.union')}</button>
          <button data-action="boolean-intersect" ${objects.length < 2 ? 'disabled' : ''}>${t('selection.intersect')}</button>
          <button data-action="boolean-difference" ${objects.length < 2 ? 'disabled' : ''}>${t('selection.subtract')}</button>
          <button data-action="offset-out">${t('selection.offsetOut')}</button>
          <button data-action="offset-in">${t('selection.offsetIn')}</button>
          <button data-action="duplicate" data-testid="action-duplicate">${t('selection.duplicate')}</button>
          <button data-action="align-left" ${objects.length < 1 ? 'disabled' : ''}>${t('selection.alignLeft')}</button>
          <button data-action="align-center-x">${t('selection.centerX')}</button>
          <button data-action="align-top">${t('selection.alignTop')}</button>
          <button data-action="distribute-x" ${objects.length < 3 ? 'disabled' : ''}>${t('selection.distributeX')}</button>
        </div>
      </div>
      <div class="section">
        <div class="section-title"><span>${t('selection.actions')}</span><span class="section-meta">${t('selection.destructive')}</span></div>
        <button class="danger-btn" data-action="delete">${icon('trash')}<span>${t('selection.delete')}</span></button>
      </div>
    `;
  }

  private layerMarkup(): string {
    return this.store.scene.layers.map((layer) => {
      const count = [...this.store.scene.objects.values()].filter((object) => object.layerId === layer.id).length;
      return `<div class="layer-row">
        <button class="layer-eye ${layer.visible ? 'on' : ''}" data-layer-toggle="${escapeAttr(layer.id)}" title="${t('layers.toggleVisibility')}" data-i18n-title="layers.toggleVisibility">${icon(layer.visible ? 'eye' : 'eyeoff')}</button>
        <span class="layer-dot"></span>
        <span class="layer-name">${escapeHtml(layer.name)}</span>
        <span class="layer-count">${count}</span>
      </div>`;
    }).join('');
  }

  private refreshStatus(): void {
    const objectCount = this.store.scene.objects.size;
    setText('#status-objects', t(objectCount === 1 ? 'status.objectsOne' : 'status.objectsMany', { count: objectCount }));
    setText('#status-selection', t('status.selected', { count: this.selected.size }));
    setText('#status-zoom', `${Math.round(this.renderer.getZoom() * 100)}%`);
    setText('#canvas-label', this.sizeLabel());
    setText('#stage-size', this.sizeLabel());
    setText('#preview-badge', this.previewActive ? t('status.laserPreview') : this.store.scene.canvas.mode);
    const previewBadge = document.querySelector<HTMLElement>('#preview-badge');
    previewBadge?.classList.toggle('active', this.previewActive);
  }

  private refreshDocumentName(): void {
    const element = document.querySelector<HTMLElement>('#file-title');
    if (!element) return;
    if (this.documentName) {
      element.removeAttribute('data-i18n');
      element.textContent = this.documentName;
    } else {
      element.setAttribute('data-i18n', 'app.untitledName');
      element.textContent = t('app.untitledName');
    }
  }

  private sizeLabel(): string {
    const { width, height } = this.store.scene.canvas;
    return `${width} × ${height} mm`;
  }

  private refreshButtons(): void {
    const undo = document.querySelector<HTMLButtonElement>('[data-action="undo"]');
    const redo = document.querySelector<HTMLButtonElement>('[data-action="redo"]');
    const preview = document.querySelector<HTMLButtonElement>('[data-action="preview"]');
    if (undo) undo.disabled = !this.store.canUndo();
    if (redo) redo.disabled = !this.store.canRedo();
    preview?.classList.toggle('active', this.previewActive);
  }

  private onClick(event: MouseEvent): void {
    const target = event.target as HTMLElement | null;
    if (!target) return;
    const tool = target.closest<HTMLElement>('[data-tool]')?.dataset.tool as Tool | undefined;
    if (tool) {
      this.setTool(tool);
      return;
    }
    const layerToggle = target.closest<HTMLElement>('[data-layer-toggle]')?.dataset.layerToggle;
    if (layerToggle) {
      this.store.execute(new MutateCommand('Toggle layer visibility', (project) => {
        const layer = project.scene.layers.find((item) => item.id === layerToggle);
        if (layer) layer.visible = !layer.visible;
      }));
      return;
    }
    const action = target.closest<HTMLElement>('[data-action]')?.dataset.action;
    if (!action) return;
    void this.handleAction(action);
  }

  private onChange(event: Event): void {
    const target = event.target as HTMLInputElement | HTMLSelectElement | null;
    if (!target) return;
    if (target.dataset.pref === 'lang') {
      saveLanguage(target.value);
      void changeLanguage(target.value).then(() => {
        syncNativeMenu();
        this.refreshDocumentName();
        this.refreshInspector();
        this.refreshStatus();
        this.refreshButtons();
      });
      return;
    }
    if (target.dataset.pref === 'theme') {
      setThemeChoice(target.value as ThemeChoice);
      return;
    }
    if (target.dataset.layerTarget !== undefined) {
      this.layerTargetId = target.value;
      this.refreshInspector();
      return;
    }
    if (target.dataset.layerLaser) {
      this.applyLayerLaserFromInputs();
      return;
    }
    if (target.dataset.field === 'name') {
      const object = this.selectedObjects()[0];
      if (!object) return;
      const value = target.value;
      this.store.execute(new MutateCommand('Rename', (project) => {
        const current = project.scene.objects.get(object.id);
        if (current) current.name = value;
      }));
      return;
    }
    if (target.dataset.field === 'layerId') {
      const object = this.selectedObjects()[0];
      if (!object) return;
      const value = target.value;
      this.store.execute(new MutateCommand('Move to layer', (project) => {
        const current = project.scene.objects.get(object.id);
        if (current) current.layerId = value;
      }));
      return;
    }
    if (target.dataset.transform) {
      const field = target.dataset.transform as 'x' | 'y' | 'scaleX' | 'scaleY' | 'rotation';
      const value = Number(target.value);
      if (Number.isNaN(value)) return;
      const object = this.selectedObjects()[0];
      if (!object) return;
      this.store.execute(new TransformObjectsCommand([object.id], { [field]: value }));
      return;
    }
    if (target.dataset.laser) {
      this.applyLaserFromInputs();
    }
  }

  private onPointerDown(event: PointerEvent): void {
    const viewport = (event.target as HTMLElement | null)?.closest('#viewport');
    if (!viewport) return;
    const point = this.renderer.clientToWorld(event.clientX, event.clientY);
    if (event.button === 1 || this.spaceDown) {
      this.pan = { x: event.clientX, y: event.clientY };
      viewport.setPointerCapture(event.pointerId);
      return;
    }
    if (event.button !== 0) return;
    const hit = this.renderer.hitTest(point);
    if (!hit) {
      if (!event.shiftKey) this.setSelection([]);
      return;
    }
    if (event.shiftKey) {
      const next = new Set(this.selected);
      if (next.has(hit.id)) next.delete(hit.id);
      else next.add(hit.id);
      this.setSelection([...next]);
    } else if (!this.selected.has(hit.id)) {
      this.setSelection([hit.id]);
    }
    const ids = [...this.selected];
    const originals = new Map<string, { x: number; y: number }>();
    for (const id of ids) {
      const object = this.store.scene.objects.get(id);
      if (object) originals.set(id, { x: object.transform.x, y: object.transform.y });
    }
    this.drag = { ids, start: point, originals, moved: false };
    viewport.setPointerCapture(event.pointerId);
  }

  private onPointerMove(event: PointerEvent): void {
    if (this.pan) {
      const dx = event.clientX - this.pan.x;
      const dy = event.clientY - this.pan.y;
      this.pan = { x: event.clientX, y: event.clientY };
      this.renderer.panBy(dx, dy);
      this.refreshStatus();
      return;
    }
    if (!this.drag) return;
    const point = this.renderer.clientToWorld(event.clientX, event.clientY);
    const dx = point.x - this.drag.start.x;
    const dy = point.y - this.drag.start.y;
    if (Math.abs(dx) + Math.abs(dy) > 0.01) this.drag.moved = true;
    const preview: SceneState = { ...this.store.scene, objects: new Map(this.store.scene.objects) };
    for (const id of this.drag.ids) {
      const object = this.store.scene.objects.get(id);
      const original = this.drag.originals.get(id);
      if (object && original) {
        preview.objects.set(id, { ...object, transform: { ...object.transform, x: original.x + dx, y: original.y + dy } });
      }
    }
    this.renderer.setScene(preview);
  }

  private onPointerUp(event: PointerEvent): void {
    if (this.pan) {
      this.pan = null;
      return;
    }
    if (!this.drag) return;
    const point = this.renderer.clientToWorld(event.clientX, event.clientY);
    const dx = point.x - this.drag.start.x;
    const dy = point.y - this.drag.start.y;
    const drag = this.drag;
    this.drag = null;
    if (drag.moved && (Math.abs(dx) > 0.01 || Math.abs(dy) > 0.01)) {
      this.store.execute(new TranslateObjectsCommand(drag.ids, dx, dy));
    } else {
      this.renderer.setScene(this.store.scene);
    }
  }

  private onWheel(event: WheelEvent): void {
    if (!(event.target as HTMLElement | null)?.closest('#viewport')) return;
    event.preventDefault();
    const rect = (event.target as HTMLElement).closest('#viewport')?.getBoundingClientRect();
    if (!rect) return;
    this.renderer.zoomBy(event.deltaY < 0 ? 1.1 : 0.9, { x: event.clientX - rect.left, y: event.clientY - rect.top });
    this.refreshStatus();
  }

  private onKeyDown(event: KeyboardEvent): void {
    const target = event.target as HTMLElement | null;
    const textDialog = document.querySelector<HTMLElement>('#text-dialog');
    if (textDialog && !textDialog.hidden) {
      if (event.key === 'Enter') {
        event.preventDefault();
        this.closeTextDialog(document.querySelector<HTMLInputElement>('#text-dialog-input')?.value ?? '');
      } else if (event.key === 'Escape') {
        event.preventDefault();
        this.closeTextDialog(null);
      }
      return;
    }
    if (target && ['INPUT', 'SELECT', 'TEXTAREA'].includes(target.tagName)) return;
    if (event.code === 'Space') {
      this.spaceDown = true;
      event.preventDefault();
      return;
    }
    const mod = event.metaKey || event.ctrlKey;
    if (mod && event.key.toLowerCase() === 'z') {
      event.preventDefault();
      if (event.shiftKey) this.store.redo();
      else this.store.undo();
    } else if (mod && event.key.toLowerCase() === 's') {
      event.preventDefault();
      void this.saveProject();
    } else if (mod && event.key.toLowerCase() === 'o') {
      event.preventDefault();
      void this.openFile();
    } else if (event.key === 'Delete' || event.key === 'Backspace') {
      event.preventDefault();
      void this.handleAction('delete');
    } else if (event.key === 'Escape') {
      this.setSelection([]);
    } else if (event.key.toLowerCase() === 'v') this.setTool('select');
    else if (event.key.toLowerCase() === 'r') this.setTool('rect');
    else if (event.key.toLowerCase() === 'c') this.setTool('circle');
    else if (event.key.toLowerCase() === 't') this.setTool('text');
    else if (event.key.toLowerCase() === 'f') this.renderer.fit();
  }

  private setTool(tool: Tool): void {
    this.activeTool = tool;
    document.querySelectorAll<HTMLElement>('[data-tool]').forEach((element) => element.classList.toggle('active', element.dataset.tool === tool));
    if (tool === 'rect') void this.addRectangle();
    else if (tool === 'circle') void this.addCircle();
    else if (tool === 'text') void this.addText();
    if (tool !== 'select') {
      this.activeTool = 'select';
      document.querySelectorAll<HTMLElement>('[data-tool]').forEach((element) => element.classList.toggle('active', element.dataset.tool === 'select'));
    }
  }

  private async handleAction(action: string): Promise<void> {
    if (action === 'open' || action === 'import') await this.openFile();
    else if (action === 'save') await this.saveProject();
    else if (action === 'export-gcode') await this.exportGcode();
    else if (action === 'undo') this.store.undo();
    else if (action === 'redo') this.store.redo();
    else if (action === 'preview') this.togglePreview();
    else if (action === 'fit') this.renderer.fit();
    else if (action === 'zoom-in') this.renderer.zoomBy(1.15);
    else if (action === 'zoom-out') this.renderer.zoomBy(0.87);
    else if (action === 'add-rect') await this.addRectangle();
    else if (action === 'add-circle') await this.addCircle();
    else if (action === 'sample') await this.addSample();
    else if (action === 'delete') this.deleteSelection();
    else if (action === 'apply-laser') this.applyLaserFromInputs();
    else if (action === 'apply-layer-laser') this.applyLayerLaserFromInputs();
    else if (action === 'text-cancel') this.closeTextDialog(null);
    else if (action === 'text-confirm') this.closeTextDialog(document.querySelector<HTMLInputElement>('#text-dialog-input')?.value ?? '');
    else if (action === 'offset-out') this.offsetSelection(1);
    else if (action === 'offset-in') this.offsetSelection(-1);
    else if (action === 'boolean-union') this.booleanSelection('union');
    else if (action === 'boolean-intersect') this.booleanSelection('intersect');
    else if (action === 'boolean-difference') this.booleanSelection('difference');
    else if (action === 'duplicate') this.arrange('duplicate');
    else if (action === 'align-left') this.arrange('left');
    else if (action === 'align-center-x') this.arrange('center-x');
    else if (action === 'align-top') this.arrange('top');
    else if (action === 'distribute-x') this.arrange('distribute-x');
  }

  private async openFile(): Promise<void> {
    try {
      const file = await this.pickFile();
      if (!file) return;
      if (formatFromName(file.name) === 'cavo') {
        const loaded = loadCavo(file.data);
        this.previewActive = false;
        this.selected.clear();
        this.store.loadProject(loaded.project);
        this.currentJob = loaded.job;
        this.documentName = file.name;
        this.refreshDocumentName();
        this.renderer.fit();
        this.refresh();
        this.toast(t('toast.opened', { name: file.name }), 'ok');
        return;
      }
      const asset = addAsset(this.store.project, file.name, file.data, mimeForName(file.name), file.path);
      const fragment = await loadImportFile(this.store.project, asset);
      const command = new ImportCommand(fragment.objects, asset, `Import ${file.name}`);
      this.store.execute(command);
      this.setSelection(fragment.objects.map((object) => object.id));
      this.renderer.fit();
      this.toast(t(fragment.objects.length === 1 ? 'toast.importedOne' : 'toast.importedMany', { count: fragment.objects.length }), 'ok');
    } catch (error) {
      this.toastError(error);
    }
  }

  private async pickFile(): Promise<ImportInput | null> {
    if (window.cavoNative?.openFile) {
      const file = await window.cavoNative.openFile([
        { name: t('dialog.filtersDesign'), extensions: ['svg', 'dxf', 'png', 'jpg', 'jpeg', 'webp', 'bmp', 'cavo'] },
        { name: t('dialog.filtersAll'), extensions: ['*'] },
      ]);
      return file ? { name: file.name, data: file.data, path: file.path } : null;
    }
    return new Promise((resolve) => {
      const input = document.querySelector<HTMLInputElement>('#browser-file');
      if (!input) return resolve(null);
      const onChange = () => {
        input.removeEventListener('change', onChange);
        const file = input.files?.[0];
        if (!file) return resolve(null);
        file.arrayBuffer().then((buffer) => resolve({ name: file.name, data: new Uint8Array(buffer) })).catch(() => resolve(null));
      };
      input.value = '';
      input.addEventListener('change', onChange);
      if (!window.cavoNative?.e2e) input.click();
    });
  }

  private async saveProject(): Promise<void> {
    if (this.store.scene.objects.size === 0) {
      this.toast(t('toast.nothingToSave'), 'error');
      return;
    }
    const job = this.previewActive ? laserCAM.generate(this.store.scene) : this.currentJob;
    const bytes = saveCavo(this.store.project, job);
    const saved = await this.saveBytes(t('app.untitledName'), bytes, 'application/zip');
    if (saved) this.toast(t('toast.saved'), 'ok');
  }

  private async exportGcode(): Promise<void> {
    if (this.store.scene.objects.size === 0) {
      this.toast(t('toast.nothingToExport'), 'error');
      return;
    }
    const job = laserCAM.generate(this.store.scene);
    const gcode = laserJobToGcode(job);
    const bytes = new TextEncoder().encode(gcode);
    const saved = await this.saveBytes('cavo-job.gcode', bytes, 'text/plain');
    if (saved) this.toast(t('toast.exported', { count: job.passes.length }), 'ok');
  }

  private async saveBytes(name: string, bytes: Uint8Array, mime: string): Promise<boolean> {
    if (window.cavoNative?.saveFile) {
      const path = await window.cavoNative.saveFile(name, bytes);
      return Boolean(path);
    }
    downloadBytes(name, bytes, mime);
    return true;
  }

  private togglePreview(): void {
    this.previewActive = !this.previewActive;
    this.currentJob = this.previewActive ? laserCAM.generate(this.store.scene) : null;
    this.renderer.previewLaserJob(this.currentJob);
    this.refreshStatus();
    this.refreshButtons();
    this.toast(this.previewActive ? t('toast.previewing', { count: this.currentJob?.passes.length ?? 0 }) : t('toast.previewOff'), 'ok');
  }

  private async addRectangle(): Promise<void> {
    const count = this.store.scene.objects.size;
    const object = createObject(geometryFromRect(0, 0, 72, 42), {
      name: t('names.rectangle'),
      transform: { x: 90 + (count % 3) * 18, y: 100 + (count % 4) * 14, scaleX: 1, scaleY: 1, rotation: 0 },
    });
    this.store.execute(new AddObjectsCommand([object]));
    this.setSelection([object.id]);
  }

  private async addCircle(): Promise<void> {
    const count = this.store.scene.objects.size;
    const object = createObject(geometryFromCircle(0, 0, 34), {
      name: t('names.circle'),
      transform: { x: 210 + (count % 3) * 14, y: 150 + (count % 4) * 12, scaleX: 1, scaleY: 1, rotation: 0 },
    });
    this.store.execute(new AddObjectsCommand([object]));
    this.setSelection([object.id]);
  }

  private async addText(): Promise<void> {
    const value = await this.promptText();
    if (!value?.trim()) return;
    try {
      const fragment = await textToFragment(value, 36);
      this.store.execute(new AddObjectsCommand(fragment.objects));
      this.setSelection(fragment.objects.map((object) => object.id));
      this.toast(t('toast.textPaths'), 'ok');
    } catch (error) {
      this.toastError(error);
    }
  }

  private promptText(): Promise<string | null> {
    const dialog = document.querySelector<HTMLElement>('#text-dialog');
    const input = document.querySelector<HTMLInputElement>('#text-dialog-input');
    if (!dialog || !input) return Promise.resolve(null);
    input.value = 'CAVO';
    dialog.hidden = false;
    input.focus();
    input.select();
    return new Promise((resolve) => {
      this.textDialogResolve = resolve;
    });
  }

  private closeTextDialog(value: string | null): void {
    const dialog = document.querySelector<HTMLElement>('#text-dialog');
    if (dialog) dialog.hidden = true;
    const resolve = this.textDialogResolve;
    this.textDialogResolve = null;
    resolve?.(value);
  }

  private async addSample(): Promise<void> {
    const objects = [
      createObject(geometryFromRect(0, 0, 110, 72), { name: t('names.frame'), transform: { x: 70, y: 70, scaleX: 1, scaleY: 1, rotation: 0 } }),
      createObject(geometryFromCircle(0, 0, 30), { name: t('names.lens'), transform: { x: 218, y: 138, scaleX: 1, scaleY: 1, rotation: 0 }, laser: { ...DEFAULT_LASER, mode: 'engrave', power: 35, speed: 1800 } }),
      createObject(geometryFromRect(0, 0, 44, 88), { name: t('names.rail'), transform: { x: 268, y: 240, scaleX: 1, scaleY: 1, rotation: 28 }, laser: { ...DEFAULT_LASER, mode: 'cut', power: 70, speed: 900 } }),
    ];
    this.store.execute(new AddObjectsCommand(objects, 'Add sample'));
    this.setSelection(objects.map((object) => object.id));
    this.toast(t('toast.demoAdded'), 'ok');
  }

  private deleteSelection(): void {
    if (this.selected.size === 0) return;
    this.store.execute(new DeleteObjectsCommand([...this.selected]));
    this.setSelection([]);
  }

  private applyLaserFromInputs(): void {
    const ids = [...this.selected];
    if (ids.length === 0) return;
    const mode = document.querySelector<HTMLSelectElement>('[data-laser="mode"]')?.value as LaserAttr['mode'] ?? 'cut';
    const power = Number(document.querySelector<HTMLInputElement>('[data-laser="power"]')?.value ?? 65);
    const speed = Number(document.querySelector<HTMLInputElement>('[data-laser="speed"]')?.value ?? 1200);
    const repeat = Number(document.querySelector<HTMLInputElement>('[data-laser="repeat"]')?.value ?? 1);
    const depth = Number(document.querySelector<HTMLInputElement>('[data-laser="depth"]')?.value ?? 0);
    const grayscale = Number(document.querySelector<HTMLInputElement>('[data-laser="grayscale"]')?.value ?? 100);
    this.store.execute(new SetLaserAttrCommand(ids.map((id) => ({ kind: 'object', id })), {
      mode,
      power,
      speed,
      repeat: Math.max(1, Math.round(repeat)),
      depth,
      grayscale: Math.max(0, Math.min(100, grayscale)),
    }));
    this.toast(t('toast.laserApplied'), 'ok');
  }

  private applyLayerLaserFromInputs(): void {
    const layer = this.store.scene.layers.find((item) => item.id === this.layerTargetId) ?? this.store.scene.layers[0];
    if (!layer) return;
    const mode = document.querySelector<HTMLSelectElement>('[data-layer-laser="mode"]')?.value as LaserAttr['mode'] ?? 'cut';
    const power = Number(document.querySelector<HTMLInputElement>('[data-layer-laser="power"]')?.value ?? 65);
    const speed = Number(document.querySelector<HTMLInputElement>('[data-layer-laser="speed"]')?.value ?? 1200);
    const repeat = Number(document.querySelector<HTMLInputElement>('[data-layer-laser="repeat"]')?.value ?? 1);
    const depth = Number(document.querySelector<HTMLInputElement>('[data-layer-laser="depth"]')?.value ?? 0);
    const grayscale = Number(document.querySelector<HTMLInputElement>('[data-layer-laser="grayscale"]')?.value ?? 100);
    this.store.execute(new SetLaserAttrCommand([{ kind: 'layer', id: layer.id }], {
      mode,
      power,
      speed,
      repeat: Math.max(1, Math.round(repeat)),
      depth,
      grayscale: Math.max(0, Math.min(100, grayscale)),
    }));
    this.toast(t('toast.layerUpdated', { name: layer.name }), 'ok');
  }

  private offsetSelection(delta: number): void {
    if (this.selected.size === 0) return;
    this.store.execute(new OffsetCommand([...this.selected], delta));
  }

  private booleanSelection(operation: 'union' | 'intersect' | 'difference'): void {
    if (this.selected.size < 2) return;
    const command = new BooleanCommand([...this.selected], operation);
    this.store.execute(command);
    this.setSelection(command.resultId ? [command.resultId] : []);
  }

  private arrange(mode: ArrangeMode): void {
    if (this.selected.size === 0) return;
    this.store.execute(new ArrangeCommand([...this.selected], mode));
  }

  private selectedObjects(): SceneObject[] {
    return [...this.selected].map((id) => this.store.scene.objects.get(id)).filter((object): object is SceneObject => Boolean(object));
  }

  private setSelection(ids: string[]): void {
    this.selected = new Set(ids);
    this.renderer.setSelection(ids);
    this.refreshInspector();
    this.refreshStatus();
  }

  private toastError(error: unknown): void {
    const message = error instanceof CavoError
      ? t(error.key, error.vars)
      : error instanceof Error ? error.message : String(error);
    this.toast(message, 'error');
  }

  private toast(message: string, kind: 'ok' | 'error'): void {
    const element = document.querySelector<HTMLElement>('#toast');
    if (!element) return;
    element.textContent = message;
    element.className = `toast show ${kind}`;
    if (this.toastTimer) window.clearTimeout(this.toastTimer);
    this.toastTimer = window.setTimeout(() => element.classList.remove('show'), 2600);
  }
}

function numberField(label: string, field: string, value: number, step = 1): string {
  return `<label class="field"><span>${label}</span><input type="number" step="${step}" data-transform="${field}" value="${formatNumber(value)}"></label>`;
}

function laserField(label: string, field: string, value: number, step = 1, dataset = 'laser'): string {
  return `<label class="field"><span>${label}</span><input type="number" step="${step}" data-${dataset}="${field}" value="${formatNumber(value)}"></label>`;
}

function formatNumber(value: number): string {
  return Number.isInteger(value) ? String(value) : value.toFixed(2).replace(/0+$/, '').replace(/\.$/, '');
}

function setText(selector: string, value: string): void {
  const element = document.querySelector<HTMLElement>(selector);
  if (element) element.textContent = value;
}

function escapeHtml(value: string): string {
  return value.replace(/[&<>'"]/g, (character) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', "'": '&#39;', '"': '&quot;' }[character] ?? character));
}

function escapeAttr(value: string): string {
  return escapeHtml(value);
}
