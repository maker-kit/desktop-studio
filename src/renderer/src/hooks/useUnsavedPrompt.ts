import { useCallback, useRef, useState } from 'react';
import type { UnsavedChoice } from './useProjectIO';

export interface UnsavedPromptApi {
  open: boolean;
  ask: () => Promise<UnsavedChoice>;
  resolve: (choice: UnsavedChoice) => void;
}

// 未保存改动提示（C3）：打开其他工程 / 回首页前询问 保存 / 不保存 / 取消。
export function useUnsavedPrompt(): UnsavedPromptApi {
  const pendingRef = useRef<((choice: UnsavedChoice) => void) | null>(null);
  const [open, setOpen] = useState(false);

  const ask = useCallback(() => new Promise<UnsavedChoice>((resolve) => {
    pendingRef.current = resolve;
    setOpen(true);
  }), []);

  const resolve = useCallback((choice: UnsavedChoice) => {
    const pending = pendingRef.current;
    pendingRef.current = null;
    setOpen(false);
    pending?.(choice);
  }, []);

  return { open, ask, resolve };
}
