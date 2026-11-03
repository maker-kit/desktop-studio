import { useEffect, useRef, type MutableRefObject } from 'react';
import type { SceneStore } from '../../../core/store';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import type { Tool } from '../ui-types';

interface ShortcutArgs {
  dialogOpen: boolean;
  spaceRef: MutableRefObject<boolean>;
  store: SceneStore;
  renderer: PixiRenderer;
  nodeActive: boolean;
  exitNodeEdit: () => void;
  setSelection: (ids: string[]) => void;
  deleteSelection: () => void;
  setTool: (tool: Tool) => void;
  saveProject: () => Promise<unknown>;
  saveProjectAs: () => Promise<unknown>;
  openFile: () => Promise<void>;
  group: () => void;
  ungroup: () => void;
  onViewChange: () => void;
}

export function useShortcuts(args: ShortcutArgs): void {
  const argsRef = useRef(args);
  argsRef.current = args;

  useEffect(() => {
    const onKeyDown = (event: KeyboardEvent) => {
      const current = argsRef.current;
      if (current.dialogOpen) return;
      const target = event.target as HTMLElement | null;
      if (target && ['INPUT', 'SELECT', 'TEXTAREA'].includes(target.tagName)) return;
      if (event.code === 'Space') {
        current.spaceRef.current = true;
        event.preventDefault();
        return;
      }
      const mod = event.metaKey || event.ctrlKey;
      const key = event.key.toLowerCase();
      if (mod && key === 'z') {
        event.preventDefault();
        if (event.shiftKey) current.store.redo();
        else current.store.undo();
      } else if (mod && key === 's') {
        event.preventDefault();
        void (event.shiftKey ? current.saveProjectAs() : current.saveProject());
      } else if (mod && key === 'g') {
        event.preventDefault();
        if (event.shiftKey) current.ungroup();
        else current.group();
      } else if (mod && key === 'o') {
        event.preventDefault();
        void current.openFile();
      } else if (event.key === 'Delete' || event.key === 'Backspace') {
        event.preventDefault();
        current.deleteSelection();
      } else if (event.key === 'Escape') {
        if (current.nodeActive) current.exitNodeEdit();
        else current.setSelection([]);
      } else if (key === 'v') current.setTool('select');
      else if (key === 'r') current.setTool('rect');
      else if (key === 'l') current.setTool('line');
      else if (key === 'c') current.setTool('circle');
      else if (key === 't') current.setTool('text');
      else if (key === 'f') {
        current.renderer.fit();
        current.onViewChange();
      }
    };
    const onKeyUp = (event: KeyboardEvent) => {
      if (event.code === 'Space') argsRef.current.spaceRef.current = false;
    };
    window.addEventListener('keydown', onKeyDown);
    window.addEventListener('keyup', onKeyUp);
    return () => {
      window.removeEventListener('keydown', onKeyDown);
      window.removeEventListener('keyup', onKeyUp);
    };
  }, []);
}
