import { useCallback, useEffect, useRef, useState } from 'react';
import { CavoError } from '../../../core/errors';
import { t } from '../../../shell/i18n';
import type { ToastKind, ToastMessage } from '../ui-types';

export interface ToastApi {
  toast: ToastMessage | null;
  show: (text: string, kind: ToastKind) => void;
  showError: (error: unknown) => void;
}

export function useToast(): ToastApi {
  const [toast, setToast] = useState<ToastMessage | null>(null);
  const timer = useRef<number | null>(null);

  const show = useCallback((text: string, kind: ToastKind) => {
    setToast({ text, kind });
    if (timer.current !== null) window.clearTimeout(timer.current);
    timer.current = window.setTimeout(() => setToast(null), 2600);
  }, []);

  const showError = useCallback((error: unknown) => {
    const message = error instanceof CavoError
      ? t(error.key, error.vars)
      : error instanceof Error ? error.message : String(error);
    show(message, 'error');
  }, [show]);

  useEffect(() => () => {
    if (timer.current !== null) window.clearTimeout(timer.current);
  }, []);

  return { toast, show, showError };
}
