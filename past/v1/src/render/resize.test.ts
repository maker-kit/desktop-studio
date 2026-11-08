import { describe, expect, it, vi } from 'vitest';
import { hostSize, sameSize, watchHostResize } from './resize';

function fakeHost(width: number, height: number): HTMLElement {
  return { clientWidth: width, clientHeight: height } as unknown as HTMLElement;
}

function fakeObserver() {
  let callback: (() => void) | null = null;
  let observed: unknown = null;
  const instance = {
    observe: (target: unknown) => { observed = target; },
    disconnect: vi.fn(),
  };
  return {
    factory: (cb: () => void) => { callback = cb; return instance; },
    fire: () => callback?.(),
    instance,
    observedTarget: () => observed,
  };
}

describe('hostSize', () => {
  it('rounds fractional layout sizes and never returns zero', () => {
    expect(hostSize({ clientWidth: 640.4, clientHeight: 480.6 })).toEqual({ width: 640, height: 481 });
    expect(hostSize({ clientWidth: 0, clientHeight: 0 })).toEqual({ width: 1, height: 1 });
  });
});

describe('sameSize', () => {
  it('compares width and height', () => {
    expect(sameSize({ width: 10, height: 20 }, { width: 10, height: 20 })).toBe(true);
    expect(sameSize({ width: 10, height: 20 }, { width: 10, height: 21 })).toBe(false);
  });
});

describe('watchHostResize', () => {
  it('emits the initial size and re-emits when the host grows', () => {
    const host = fakeHost(800, 600);
    const observer = fakeObserver();
    const sizes: Array<{ width: number; height: number }> = [];

    const stop = watchHostResize(host, (size) => sizes.push(size), observer.factory);

    expect(sizes).toEqual([{ width: 800, height: 600 }]);
    expect(observer.observedTarget()).toBe(host);

    host.clientWidth = 1440;
    host.clientHeight = 900;
    observer.fire();

    expect(sizes).toEqual([
      { width: 800, height: 600 },
      { width: 1440, height: 900 },
    ]);

    stop();
    expect(observer.instance.disconnect).toHaveBeenCalled();
  });

  it('ignores notifications that do not change the size', () => {
    const host = fakeHost(1024, 768);
    const observer = fakeObserver();
    const onResize = vi.fn();

    watchHostResize(host, onResize, observer.factory);
    onResize.mockClear();
    observer.fire();

    expect(onResize).not.toHaveBeenCalled();
  });
});
