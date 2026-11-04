import { useCallback, useRef, type ChangeEvent, type MutableRefObject, type RefObject } from 'react';
import type { LaserJob } from '../../../core/types';
import type { SceneStore } from '../../../core/store';
import { addAsset } from '../../../core/assets';
import { ImportCommand } from '../../../core/commands';
import { extractCamUnitsWithRaster } from '../../../core/cam';
import { gcodeFileName, renderGcode } from '../../../core/gcodeDialect';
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
  /** 有未保存改动时问用户：保存 / 不保存 / 取消（C3）。 */
  askUnsaved: () => Promise<UnsavedChoice>;
}

export type UnsavedChoice = 'save' | 'discard' | 'cancel';

function baseName(filePath: string): string {
  return filePath.split(/[\\/]/).pop() ?? filePath;
}

export interface ProjectIOApi {
  fileInputRef: RefObject<HTMLInputElement | null>;
  handleFileChange: (event: ChangeEvent<HTMLInputElement>) => void;
  openFile: () => Promise<void>;
  /** 按已知路径打开工程（首页最近打开）。 */
  openPath: (filePath: string) => Promise<boolean>;
  /** 有路径则直接写回，否则弹“另存为”。返回是否已保存。 */
  saveProject: () => Promise<boolean>;
  saveProjectAs: () => Promise<boolean>;
  /** 有未保存改动时询问；返回 true 表示可以继续（已保存或放弃改动）。 */
  ensureSaved: () => Promise<boolean>;
  exportGcode: () => Promise<void>;
  /** 生成当前工程的 job 文件并交给主进程下发（upload → download → load → start）。 */
  dispatchJob: () => Promise<void>;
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
    askUnsaved,
  } = args;
  const currentPathRef = useRef<string | null>(null);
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

  const saveBytes = useCallback(async (name: string, bytes: Uint8Array, mime: string, targetPath?: string): Promise<string | null> => {
    if (window.cavoNative?.saveFile) return window.cavoNative.saveFile(name, bytes, targetPath);
    downloadBytes(name, bytes, mime);
    return name;
  }, []);

  const writeProject = useCallback(async (targetPath: string | null): Promise<boolean> => {
    if (store.scene.objects.size === 0) {
      show(t('toast.nothingToSave'), 'error');
      return false;
    }
    const job = previewRef.current ? await runCam(await extractCamUnitsWithRaster(store.project)) : jobRef.current;
    const bytes = saveCavo(store.project, job);
    const name = targetPath ? baseName(targetPath) : t('app.untitledName');
    const saved = await saveBytes(name, bytes, 'application/zip', targetPath ?? undefined);
    if (!saved) return false;
    currentPathRef.current = saved;
    store.markSaved();
    setDocumentName(baseName(saved));
    void window.cavoNative?.recentAdd?.(saved);
    show(t('toast.saved'), 'ok');
    return true;
  }, [jobRef, previewRef, saveBytes, setDocumentName, show, store]);

  const saveProject = useCallback(() => writeProject(currentPathRef.current), [writeProject]);
  const saveProjectAs = useCallback(() => writeProject(null), [writeProject]);

  const ensureSaved = useCallback(async (): Promise<boolean> => {
    if (!store.isDirty()) return true;
    const choice = await askUnsaved();
    if (choice === 'cancel') return false;
    if (choice === 'discard') return true;
    return saveProject();
  }, [askUnsaved, saveProject, store]);

  const loadProjectFile = useCallback((file: ImportInput) => {
    const loaded = loadCavo(file.data);
    previewRef.current = false;
    setPreviewActive(false);
    setSelection([]);
    store.loadProject(loaded.project);
    jobRef.current = loaded.job;
    currentPathRef.current = file.path ?? null;
    setDocumentName(file.name);
    if (file.path) void window.cavoNative?.recentAdd?.(file.path);
    renderer.render({ scene: store.scene, selection: [] });
    renderer.fit();
    onViewChange();
    show(t('toast.opened', { name: file.name }), 'ok');
  }, [jobRef, onViewChange, previewRef, renderer, setDocumentName, setPreviewActive, setSelection, show, store]);

  const openPath = useCallback(async (filePath: string): Promise<boolean> => {
    try {
      const file = await window.cavoNative?.readFile(filePath);
      if (!file) return false;
      loadProjectFile({ name: file.name, data: file.data, path: file.path });
      return true;
    } catch (error) {
      showError(error);
      return false;
    }
  }, [loadProjectFile, showError]);

  const openFile = useCallback(async () => {
    try {
      const file = await pickFile();
      if (!file) return;
      if (formatFromName(file.name) === 'cavo') {
        // 打开工程会替换当前工程：先处理未保存改动。
        if (!(await ensureSaved())) return;
        loadProjectFile(file);
        return;
      }
      const asset = addAsset(store.project, file.name, file.data, mimeForName(file.name), file.path);
      const fragment = await loadImportFile(store.project, asset);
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
  }, [ensureSaved, loadProjectFile, onViewChange, pickFile, renderer, setSelection, show, showError, store]);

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
    const dialect = store.scene.canvas.gcodeDialect ?? 'standard';
    const bytes = new TextEncoder().encode(renderGcode(job, dialect));
    const saved = await saveBytes(gcodeFileName(dialect), bytes, 'text/plain');
    if (saved) show(t('toast.exported', { count: job.passes.length }), 'ok');
  }, [confirmExport, saveBytes, show, store]);

  const dispatchJob = useCallback(async () => {
    if (store.scene.objects.size === 0) {
      show(t('toast.nothingToExport'), 'error');
      return;
    }
    if (!(await confirmExport(preflight(store.project).issues))) {
      show(t('preflight.exportCancelled'), 'ok');
      return;
    }
    const job = await runCam(await extractCamUnitsWithRaster(store.project));
    const dialect = store.scene.canvas.gcodeDialect ?? 'standard';
    const bytes = new TextEncoder().encode(renderGcode(job, dialect));
    await window.cavoNative?.iot?.dispatchJob(bytes);
  }, [confirmExport, show, store]);

  return { fileInputRef, handleFileChange, openFile, openPath, saveProject, saveProjectAs, ensureSaved, exportGcode, dispatchJob };
}
