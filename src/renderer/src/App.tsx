import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { isBitmapObject, type LaserJob } from '../../core/types';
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
import { ImageAdjustDrawer } from './components/ImageAdjustDrawer';
import { SetGcodeDialectCommand, SetImageAdjustCommand } from '../../core/jobCommands';
import { GroupCommand, hasGroup, UngroupCommand } from '../../core/groups';
import type { ArrayKind } from './components/ArrayDialog';
import { EditorDialogs } from './components/EditorDialogs';
import { ContextMenu } from './components/ui';
import { ContextToolbar } from './components/ContextToolbar';
import { Inspector } from './components/Inspector';
import { JobActions } from './components/JobActions';
import { JobContextBar } from './components/JobContextBar';
import { Stage } from './components/Stage';
import { Statusbar } from './components/Statusbar';
import { Titlebar } from './components/Titlebar';
import { Toolrail } from './components/Toolrail';
import { useCanvasInteraction } from './hooks/useCanvasInteraction';
import { useEditorActions } from './hooks/useEditorActions';
import { useLaserEditor } from './hooks/useLaserEditor';
import { useContextMenu } from './hooks/useContextMenu';
import { useBitmapLayer } from './hooks/useBitmapLayer';
import { useTraceBitmap } from './hooks/useTraceBitmap';
import { useDocumentLifecycle } from './hooks/useDocumentLifecycle';
import { useLineTool } from './hooks/useLineTool';
import { useMaterialTest } from './hooks/useMaterialTest';
import { useMeasure } from './hooks/useMeasure';
import { useNodeEdit } from './hooks/useNodeEdit';
import { usePreflightConfirm } from './hooks/usePreflightConfirm';
import { useProjectIO } from './hooks/useProjectIO';
import { useScene } from './hooks/useScene';
import { useShortcuts } from './hooks/useShortcuts';
import { useUnsavedPrompt } from './hooks/useUnsavedPrompt';
import { useTextEditing } from './hooks/useTextEditing';
import { TextEditOverlay } from './components/TextEditOverlay';
import { useToast } from './hooks/useToast';
import { selectedObjects } from './lib/scene';
import type { Tool } from './ui-types';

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
  // 左侧抽屉同一时间只开一个：应用中心 / 图像调节。
  const [drawer, setDrawer] = useState<'apps' | 'image' | null>(null);
  const [materialTestOpen, setMaterialTestOpen] = useState(false);
  const [processOpen, setProcessOpen] = useState(false);
  const [activeTool, setActiveTool] = useState<Tool>('select');

  const { toast, show, showError } = useToast();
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
  const bitmapLayer = useBitmapLayer({ store, renderer, version });
  const traceBitmap = useTraceBitmap({ store, layer: bitmapLayer, selectionRef, setSelection, show, showError });
  const textEditing = useTextEditing({ store, selectionRef, setSelection, show, showError });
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
  const { addText, startEdit: editTextObject } = textEditing;

  const groupSelection = useCallback(() => {
    if (selectionRef.current.length < 2) return;
    store.execute(new GroupCommand([...selectionRef.current]));
    show(t('toast.grouped'), 'ok');
  }, [selectionRef, show, store]);

  const ungroupSelection = useCallback(() => {
    if (!hasGroup(store.scene, selectionRef.current)) return;
    store.execute(new UngroupCommand([...selectionRef.current]));
    show(t('toast.ungrouped'), 'ok');
  }, [selectionRef, show, store]);

  const contextActions = useMemo(() => ({
    booleanSelection,
    offsetSelection,
    arrange,
    deleteSelection,
    editText: () => editTextObject(),
    group: () => groupSelection(),
    ungroup: () => ungroupSelection(),
  }), [arrange, booleanSelection, deleteSelection, editTextObject, groupSelection, offsetSelection, ungroupSelection]);

  const contextMenu = useContextMenu({
    renderer,
    selectionCount: selection.length,
    canEditText: selection.length === 1 && Boolean(scene.objects.get(selection[0])?.text),
    hasGroup: hasGroup(scene, selection),
    sceneOf: () => store.scene,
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
    else if (action === 'edit-text') editTextObject();
    else if (action === 'group') groupSelection();
    else if (action === 'ungroup') ungroupSelection();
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
      setDrawer('apps');
    } else if (action === 'measure-toggle') {
      measure.toggle();
      show(measure.active ? t('toast.measureOff') : t('toast.measureOn'), 'ok');
    } else if (action === 'process-open') {
      setProcessOpen(true);
    } else if (action === 'image-open') {
      setDrawer('image');
    } else if (action === 'image-trace') {
      await traceBitmap();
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
    groupSelection,
    ungroupSelection,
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
    traceBitmap,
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
    onDoubleClickObject: (id) => editTextObject(id),
    spaceRef,
    onViewChange: syncZoom,
  });

  useShortcuts({
    dialogOpen: textEditing.editing !== null,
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
    group: groupSelection,
    ungroup: ungroupSelection,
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
      bitmapCount: () => renderer.bitmapCount(),
      hotHandle: () => renderer.hotHandleCorner(),
      hotHandleClient: () => renderer.hotHandleClient(),
      selectionPositions: () => {
        const ids = selectionRef.current;
        const object = ids.length === 1 ? store.scene.objects.get(ids[0]) : undefined;
        if (!object) return null;
        return { rendered: renderer.renderedPosition(object.id), stored: { x: object.transform.x, y: object.transform.y } };
      },
      selectionImageAdjust: () => {
        const ids = selectionRef.current;
        const object = ids.length === 1 ? store.scene.objects.get(ids[0]) : undefined;
        return object?.imageAdjust ? { ...object.imageAdjust } : null;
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

  const { dirty, goHome } = useDocumentLifecycle({ store, io, language, initialOpenPath, initialOpenDialog, onHome });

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

  return (
    <>
      <div className="app-shell">
        <Titlebar
          documentName={documentName}
          dirty={dirty}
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
            onApps={() => setDrawer((open) => (open === 'apps' ? null : 'apps'))}
            onImageAdjust={() => setDrawer('image')}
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
            drawer={drawer === 'apps' ? (
              <AppCenter onClose={() => setDrawer(null)} onRun={runAction} />
            ) : drawer === 'image' ? (
              <ImageAdjustDrawer
                object={objects.length === 1 && isBitmapObject(objects[0]) ? objects[0] : null}
                onPreview={bitmapLayer.preview}
                onCancelPreview={bitmapLayer.resetPreview}
                onCommit={(id, ops) => store.execute(new SetImageAdjustCommand(id, ops))}
                onClose={() => setDrawer(null)}
              />
            ) : null}
            contextBar={(
              <ContextToolbar
                objects={objects}
                fontPaths={fontPaths}
                onTextStyle={(id, patch) => void textEditing.setStyle(id, patch)}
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
                dialect={scene.canvas.gcodeDialect ?? 'standard'}
                onDialect={(dialect) => store.execute(new SetGcodeDialectCommand(dialect))}
              />
            )}
            actions={(
              <JobActions
                previewActive={previewActive}
                onPreview={togglePreview}
                onProcess={() => void io.exportGcode()}
                onDispatchJob={() => void io.dispatchJob()}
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
      {textEditing.editing ? (
        <TextEditOverlay
          key={textEditing.editing.id}
          editing={textEditing.editing}
          scene={scene}
          renderer={renderer}
          onCommit={(content) => void textEditing.commit(content)}
          onCancel={textEditing.cancel}
        />
      ) : null}
      <EditorDialogs
        scene={scene}
        materialTestOpen={materialTestOpen}
        onCloseMaterialTest={() => setMaterialTestOpen(false)}
        onInsertMaterialTest={(params) => void insertMaterialTest(params)}
        arrayKind={arrayOpen}
        onCloseArray={() => setArrayOpen(null)}
        onApplySquare={applySquareArray}
        onApplyRadial={applyRadialArray}
        processOpen={processOpen}
        onCloseProcess={() => setProcessOpen(false)}
        onApplyBatch={applyBatchProcess}
        unsaved={unsaved}
        preflightConfirm={preflightConfirm}
      />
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
