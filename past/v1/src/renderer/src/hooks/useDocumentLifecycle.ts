import { useCallback, useEffect, useRef } from 'react';
import type { SceneStore } from '../../../core/store';
import { t } from '../../../shell/i18n';
import type { ProjectIOApi } from './useProjectIO';

interface DocumentLifecycleArgs {
  store: SceneStore;
  io: ProjectIOApi;
  /** 切换语言后重推关窗文案。 */
  language: string;
  initialOpenPath?: string;
  initialOpenDialog?: boolean;
  onHome?: () => void;
}

/**
 * 工程文档的生命周期（C3 + R12）：进入编辑器时打开指定工程、回首页前处理未保存改动、
 * 把脏标记推给 main（关窗询问）、响应 main 的“先保存再关”。
 */
export function useDocumentLifecycle(args: DocumentLifecycleArgs): { dirty: boolean; goHome: () => Promise<void> } {
  const { store, io, language, initialOpenPath, initialOpenDialog, onHome } = args;
  const dirty = store.isDirty();

  const goHome = useCallback(async () => {
    if (await io.ensureSaved()) onHome?.();
  }, [io, onHome]);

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

  return { dirty, goHome };
}
