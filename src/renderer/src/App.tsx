import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { LaserJob } from '../../core/types';
import type { ArrangeMode } from '../../core/commands';
import { SceneStore } from '../../core/store';
import { initGeometryOps } from '../../core/geometryOps';
import { loadClipperBinary } from '../../clipperBinary';
import { extractCamUnitsWithRaster } from '../../core/cam';
import { runCam } from '../../worker/workerClient';
import { preflight } from '../../core/preflight';
import { availableFontPaths } from '../../core/loaders';
import { PixiRenderer } from '../../render/pixiRenderer';
import { changeLanguage, currentLanguage, t } from '../../shell/i18n';
import { syncNativeMenu } from '../../shell/nativeMenu';
import { getResolvedTheme, getThemeChoice, setThemeChoice } from '../../shell/theme';
import { saveLanguage, type ThemeChoice } from '../../shell/preference';
import { AppCenter } from './components/AppCenter';
import { ArrayDialog, type ArrayKind } from './components/ArrayDialog';
import { MaterialTestDialog } from './components/MaterialTestDialog';
import { ProcessModeDialog } from './components/ProcessModeDialog';
import { ImageAdjustPanel } from './components/ImageAdjustPanel';
import { PreflightConfirm } from './components/PreflightConfirm';
import { ContextMenu } from './components/ui';
import { ContextToolbar } from './components/ContextToolbar';
import { Inspector } from './components/Inspector';
import { JobActions } from './components/JobActions';
import { JobContextBar } from './components/JobContextBar';
import { Stage } from './components/Stage';
import { Statusbar } from './components/Statusbar';
import { TextDialog } from './components/TextDialog';
import { UnsavedDialog } from './components/UnsavedDialog';
import { Titlebar } from './components/Titlebar';
import { Toolrail } from './components/Toolrail';
import { useCanvasInteraction } from './hooks/useCanvasInteraction';
import { useEditorActions } from './hooks/useEditorActions';
import { useLaserEditor } from './hooks/useLaserEditor';
import { useContextMenu } from './hooks/useContextMenu';
import { useImageAdjust } from './hooks/useImageAdjust';
import { useLineTool } from './hooks/useLineTool';
import { useMaterialTest } from './hooks/useMaterialTest';
import { useMeasure } from './hooks/useMeasure';
import { useNodeEdit } from './hooks/useNodeEdit';
import { usePreflightConfirm } from './hooks/usePreflightConfirm';
import { useProjectIO } from './hooks/useProjectIO';
import { useScene } from './hooks/useScene';
import { useShortcuts } from './hooks/useShortcuts';
import { useTextDialog } from './hooks/useTextDialog';
import { useUnsavedPrompt } from './hooks/useUnsavedPrompt';
import { useTextObjects } from './hooks/useTextObjects';
import { useToast } from './hooks/useToast';
import { selectedObjects } from './lib/scene';
import type { TextDialogValue, Tool } from './ui-types';

export interface AppProps {
  /** 从首页进入时要打开的工程路径（最近打开）。 */
  initialOpenPath?: string;
  /** 从首页点“打开”进入：挂载后直接弹打开对话框。 */
  initialOpenDialog?: boolean;
  /** 回首页（调用方已处理未保存改动）。 */
  onHome?: () => void;
}

