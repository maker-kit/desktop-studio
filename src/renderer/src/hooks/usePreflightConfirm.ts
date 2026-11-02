import { useCallback, useRef, useState } from 'react';
import type { PreflightIssue } from '../../../core/preflight';

export interface PreflightConfirmApi {
  issues: PreflightIssue[] | null;
  confirm: (issues: PreflightIssue[]) => Promise<boolean>;
  resolve: (proceed: boolean) => void;
}

// 导出闸门：有预检问题时弹框等用户决定；无问题直接放行（不给正常路径加步骤）。
export function usePreflightConfirm(): PreflightConfirmApi {
  const pendingRef = useRef<((proceed: boolean) => void) | null>(null);
  const [issues, setIssues] = useState<PreflightIssue[] | null>(null);

  const confirm = useCallback((next: PreflightIssue[]) => {
    if (next.length === 0) return Promise.resolve(true);
    return new Promise<boolean>((resolve) => {
      pendingRef.current = resolve;
      setIssues(next);
    });
  }, []);

  const resolve = useCallback((proceed: boolean) => {
    const pending = pendingRef.current;
    pendingRef.current = null;
    setIssues(null);
    pending?.(proceed);
  }, []);

  return { issues, confirm, resolve };
}
