import type { IotClient, IotConnectOptions, IotEvent } from './IotClient';
import type { DeviceJobPhase, DeviceJobState, DevicePosition, DeviceProgress } from './types';

// E2E 专用：不发网络、不回真实设备，按 method 末尾动作回一条成功响应。
export class FakeIotClient implements IotClient {
  private readonly listeners = new Set<(event: IotEvent) => void>();
  private nextId = 1;
  private connected = false;
  private readonly runtimeId = 'fake-runtime-1';
  private deviceSeq = 0;
  private job: DeviceJobState = {
    runtime_id: this.runtimeId,
    device_seq: 0,
    job_id: null,
    phase: 'empty',
    progress: { mode: 'indeterminate' },
    reason: null,
    simulated: true,
    time_scale: 20,
  };
  private position: DevicePosition = {
    runtime_id: this.runtimeId,
    device_seq: 0,
    x: 0,
    y: 0,
    z: 0,
    simulated: true,
  };

  async connect(_options: IotConnectOptions): Promise<void> {
    this.connected = true;
    this.emit({ type: 'connection', state: 'connected' });
  }

  async disconnect(): Promise<void> {
    this.connected = false;
    this.emit({ type: 'connection', state: 'disconnected' });
  }

  async send(method: string, params: unknown): Promise<{ requestId: number }> {
    if (!this.connected) throw new Error('fake iot client is not connected');
    const requestId = this.nextId++;
    if (method === 'device.device.get_status') {
      this.later(() => this.respond(requestId, { accepted: 'get_status' }));
      this.later(() => {
        this.emit({ type: 'event', method: 'device.job.state', params: this.job });
        this.emit({ type: 'event', method: 'device.jog.position', params: this.position });
      }, 1);
    } else if (method === 'device.job.download') {
      const jobId = `fake-job-${requestId}`;
      // 故意让 downloading 早于 Response，覆盖 maker-desktop 的早到事件缓存。
      this.later(() => this.commitJob(jobId, 'downloading', { mode: 'determinate', percent: 30 }));
      this.later(() => this.respond(requestId, { accepted: 'download', job_id: jobId, params }), 1);
      this.later(() => this.commitJob(jobId, 'downloaded', { mode: 'determinate', percent: 100 }), 2);
    } else if (method === 'device.job.load') {
      const jobId = this.job.job_id;
      this.later(() => this.respond(requestId, { accepted: 'load' }));
      this.later(() => this.commitJob(jobId, 'loading', { mode: 'indeterminate' }), 1);
      this.later(() => this.commitJob(jobId, 'loaded', { mode: 'indeterminate' }), 2);
    } else if (method === 'device.job.start') {
      const jobId = this.job.job_id;
      this.later(() => this.respond(requestId, { accepted: 'start' }));
      this.later(() => this.commitJob(jobId, 'running', { mode: 'determinate', percent: 0 }), 1);
      this.later(() => this.commitJob(jobId, 'running', { mode: 'determinate', percent: 50, segment: 1, eta_seconds: 1 }), 2);
      this.later(() => this.commitJob(jobId, 'finished', { mode: 'determinate', percent: 100 }), 3);
    } else if (method === 'device.jog.start') {
      const input = params as { axis?: 'x' | 'y' | 'z'; direction?: '+' | '-' };
      this.later(() => this.respond(requestId, { accepted: 'start', ...input }));
      this.later(() => this.move(input.axis, input.direction), 1);
    } else if (method === 'device.jog.stop') {
      this.later(() => this.respond(requestId, { accepted: 'stop', ...(params as object) }));
      this.later(() => this.commitPosition(), 1);
    } else {
      const action = method.split('.').at(-1) ?? method;
      this.later(() => this.respond(requestId, { accepted: action, params }));
    }
    return { requestId };
  }

  onEvent(listener: (event: IotEvent) => void): () => void {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  /** E2E 断线注入：模拟传输断开，服务层应进入退避重连。 */
  drop(reason = 'connection reset by peer'): void {
    this.connected = false;
    this.emit({ type: 'connection', state: 'disconnected', error: reason });
  }

  private emit(event: IotEvent): void {
    for (const listener of this.listeners) listener(event);
  }

  private later(callback: () => void, delay = 0): void {
    setTimeout(callback, delay);
  }

  private respond(requestId: number, result: unknown): void {
    this.emit({ type: 'response', requestId, ok: true, result });
  }

  private commitJob(jobId: string | null, phase: DeviceJobPhase, progress: DeviceProgress): void {
    this.deviceSeq += 1;
    this.job = {
      runtime_id: this.runtimeId,
      device_seq: this.deviceSeq,
      job_id: jobId,
      phase,
      progress,
      reason: null,
      simulated: true,
      time_scale: 20,
    };
    this.emit({ type: 'event', method: 'device.job.state', params: this.job });
  }

  private move(axis?: 'x' | 'y' | 'z', direction?: '+' | '-'): void {
    if (!axis || !direction) return;
    const delta = direction === '+' ? 0.1 : -0.1;
    this.position = { ...this.position, [axis]: this.position[axis] + delta };
    this.commitPosition();
  }

  private commitPosition(): void {
    this.deviceSeq += 1;
    this.position = { ...this.position, device_seq: this.deviceSeq };
    this.emit({ type: 'event', method: 'device.jog.position', params: this.position });
  }
}
