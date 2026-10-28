import { useCallback, useRef, useSyncExternalStore } from 'react';
import type { SceneStore } from '../../../core/store';
import type { SceneState } from '../../../core/types';

export interface SceneSnapshot {
  scene: SceneState;
  /** Monotonic counter; SceneStore mutates in place, so the scene reference alone cannot drive effects. */
  version: number;
}

export function useScene(store: SceneStore): SceneSnapshot {
  const versionRef = useRef(0);
  const subscribe = useCallback(
    (onChange: () => void) => store.subscribe(() => {
      versionRef.current += 1;
      onChange();
    }),
    [store],
  );
  const getSnapshot = useCallback(() => versionRef.current, []);
  const version = useSyncExternalStore(subscribe, getSnapshot, getSnapshot);
  return { scene: store.scene, version };
}
