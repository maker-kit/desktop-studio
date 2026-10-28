import { useCallback, type MutableRefObject } from 'react';
import type { SceneStore } from '../../../core/store';
import { AddObjectsCommand, MutateCommand } from '../../../core/commands';
import { cloneGeometry } from '../../../core/geometry';
import { textToFragment } from '../../../core/loaders';
import { t } from '../../../shell/i18n';
import type { TextDialogInitial, TextDialogValue, ToastKind } from '../ui-types';
import { selectedObjects } from '../lib/scene';

interface TextObjectsArgs {
  store: SceneStore;
  selectionRef: MutableRefObject<string[]>;
  setSelection: (ids: string[]) => void;
  promptText: (initial?: TextDialogInitial) => Promise<TextDialogValue | null>;
  show: (text: string, kind: ToastKind) => void;
  showError: (error: unknown) => void;
}

export function useTextObjects(args: TextObjectsArgs) {
  const { store, selectionRef, setSelection, promptText, show, showError } = args;

  const addText = useCallback(async () => {
    const value = await promptText();
    if (!value?.content.trim()) return;
    try {
      const fragment = await textToFragment(value.content, value.size, value.fontPath, value.lineHeight);
      store.execute(new AddObjectsCommand(fragment.objects));
      setSelection(fragment.objects.map((object) => object.id));
      show(t('toast.textPaths'), 'ok');
    } catch (error) {
      showError(error);
    }
  }, [promptText, setSelection, show, showError, store]);

  const editTextObject = useCallback(async () => {
    const object = selectedObjects(store.scene, selectionRef.current)[0];
    if (!object?.text) return;
    const value = await promptText(object.text);
    if (!value) return;
    try {
      const fragment = await textToFragment(value.content, value.size, value.fontPath, value.lineHeight);
      const generated = fragment.objects[0];
      if (!generated) return;
      store.execute(new MutateCommand('Edit text', (project) => {
        const target = project.scene.objects.get(object.id);
        if (!target) return;
        target.geometry = cloneGeometry(generated.geometry);
        target.text = generated.text;
      }));
      show(t('toast.textUpdated'), 'ok');
    } catch (error) {
      showError(error);
    }
  }, [promptText, selectionRef, show, showError, store]);

  return { addText, editTextObject };
}