export function App({ initialOpenPath, initialOpenDialog, onHome }: AppProps = {}) {
  const storeRef = useRef<SceneStore | null>(null);
  if (!storeRef.current) storeRef.current = new SceneStore();
  const store = storeRef.current;

  const rendererRef = useRef<PixiRenderer | null>(null);
  if (!rendererRef.current) rendererRef.current = new PixiRenderer();
  const renderer = rendererRef.current;

  const { scene, version } = useScene(store);
  const [selection, setSelectionState] = useState<string[]>([]);
  const selectionRef = useRef<string[]>([]);
  const [documentName, setDocumentName] = useState<string | null>(null);
  const [previewActive, setPreviewActiveState] = useState(false);
  const previewRef = useRef(false);
  const [layerTargetId, setLayerTargetId] = useState('layer_1');
  const [language, setLanguage] = useState(currentLanguage());
  const [themeChoice, setThemeChoiceState] = useState<ThemeChoice>(getThemeChoice());
  const [zoom, setZoom] = useState(1);
  const [fontPaths, setFontPaths] = useState<string[]>([]);

  const hostRef = useRef<HTMLDivElement | null>(null);
  const spaceRef = useRef(false);
  const readyRef = useRef(false);
  const jobRef = useRef<LaserJob | null>(null);
  const geometryReady = useRef<Promise<void> | null>(null);

  const [arrayOpen, setArrayOpen] = useState<ArrayKind | null>(null);
  const [appsOpen, setAppsOpen] = useState(false);
  const [materialTestOpen, setMaterialTestOpen] = useState(false);
  const [processOpen, setProcessOpen] = useState(false);
  const [imageOpen, setImageOpen] = useState(false);
  const [activeTool, setActiveTool] = useState<Tool>('select');

  const { toast, show, showError } = useToast();
  const textDialog = useTextDialog();
  const preflightConfirm = usePreflightConfirm();
  const unsaved = useUnsavedPrompt();
  const node = useNodeEdit({ store, renderer, scene, selection, show });
  const measure = useMeasure({ renderer });
  const laser = useLaserEditor({
    store,
    scene,
    selection,
    layerTargetId,
    show,
  });

  const syncZoom = useCallback(() => setZoom(renderer.getZoom()), [renderer]);

  const setSelection = useCallback((ids: string[]) => {
    selectionRef.current = ids;
    setSelectionState(ids);
    renderer.setSelection(ids);
  }, [renderer]);

  const setPreviewActive = useCallback((active: boolean) => {
    previewRef.current = active;
    setPreviewActiveState(active);
  }, []);

  const ensureGeometry = useCallback(() => {
    if (!geometryReady.current) geometryReady.current = initGeometryOps(loadClipperBinary());
    return geometryReady.current;
  }, []);

  const io = useProjectIO({
    store,
    renderer,
    previewRef,
    jobRef,
    setPreviewActive,
    setDocumentName,
    setSelection,
    onViewChange: syncZoom,
    show,
    showError,
    confirmExport: preflightConfirm.confirm,
    askUnsaved: unsaved.ask,
  });

  const handleReady = useCallback(() => {
    readyRef.current = true;
    renderer.render({ scene: store.scene, selection: selectionRef.current });
    renderer.fit();
    syncZoom();
  }, [renderer, store, syncZoom]);

  const editor = useEditorActions({ store, selectionRef, setSelection, ensureGeometry, show });
  const insertMaterialTest = useMaterialTest({ store, setSelection, show });
  const lineTool = useLineTool({
    active: activeTool === 'line',
    store,
    renderer,
    setSelection,
    onDone: () => setActiveTool('select'),
  });
  const imageAdjust = useImageAdjust({
    store,
    renderer,
    version,
    setSelection,
    onViewChange: syncZoom,
    show,
    showError,
  });
  const textObjects = useTextObjects({
    store,
    selectionRef,
    setSelection,
    promptText: textDialog.promptText,
    show,
    showError,
  });
  const {
    addRectangle,
    addCircle,
    addPolygon,
    addStar,
    addSample,
    deleteSelection,
    offsetSelection,
    booleanSelection,
    arrange,
    squareArray,
    radialArray,
    toggleLayer,
    renameObject,
    moveToLayer,
    transformObject,
    setSelectionBox,
    flipSelection,
  } = editor;
  const { addText, editTextObject } = textObjects;

  const contextActions = useMemo(() => ({
    booleanSelection,
    offsetSelection,
    arrange,
    deleteSelection,
  }), [arrange, booleanSelection, deleteSelection, offsetSelection]);

  const contextMenu = useContextMenu({
    renderer,
    selectionCount: selection.length,
    selectionRef,
    setSelection,
    actions: contextActions,
  });

  const loadPreviewJob = useCallback(async (): Promise<LaserJob> => {
    const units = await extractCamUnitsWithRaster(store.project);
    return runCam(units);
  }, [store]);

  const togglePreview = useCallback(async () => {
    const next = !previewRef.current;
    setPreviewActive(next);
    if (!next) {
      jobRef.current = null;
      renderer.previewLaserJob(null);
      show(t('toast.previewOff'), 'ok');
      return;
    }
    try {
      const job = await loadPreviewJob();
      if (!previewRef.current) return;
      jobRef.current = job;
      renderer.previewLaserJob(job);
      show(t('toast.previewing', { count: job.passes.length }), 'ok');
    } catch (error) {
      setPreviewActive(false);
      jobRef.current = null;
      renderer.previewLaserJob(null);
      showError(error);
    }
  }, [loadPreviewJob, renderer, setPreviewActive, show, showError]);

  const setTool = useCallback((tool: Tool) => {
    setActiveTool(tool);
    if (tool === 'rect') addRectangle();
    else if (tool === 'circle') addCircle();
    else if (tool === 'polygon') addPolygon();
    else if (tool === 'star') addStar();
    else if (tool === 'text') void addText();
  }, [addCircle, addPolygon, addRectangle, addStar, addText]);

  const changeLayerTarget = useCallback((id: string) => setLayerTargetId(id), []);

  const handleAction = useCallback(async (action: string) => {
    if (action === 'open' || action === 'import') await io.openFile();
    else if (action === 'save') await io.saveProject();
    else if (action === 'export-gcode') await io.exportGcode();
    else if (action === 'undo') store.undo();
    else if (action === 'redo') store.redo();
    else if (action === 'preview') togglePreview();
    else if (action === 'fit') {
      renderer.fit();
      syncZoom();
    } else if (action === 'zoom-in') {
      renderer.zoomBy(1.15);
      syncZoom();
    } else if (action === 'zoom-out') {
      renderer.zoomBy(0.87);
      syncZoom();
    } else if (action === 'add-rect') addRectangle();
    else if (action === 'add-circle') addCircle();
    else if (action === 'sample') addSample();
    else if (action === 'delete') deleteSelection();
    else if (action === 'edit-text') await editTextObject();
    else if (action === 'toggle-node-edit') node.toggle();
    else if (action === 'offset-out') await offsetSelection(1);
    else if (action === 'offset-in') await offsetSelection(-1);
    else if (action === 'boolean-union') await booleanSelection('union');
    else if (action === 'boolean-intersect') await booleanSelection('intersect');
    else if (action === 'boolean-difference') await booleanSelection('difference');
    else if (action === 'duplicate') arrange('duplicate');
    else if (action.startsWith('align-')) arrange(action.slice('align-'.length) as ArrangeMode);
    else if (action === 'distribute-x' || action === 'distribute-y') arrange(action);
    else if (action === 'flip-horizontal') flipSelection('horizontal');
    else if (action === 'flip-vertical') flipSelection('vertical');
    else if (action === 'array-open' || action === 'array-radial-open') {
      if (selectionRef.current.length === 0) show(t('toast.arrayNeedsSelection'), 'error');
      else setArrayOpen(action === 'array-open' ? 'square' : 'radial');
    } else if (action === 'material-test-open') {
      setMaterialTestOpen(true);
    } else if (action === 'apps-open') {
      setAppsOpen(true);
    } else if (action === 'measure-toggle') {
      measure.toggle();
      show(measure.active ? t('toast.measureOff') : t('toast.measureOn'), 'ok');
    } else if (action === 'process-open') {
      setProcessOpen(true);
    } else if (action === 'image-open') {
      setImageOpen(true);
    }
  }, [
    addCircle,
    addRectangle,
    addSample,
    arrange,
    booleanSelection,
    deleteSelection,
    editTextObject,
    flipSelection,
    io,
    node,
    measure,
    offsetSelection,
    renderer,
    selectionRef,
    show,
    store,
    syncZoom,
    togglePreview,
  ]);

  const applySquareArray = useCallback((params: Parameters<typeof squareArray>[0]) => {
    const count = squareArray(params);
    setArrayOpen(null);
    if (count > 0) show(t('toast.arrayAdded', { count }), 'ok');
  }, [show, squareArray]);

  const applyRadialArray = useCallback((params: Parameters<typeof radialArray>[0]) => {
    const count = radialArray(params);
    setArrayOpen(null);
    if (count > 0) show(t('toast.arrayAdded', { count }), 'ok');
  }, [radialArray, show]);

  const applyBatchProcess = useCallback((params: Parameters<typeof squareArray>[0]) => {
    setProcessOpen(false);
    if (selectionRef.current.length === 0) {
      show(t('toast.processNeedsSelection'), 'error');
      return;
    }
    const count = squareArray(params);
    if (count > 0) show(t('toast.batchReady', { count }), 'ok');
  }, [selectionRef, show, squareArray]);

  const changeLang = useCallback(async (value: string) => {
    saveLanguage(value);
    await changeLanguage(value);
    syncNativeMenu();
    setLanguage(currentLanguage());
  }, []);

  const changeTheme = useCallback((value: ThemeChoice) => {
    setThemeChoice(value);
    setThemeChoiceState(value);
  }, []);

  useCanvasInteraction(hostRef, {
    store,
    renderer,
    selectionRef,
    setSelection,
    node,
    measure,
    lineTool,
    spaceRef,
    onViewChange: syncZoom,
  });

  useShortcuts({
    dialogOpen: textDialog.initial !== null,
    spaceRef,
    store,
    renderer,
    nodeActive: node.active,
    exitNodeEdit: node.exit,
    setSelection,
    deleteSelection,
    setTool,
    saveProject: io.saveProject,
    saveProjectAs: io.saveProjectAs,
    openFile: io.openFile,
    onViewChange: syncZoom,
  });

  useEffect(() => {
    syncNativeMenu();
  }, []);

  useEffect(() => {
    void ensureGeometry();
    let cancelled = false;
    availableFontPaths()
      .then((paths) => {
        if (!cancelled) setFontPaths(paths);
      })
      .catch(() => {
        if (!cancelled) setFontPaths([]);
      });
    return () => {
      cancelled = true;
    };
  }, [ensureGeometry]);

  const nodeRef = useRef(node);
  nodeRef.current = node;
  useEffect(() => {
    if (!readyRef.current) return;
    renderer.render({ scene, selection: selectionRef.current });
    let cancelled = false;
    if (previewRef.current) {
      void loadPreviewJob()
        .then((job) => {
          if (cancelled || !previewRef.current) return;
          jobRef.current = job;
          renderer.previewLaserJob(job);
        })
        .catch((error) => {
          if (!cancelled) showError(error);
        });
    } else {
      renderer.previewLaserJob(null);
    }
    nodeRef.current.syncFromScene();
    syncZoom();
    return () => {
      cancelled = true;
    };
  }, [version, previewActive, scene, renderer, syncZoom, loadPreviewJob, showError]);

  useEffect(() => {
    window.__cavoTest = {
      objectCount: () => store.scene.objects.size,
      selectionCount: () => selectionRef.current.length,
      backgroundHex: () => renderer.backgroundHex(),
      screen: () => renderer.screenSize(),
      zoom: () => renderer.getZoom(),
      theme: () => getResolvedTheme(),
      language: () => currentLanguage(),
      selectionWidth: () => {
        const ids = selectionRef.current;
        if (ids.length !== 1) return 0;
        const object = store.scene.objects.get(ids[0]);
        return object ? renderer.objectWorldBounds(object).width : 0;
      },
      selectionHandleClient: (corner) => {
        const ids = selectionRef.current;
        if (ids.length !== 1) return null;
        const object = store.scene.objects.get(ids[0]);
        if (!object) return null;
        const b = renderer.objectWorldBounds(object);
        const world = {
          x: corner === 'tl' || corner === 'bl' ? b.x : b.x + b.width,
          y: corner === 'tl' || corner === 'tr' ? b.y : b.y + b.height,
        };
        return renderer.worldToClient(world);
      },
    };
    return () => {
      delete window.__cavoTest;
    };
  }, [renderer, store]);

  useEffect(() => {
    const onResize = () => window.setTimeout(syncZoom, 60);
    window.addEventListener('resize', onResize);
    return () => window.removeEventListener('resize', onResize);
  }, [syncZoom]);

  const goHome = useCallback(async () => {
    if (await io.ensureSaved()) onHome?.();
  }, [io, onHome]);

  // C3：把脏标记与关窗提示文案推给 main；main 关窗时据此询问。
  const dirty = store.isDirty();
  useEffect(() => {
    window.cavoNative?.setDirty?.(dirty, {
      message: t('unsaved.message'),
      detail: t('unsaved.detail'),
      save: t('toolbar.save'),
      discard: t('unsaved.discard'),
      cancel: t('dialog.cancel'),
    });
  }, [dirty, language]);

  useEffect(() => {
    window.cavoNative?.onSaveBeforeClose?.(() => {
      void io.saveProject().then((saved) => {
        if (saved) window.cavoNative?.closeNow?.();
      });
    });
  }, [io]);

  const initialOpenRef = useRef(false);
  useEffect(() => {
    if (initialOpenRef.current) return;
    initialOpenRef.current = true;
    if (initialOpenPath) void io.openPath(initialOpenPath);
    else if (initialOpenDialog) void io.openFile();
  }, [initialOpenDialog, initialOpenPath, io]);

  const objects = selectedObjects(scene, selection);
  // version 变化即场景变化；预检只读包围盒与参数，主线程同步算。
  // eslint-disable-next-line react-hooks/exhaustive-deps
  const preflightReport = useMemo(() => preflight(store.project), [store, version]);
  const inspectorTitle = objects.length === 0
    ? t('stage.nothingSelected')
    : objects.length === 1
      ? objects[0].name
      : t('status.objectsMany', { count: objects.length });
  const runAction = useCallback((action: string) => {
    void handleAction(action);
  }, [handleAction]);
  const confirmText = useCallback((value: TextDialogValue) => textDialog.close(value), [textDialog]);

  return (
    <>
      <div className="app-shell">
        <Titlebar
          documentName={documentName}
          dirty={store.isDirty()}
          onHome={() => void goHome()}
          onSaveAs={() => void io.saveProjectAs()}
          language={language}
          themeChoice={themeChoice}
          canUndo={store.canUndo()}
          canRedo={store.canRedo()}
          onOpen={() => void io.openFile()}
          onSave={() => void io.saveProject()}
          onUndo={() => store.undo()}
          onRedo={() => store.redo()}
          onLanguage={(value) => void changeLang(value)}
          onTheme={changeTheme}
        />
        <div className="workspace">
          <Toolrail
            activeTool={activeTool}
            onTool={setTool}
            onImport={() => void io.openFile()}
            onSample={addSample}
            onProcessMode={() => setProcessOpen(true)}
            onApps={() => setAppsOpen((open) => !open)}
            onImageAdjust={() => setImageOpen(true)}
            onComingSoon={() => show(t('toolbar.comingSoon'), 'ok')}
            onFit={() => {
              renderer.fit();
              syncZoom();
            }}
          />
          <Stage
            renderer={renderer}
            hostRef={hostRef}
            scene={scene}
            previewActive={previewActive}
            node={node}
            toast={toast}
            onReady={handleReady}
            onContextMenu={contextMenu.onContextMenu}
            drawer={appsOpen ? <AppCenter onClose={() => setAppsOpen(false)} onRun={runAction} /> : null}
            contextBar={(
              <ContextToolbar
                objects={objects}
                onBox={setSelectionBox}
                onRotation={(id, degrees) => transformObject(id, 'rotation', degrees)}
                onAction={runAction}
              />
            )}
            onFit={() => {
              renderer.fit();
              syncZoom();
            }}
            onZoomIn={() => {
              renderer.zoomBy(1.15);
              syncZoom();
            }}
            onZoomOut={() => {
              renderer.zoomBy(0.87);
              syncZoom();
            }}
          />
          <Inspector
            title={inspectorTitle}
            count={objects.length}
            empty={objects.length === 0 ? {
              scene,
              layer: laser.layer,
              layerLaser: laser.layerLaser,
              onLayerTarget: changeLayerTarget,
              onApplyLaser: (attr) => laser.applyLaser('layer', attr),
              onToggleLayer: toggleLayer,
              onAction: runAction,
              preflight: preflightReport,
              onSelectObjects: setSelection,
            } : null}
            selection={objects.length > 0 ? {
              scene,
              objects,
              objectLaser: laser.objectLaser,
              onApplyLaser: (attr) => laser.applyLaser('object', attr),
              onOutput: laser.setOutput,
              onAction: runAction,
              onName: renameObject,
              onLayerId: moveToLayer,
            } : null}
            context={(
              <JobContextBar
                materialId={laser.materialId}
                thickness={laser.thickness}
                onMaterial={laser.chooseMaterial}
                onThickness={laser.setThickness}
                onProcessMode={() => setProcessOpen(true)}
              />
            )}
            actions={(
              <JobActions
                previewActive={previewActive}
                onPreview={togglePreview}
                onProcess={() => void io.exportGcode()}
              />
            )}
          />
        </div>
        <Statusbar objectCount={scene.objects.size} selectionCount={selection.length} zoom={zoom} measureDistance={measure.distance} />
      </div>
      <input
        id="browser-file"
        ref={io.fileInputRef}
        type="file"
        hidden
        accept=".svg,.dxf,.png,.jpg,.jpeg,.webp,.bmp,.cavo"
        onChange={io.handleFileChange}
      />
      {textDialog.initial ? (
        <TextDialog
          initial={textDialog.initial}
          fontPaths={fontPaths}
          onCancel={() => textDialog.close(null)}
          onConfirm={confirmText}
        />
      ) : null}
      {materialTestOpen ? (
        <MaterialTestDialog
          onCancel={() => setMaterialTestOpen(false)}
          onApply={(params) => {
            setMaterialTestOpen(false);
            void insertMaterialTest(params);
          }}
        />
      ) : null}
      {arrayOpen ? (
        <ArrayDialog
          initialKind={arrayOpen}
          onCancel={() => setArrayOpen(null)}
          onApplySquare={applySquareArray}
          onApplyRadial={applyRadialArray}
        />
      ) : null}
      {processOpen ? (
        <ProcessModeDialog
          onCancel={() => setProcessOpen(false)}
          onPlanar={() => setProcessOpen(false)}
          onBatch={applyBatchProcess}
        />
      ) : null}
      {unsaved.open ? <UnsavedDialog onResolve={unsaved.resolve} /> : null}
      {preflightConfirm.issues ? (
        <PreflightConfirm scene={scene} issues={preflightConfirm.issues} onResolve={preflightConfirm.resolve} />
      ) : null}
      {imageOpen ? (
        <ImageAdjustPanel api={imageAdjust} onClose={() => setImageOpen(false)} />
      ) : null}
      <ContextMenu
        open={contextMenu.open}
        x={contextMenu.x}
        y={contextMenu.y}
        items={contextMenu.items}
        onClose={contextMenu.close}
        aria-label={t('ctx.menuAria')}
      />
    </>
  );
}
