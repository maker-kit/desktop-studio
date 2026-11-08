import { useCallback, useState, type MutableRefObject } from 'react';
import type { SceneStore } from '../../../core/store';
import type { Id, TextMeta } from '../../../core/types';
import { AddObjectsCommand, MutateCommand } from '../../../core/commands';
import { cloneGeometry } from '../../../core/geometry';
import { textToFragment } from '../../../core/loaders';
import { t } from '../../../shell/i18n';
import type { ToastKind } from '../ui-types';

interface TextEditingArgs {
  store: SceneStore;
  selectionRef: MutableRefObject<string[]>;
  setSelection: (ids: string[]) => void;
  show: (text: string, kind: ToastKind) => void;
  showError: (error: unknown) => void;
}

export interface TextEditingState {
  id: Id;
  content: string;
}

export interface TextEditingApi {
  editing: TextEditingState | null;
  /** 直接在画布中心生成默认文字并进入原地编辑（不弹窗）。 */
  addText: () => Promise<void>;
  /** 双击 / 右键 / 上下文栏：原地编辑选中的文字。 */
  startEdit: (id?: Id) => void;
  commit: (content: string) => Promise<void>;
  cancel: () => void;
  /** 上下文栏改字体 / 字号 / 行距。 */
  setStyle: (id: Id, patch: Partial<Omit<TextMeta, 'content'>>) => Promise<void>;
}

const DEFAULT_SIZE = 36;
const DEFAULT_LINE_HEIGHT = 1.2;

export function useTextEditing({ store, selectionRef, setSelection, show, showError }: TextEditingArgs): TextEditingApi {
  const [editing, setEditing] = useState<TextEditingState | null>(null);

  // 按新的文字元数据重新生成轮廓，位置不动；一步撤销。
  const regenerate = useCallback(async (id: Id, meta: TextMeta, label: string) => {
    const fragment = await textToFragment(meta.content, meta.size, meta.fontPath, meta.lineHeight);
    const generated = fragment.objects[0];
    if (!generated) return;
    store.execute(new MutateCommand(label, (project) => {
      const target = project.scene.objects.get(id);
      if (!target) return;
      target.geometry = cloneGeometry(generated.geometry);
      target.text = generated.text;
      target.name = generated.name;
    }));
  }, [store]);

  const addText = useCallback(async () => {
    try {
      const fragment = await textToFragment(t('text.default'), DEFAULT_SIZE, undefined, DEFAULT_LINE_HEIGHT);
      store.execute(new AddObjectsCommand(fragment.objects, 'Add text'));
      const ids = fragment.objects.map((object) => object.id);
      setSelection(ids);
      if (ids[0]) setEditing({ id: ids[0], content: t('text.default') });
    } catch (error) {
      showError(error);
    }
  }, [setSelection, showError, store]);

  const startEdit = useCallback((id?: Id) => {
    const targetId = id ?? (selectionRef.current.length === 1 ? selectionRef.current[0] : undefined);
    const object = targetId ? store.scene.objects.get(targetId) : undefined;
    if (!object?.text) return;
    setSelection([object.id]);
    setEditing({ id: object.id, content: object.text.content });
  }, [selectionRef, setSelection, store]);

  const commit = useCallback(async (content: string) => {
    const current = editing;
    setEditing(null);
    if (!current) return;
    const object = store.scene.objects.get(current.id);
    // 清空视为取消：保留原文字，不删对象。
    if (!object?.text || !content.trim() || content === object.text.content) return;
    try {
      await regenerate(object.id, { ...object.text, content }, 'Edit text');
      show(t('toast.textUpdated'), 'ok');
    } catch (error) {
      showError(error);
    }
  }, [editing, regenerate, show, showError, store]);

  const cancel = useCallback(() => setEditing(null), []);

  const setStyle = useCallback(async (id: Id, patch: Partial<Omit<TextMeta, 'content'>>) => {
    const object = store.scene.objects.get(id);
    if (!object?.text) return;
    try {
      await regenerate(id, { ...object.text, ...patch }, 'Text style');
    } catch (error) {
      showError(error);
    }
  }, [regenerate, showError, store]);

  return { editing, addText, startEdit, commit, cancel, setStyle };
}
