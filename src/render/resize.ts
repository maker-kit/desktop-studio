export interface SizeLike {
  clientWidth: number;
  clientHeight: number;
}

export interface Size {
  width: number;
  height: number;
}

export interface ObserverLike {
  observe(target: unknown): void;
  disconnect(): void;
}

export type ObserverFactory = (callback: () => void) => ObserverLike;

export function hostSize(host: SizeLike): Size {
  return {
    width: Math.max(1, Math.round(host.clientWidth)),
    height: Math.max(1, Math.round(host.clientHeight)),
  };
}

export function sameSize(a: Size, b: Size): boolean {
  return a.width === b.width && a.height === b.height;
}

export function watchHostResize(
  host: HTMLElement,
  onResize: (size: Size) => void,
  createObserver: ObserverFactory | null = typeof ResizeObserver === 'undefined'
    ? null
    : (callback) => new ResizeObserver(callback),
): () => void {
  let last = hostSize(host);
  onResize(last);

  const emit = (): void => {
    const next = hostSize(host);
    if (sameSize(next, last)) return;
    last = next;
    onResize(next);
  };

  const observer = createObserver?.(emit) ?? null;
  observer?.observe(host);
  if (typeof window !== 'undefined') window.addEventListener('resize', emit);

  return () => {
    observer?.disconnect();
    if (typeof window !== 'undefined') window.removeEventListener('resize', emit);
  };
}
