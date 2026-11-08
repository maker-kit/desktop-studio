import { describe, expect, it } from 'vitest';
import { NativeIotClient, type NativeBridge } from './nativeIotClient';

describe('NativeIotClient command ordering', () => {
  it('sends a rapid jog stop only after the start command entered the native worker', async () => {
    const calls: string[] = [];
    let releaseStart!: (requestId: number) => void;
    const startEntered = new Promise<number>((resolve) => {
      releaseStart = resolve;
    });
    const bridge: NativeBridge = {
      subscribe: () => {},
      connect: async () => {},
      disconnect: async () => {},
      send: async (method) => {
        calls.push(method);
        if (method === 'device.jog.start') return startEntered;
        return 2;
      },
    };
    const client = new NativeIotClient(bridge);

    const start = client.send('device.jog.start', { axis: 'x', direction: '+', feedrate: 1200 });
    const stop = client.send('device.jog.stop', { axis: 'x' });
    await Promise.resolve();
    await Promise.resolve();
    expect(calls).toEqual(['device.jog.start']);

    releaseStart(1);
    await expect(start).resolves.toEqual({ requestId: 1 });
    await expect(stop).resolves.toEqual({ requestId: 2 });
    expect(calls).toEqual(['device.jog.start', 'device.jog.stop']);
  });
});
