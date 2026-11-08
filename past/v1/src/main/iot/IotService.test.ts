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
    const promise = service.run({ type: 'jog-start', axis: 'y', direction: '-', feedrate: 900 });
    await vi.advanceTimersByTimeAsync(1);
    await promise;
    expect(client.sends[1].method).toBe('device.jog.start');
    expect(client.sends[1].params).toEqual({ axis: 'y', direction: '-', feedrate: 900 });
    const result = events.find((event) => event.type === 'action-result');
    expect(result).toMatchObject({ action: 'jog-start', ok: true });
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

  it('queues jog stop without waiting for the start response', async () => {
    const client = new StubClient();
    client.respond = false;
    const { service } = makeService(client);
    await service.init();

    const start = service.run({ type: 'jog-start', axis: 'x', direction: '+', feedrate: 1200 });
    const stop = service.run({ type: 'jog-stop', axis: 'x' });
    await Promise.resolve();
    expect(client.sends.slice(1)).toEqual([
      { method: 'device.jog.start', params: { axis: 'x', direction: '+', feedrate: 1200 } },
      { method: 'device.jog.stop', params: { axis: 'x' } },
    ]);

    client.emit({ type: 'response', requestId: 2, ok: true, result: { accepted: 'start' } });
    client.emit({ type: 'response', requestId: 3, ok: true, result: { accepted: 'stop' } });
    await Promise.all([start, stop]);
  });

  it('correlates a response that arrives before send resolves with its request', async () => {
    const { service, client, events } = makeService();
    await service.init();
    await vi.advanceTimersByTimeAsync(1);
    let resolveSend!: () => void;
    client.send = (method: string, params: unknown) => {
      client.sends.push({ method, params });
      const requestId = client.sends.length;
      client.emit({ type: 'response', requestId, ok: true, result: { accepted: 'get_status' } });
      return new Promise((resolve) => { resolveSend = () => resolve({ requestId }); });
    };

    const action = service.run({ type: 'status' });
    resolveSend();
    await action;
    expect(events.at(-1)).toMatchObject({ type: 'action-result', action: 'status', ok: true });
  });

  it('invalidates an early response when the transport drops before send resolves', async () => {
    const { service, client, events } = makeService();
    await service.init();
    await vi.advanceTimersByTimeAsync(1);
    let resolveSend!: () => void;
    client.send = (method: string, params: unknown) => {
      client.sends.push({ method, params });
      const requestId = client.sends.length;
      client.emit({ type: 'response', requestId, ok: true, result: { accepted: 'get_status' } });
      return new Promise((resolve) => { resolveSend = () => resolve({ requestId }); });
    };

    const action = service.run({ type: 'status' });
    client.drop('transport lost during send');
    resolveSend();
    await action;
    expect(events.at(-1)).toMatchObject({
      type: 'action-result',
      action: 'status',
      ok: false,
      summary: 'transport lost during send',
    });
  });

  it('applies early job and position events with independent sequence watermarks', async () => {
    const { service, client, events } = makeService();
    await service.init();
    const common = { runtime_id: 'runtime-1', device_seq: 7, simulated: true } as const;
    client.emit({
      type: 'event',
      method: 'device.job.state',
      params: {
        ...common,
        job_id: 'job-1',
        phase: 'running',
        progress: { mode: 'determinate', percent: 40 },
        reason: null,
        time_scale: 10,
      },
    });
    client.emit({
      type: 'event',
      method: 'device.jog.position',
      params: { ...common, x: 1, y: 2, z: 3 },
    });
    expect(service.getState()).toMatchObject({
      job: { job_id: 'job-1', device_seq: 7 },
      position: { x: 1, y: 2, z: 3, device_seq: 7 },
    });
    expect(events.filter((event) => event.type === 'device-job-state')).toHaveLength(1);
    expect(events.filter((event) => event.type === 'device-position')).toHaveLength(1);
  });

  it('fails an in-flight job state wait when the transport disconnects', async () => {
    const client = new StubClient();
    client.respond = false;
    const { service, events } = makeService(client);
    await service.init();
    const dispatch = service.dispatchJob(new Uint8Array([1]));
    await vi.advanceTimersByTimeAsync(10);
    const downloadRequestId = client.sends.findIndex((call) => call.method === 'device.job.download') + 1;
    client.emit({ type: 'response', requestId: downloadRequestId, ok: true, result: { accepted: 'download', job_id: 'job-1' } });
    await Promise.resolve();
    client.drop('transport lost');
    await dispatch;
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false, message: 'transport lost' });
  });

  it('fails an old job waiter when the device runtime changes', async () => {
    const client = new StubClient();
    client.respond = false;
    const { service, events } = makeService(client);
    await service.init();
    const dispatch = service.dispatchJob(new Uint8Array([1]));
    await vi.advanceTimersByTimeAsync(10);
    const downloadRequestId = client.sends.findIndex((call) => call.method === 'device.job.download') + 1;
    client.emit({
      type: 'event',
      method: 'device.job.state',
      params: {
        runtime_id: 'runtime-old',
        device_seq: 1,
        job_id: 'job-1',
        phase: 'downloading',
        progress: { mode: 'determinate', percent: 10 },
        reason: null,
        simulated: true,
        time_scale: 10,
      },
    });
    client.emit({ type: 'response', requestId: downloadRequestId, ok: true, result: { accepted: 'download', job_id: 'job-1' } });
    await vi.advanceTimersByTimeAsync(0);
    client.emit({
      type: 'event',
      method: 'device.jog.position',
      params: { runtime_id: 'runtime-new', device_seq: 1, x: 0, y: 0, z: 0, simulated: true },
    });
    await dispatch;
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false, message: '设备运行时已重启' });
  });

  it('cleans pending job state waits when the service is disposed', async () => {
    const client = new StubClient();
    client.respond = false;
    const { service, events } = makeService(client);
    await service.init();
    const dispatch = service.dispatchJob(new Uint8Array([1]));
    await vi.advanceTimersByTimeAsync(10);
    const downloadRequestId = client.sends.findIndex((call) => call.method === 'device.job.download') + 1;
    client.emit({ type: 'response', requestId: downloadRequestId, ok: true, result: { accepted: 'download', job_id: 'job-1' } });
    await Promise.resolve();
    service.dispose();
    await dispatch;
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false, message: '服务已关闭' });
  });

  it('rejects a concurrent dispatch while the cloud upload is still pending', async () => {
    let rejectUpload!: (error: Error) => void;
    let uploads = 0;
    const cloud: CloudFiles = {
      upload: () => {
        uploads += 1;
        return new Promise((_resolve, reject) => { rejectUpload = reject; });
      },
    };
    const { service } = makeService(new StubClient(), cloud);
    await service.init();

    const first = service.dispatchJob(new Uint8Array([1]));
    await expect(service.dispatchJob(new Uint8Array([2]))).rejects.toThrow('已有作业正在下发');
    expect(uploads).toBe(1);

    rejectUpload(new Error('stop first upload'));
    await first;
    const third = service.dispatchJob(new Uint8Array([3]));
    expect(uploads).toBe(2);
    rejectUpload(new Error('stop third upload'));
    await third;
  });

  it('clears the previous device state when settings select another device', async () => {
    const { service, client } = makeService();
    await service.init();
    client.emit({
      type: 'event',
      method: 'device.jog.position',
      params: { runtime_id: 'runtime-a', device_seq: 1, x: 1, y: 2, z: 3, simulated: true },
    });
    expect(service.getState().position).toBeDefined();
    await service.applySettings({ deviceId: 'B' });
    expect(service.getState()).toMatchObject({ deviceId: 'B', position: undefined, job: undefined });
  });

  it('marks a timed-out request as failed', async () => {
    const client = new StubClient();
    client.respond = false;
    const { service, events } = makeService(client);
    await service.init();
    const promise = service.run({ type: 'status' });
    await vi.advanceTimersByTimeAsync(5000);
    await promise;
    const result = events.find((event) => event.type === 'action-result');
    expect(result).toMatchObject({ action: 'status', ok: false });
  });
});
