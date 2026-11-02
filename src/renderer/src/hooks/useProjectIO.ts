import { useCallback, useRef, type ChangeEvent, type MutableRefObject, type RefObject } from 'react';
import type { LaserJob } from '../../../core/types';
import type { SceneStore } from '../../../core/store';
import { addAsset } from '../../../core/assets';
import { ImportCommand } from '../../../core/commands';
import { extractCamUnitsWithRaster, laserJobToGcode } from '../../../core/cam';
import { runCam } from '../../../worker/workerClient';
import { formatFromName, loadImportFile, mimeForName } from '../../../core/loaders';
import { downloadBytes, loadCavo, saveCavo } from '../../../core/project';
import { preflight, type PreflightIssue } from '../../../core/preflight';
import { t } from '../../../shell/i18n';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import type { ImportInput, ToastKind } from '../ui-types';

interface ProjectIOArgs {
  store: SceneStore;
  renderer: PixiRenderer;
  previewRef: MutableRefObject<boolean>;
  jobRef: MutableRefObject<LaserJob | null>;
  setPreviewActive: (active: boolean) => void;
  setDocumentName: (name: string | null) => void;
  setSelection: (ids: string[]) => void;
  onViewChange: () => void;
  show: (text: string, kind: ToastKind) => void;
  showError: (error: unknown) => void;
  /** 导出闸门：有预检问题时由用户决定是否继续。 */
  confirmExport: (issues: PreflightIssue[]) => Promise<boolean>;
}

export interface ProjectIOApi {
  fileInputRef: RefObject<HTMLInputElement | null>;
  handleFileChange: (event: ChangeEvent<HTMLInputElement>) => void;
  openFile: () => Promise<void>;
  saveProject: () => Promise<void>;
  exportGcode: () => Promise<void>;
}

export function useProjectIO(args: ProjectIOArgs): ProjectIOApi {
  const {
    store,
    renderer,
    previewRef,
    jobRef,
    setPreviewActive,
    setDocumentName,
    setSelection,
    onViewChange,
    show,
    showError,
    confirmExport,
  } = args;
  const fileInputRef = useRef<HTMLInputElement | null>(null);
  const pendingRef = useRef<((file: ImportInput | null) => void) | null>(null);

  const handleFileChange = useCallback((event: ChangeEvent<HTMLInputElement>) => {
    const input = event.currentTarget;
    const file = input.files?.[0];
    const resolve = pendingRef.current;
    pendingRef.current = null;
    if (!resolve) return;
    if (!file) {
      resolve(null);
      return;
    }
    file.arrayBuffer()
      .then((buffer) => resolve({ name: file.name, data: new Uint8Array(buffer) }))
      .catch(() => resolve(null));
  }, []);

  const pickFile = useCallback(async (): Promise<ImportInput | null> => {
    if (window.cavoNative?.openFile) {
      const file = await window.cavoNative.openFile([
        { name: t('dialog.filtersDesign'), extensions: ['svg', 'dxf', 'png', 'jpg', 'jpeg', 'webp', 'bmp', 'cavo'] },
        { name: t('dialog.filtersAll'), extensions: ['*'] },
      ]);
      return file ? { name: file.name, data: file.data, path: file.path } : null;
    }
    const input = fileInputRef.current;
    if (!input) return null;
    input.value = '';
    return new Promise<ImportInput | null>((resolve) => {
      pendingRef.current = resolve;
      if (!window.cavoNative?.e2e) input.click();
    });
  }, []);

  const openFile = useCallback(async () => {
    try {
      const file = await pickFile();
      if (!file) return;
      if (formatFromName(file.name) === 'cavo') {
        const loaded = loadCavo(file.data);
        previewRef.current = false;
        setPreviewActive(false);
        setSelection([]);
        store.loadProject(loaded.project);
        jobRef.current = loaded.job;
        setDocumentName(file.name);
        renderer.render({ scene: store.scene, selection: [] });
        renderer.fit();
        onViewChange();
        show(t('toast.opened', { name: file.name }), 'ok');
        return;
      }
      const asset = addAsset(store.project, file.name, file.data, mimeForName(file.name), file.path);
      const fragment = await loadImportFile(store.project, asset);
      // 位图对象回填源资产 id——真 2.5D 栅格雕刻据此回取原始灰度。
      if (formatFromName(file.name) === 'bitmap') {
        for (const object of fragment.objects) object.sourceAssetId = asset.id;
      }
      store.execute(new ImportCommand(fragment.objects, asset, `Import ${file.name}`));
      const ids = fragment.objects.map((object) => object.id);
      setSelection(ids);
      renderer.render({ scene: store.scene, selection: ids });
      renderer.fit();
      onViewChange();
      show(
        t(fragment.objects.length === 1 ? 'toast.importedOne' : 'toast.importedMany', { count: fragment.objects.length }),
        'ok',
      );
    } catch (error) {
      showError(error);
    }
  }, [jobRef, onViewChange, pickFile, previewRef, renderer, setDocumentName, setPreviewActive, setSelection, show, showError, store]);

  const saveBytes = useCallback(async (name: string, bytes: Uint8Array, mime: string): Promise<boolean> => {
    if (window.cavoNative?.saveFile) {
      const path = await window.cavoNative.saveFile(name, bytes);
      return Boolean(path);
    }
    downloadBytes(name, bytes, mime);
    return true;
  }, []);

  const saveProject = useCallback(async () => {
    if (store.scene.objects.size === 0) {
      show(t('toast.nothingToSave'), 'error');
      return;
    }
    const job = previewRef.current ? await runCam(await extractCamUnitsWithRaster(store.project)) : jobRef.current;
    const bytes = saveCavo(store.project, job);
    const saved = await saveBytes(t('app.untitledName'), bytes, 'application/zip');
    if (saved) show(t('toast.saved'), 'ok');
  }, [jobRef, previewRef, saveBytes, show, store]);

  const exportGcode = useCallback(async () => {
    if (store.scene.objects.size === 0) {
      show(t('toast.nothingToExport'), 'error');
      return;
    }
    if (!(await confirmExport(preflight(store.project).issues))) {
      show(t('preflight.exportCancelled'), 'ok');
      return;
    }
    const job = await runCam(await extractCamUnitsWithRaster(store.project));
    const gcode = laserJobToGcode(job);
    const bytes = new TextEncoder().encode(gcode);
    const saved = await saveBytes('cavo-job.gcode', bytes, 'text/plain');
    if (saved) show(t('toast.exported', { count: job.passes.length }), 'ok');
  }, [confirmExport, saveBytes, show, store]);

  return { fileInputRef, handleFileChange, openFile, saveProject, exportGcode };
}
