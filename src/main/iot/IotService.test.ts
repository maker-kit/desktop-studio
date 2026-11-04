import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { CloudFiles, IotClient, IotConnectOptions, IotEvent } from './IotClient';
import { FakeCloudFiles } from './fakeCloud';
import { IotService } from './IotService';
import { IotSettingsStore } from './settings';
import type { PushEvent } from './types';

const secrets = { encrypt: (p: string) => `enc:${p}`, decrypt: (c: string) => (c.startsWith('enc:') ? c.slice(4) : c) };
const dirs: string[] = [];

class StubClient implements IotClient {
  readonly listeners = new Set<(e: IotEvent) => void>();
  readonly sends: Array<{ method: string; params: unknown }> = [];
  connectCalls = 0;
  respond = true;

  async connect(_options: IotConnectOptions): Promise<void> {
    this.connectCalls += 1;
  }

  async disconnect(): Promise<void> {}

  async send(method: string, params: unknown): Promise<{ requestId: number }> {
    this.sends.push({ method, params });
    const requestId = this.sends.length;
    if (this.respond) {
      setTimeout(() => this.emit({ type: 'response', requestId, ok: true, result: { accepted: method.split('.').pop() } }), 0);
    }
    return { requestId };
  }

  onEvent(listener: (e: IotEvent) => void): () => void {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  emit(event: IotEvent): void {
    for (const listener of this.listeners) listener(event);
  }

  drop(reason?: string): void {
    this.emit({ type: 'connection', state: 'disconnected', error: reason ?? 'reset' });
  }
}

function makeService(client = new StubClient(), cloud: CloudFiles = new FakeCloudFiles()) {
  const dir = mkdtempSync(join(tmpdir(), 'iot-service-'));
  dirs.push(dir);
  const store = new IotSettingsStore(join(dir, 'iot.json'), secrets);
  const events: PushEvent[] = [];
  const service = new IotService(client, cloud, store, (event) => events.push(event), true);
  return { service, client, events };
}

beforeEach(() => vi.useFakeTimers());
afterEach(() => {
  vi.useRealTimers();
  for (const dir of dirs.splice(0)) rmSync(dir, { recursive: true, force: true });
});

describe('IotService', () => {
  it('connects and reports connected', async () => {
    const { service } = makeService();
    await service.init();
    expect(service.getState().state).toBe('connected');
  });

  it('maps the jog action to the panel method and pushes a result', async () => {
    const { service, client, events } = makeService();
    await service.init();
    const promise = service.run('jog');
    await vi.advanceTimersByTimeAsync(1);
    await promise;
    expect(client.sends[0].method).toBe('device.jog.start');
    expect(client.sends[0].params).toEqual({ axis: 'x', direction: '+', feedrate: 1200.0 });
    const result = events.find((event) => event.type === 'action-result');
    expect(result).toMatchObject({ action: 'jog', ok: true });
  });

  it('reconnects after a transport drop with a 1s backoff', async () => {
    const { service, client } = makeService();
    await service.init();
    expect(client.connectCalls).toBe(1);
    client.drop('reset by peer');
    expect(service.getState().state).toBe('disconnected');
    await vi.advanceTimersByTimeAsync(1000);
    expect(client.connectCalls).toBe(2);
    expect(service.getState().state).toBe('connected');
  });

  it('does not reconnect after a manual disconnect', async () => {
    const { service, client } = makeService();
    await service.init();
    await service.disconnect();
    await vi.advanceTimersByTimeAsync(6000);
    expect(client.connectCalls).toBe(1);
  });

  it('marks a timed-out request as failed', async () => {
    const client = new StubClient();
    client.respond = false;
    const { service, events } = makeService(client);
    await service.init();
    const promise = service.run('status');
    await vi.advanceTimersByTimeAsync(5000);
    await promise;
    const result = events.find((event) => event.type === 'action-result');
    expect(result).toMatchObject({ action: 'status', ok: false });
  });
});
