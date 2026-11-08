import { useEffect, useRef, type MouseEvent, type RefObject } from 'react';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { getResolvedTheme, onThemeChange } from '../../../shell/theme';

interface CanvasStageProps {
  renderer: PixiRenderer;
  hostRef: RefObject<HTMLDivElement | null>;
  onReady: () => void;
  onContextMenu?: (event: MouseEvent) => void;
}

export function CanvasStage({ renderer, hostRef, onReady, onContextMenu }: CanvasStageProps) {
  const initedRef = useRef(false);
  const readyRef = useRef(onReady);
  readyRef.current = onReady;

  useEffect(() => {
    const host = hostRef.current;
    if (!host) return;
    const off = onThemeChange((theme) => renderer.setTheme(theme));
    if (!initedRef.current) {
      initedRef.current = true;
      renderer.setTheme(getResolvedTheme());
      void renderer.init(host)
        .then(() => readyRef.current())
        .catch((error) => console.error(error));
    }
    return () => {
      off();
    };
  }, [hostRef, renderer]);

  return <div id="viewport" className="viewport" data-testid="viewport" ref={hostRef} onContextMenu={onContextMenu} />;
}
