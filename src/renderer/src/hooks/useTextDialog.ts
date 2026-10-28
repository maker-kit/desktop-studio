import { useCallback, useRef, useState } from 'react';
import type { TextDialogInitial, TextDialogValue } from '../ui-types';

interface DialogRequest {
  initial: TextDialogInitial;
  resolve: (value: TextDialogValue | null) => void;
}

export interface TextDialogApi {
  initial: TextDialogInitial | null;
  promptText: (initial?: TextDialogInitial) => Promise<TextDialogValue | null>;
  close: (value: TextDialogValue | null) => void;
}

export function useTextDialog(): TextDialogApi {
  const requestRef = useRef<DialogRequest | null>(null);
  const [initial, setInitial] = useState<TextDialogInitial | null>(null);

  const promptText = useCallback((next?: TextDialogInitial) => {
    const request = next ?? { content: 'CAVO', size: 36, lineHeight: 1.2 };
    return new Promise<TextDialogValue | null>((resolve) => {
      requestRef.current = { initial: request, resolve };
      setInitial(request);
    });
  }, []);

  const close = useCallback((value: TextDialogValue | null) => {
    const request = requestRef.current;
    requestRef.current = null;
    setInitial(null);
    request?.resolve(value);
  }, []);

  return { initial, promptText, close };
}
