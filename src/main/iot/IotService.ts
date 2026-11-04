import type { CloudFiles, IotClient, IotEvent } from './IotClient';
import { CONTROL_ACTIONS, type ControlAction } from './actions';
import type { IotSettingsPatch, IotSettingsPublic, IotSettingsStore } from './settings';
import type { IotState, IotStateSnapshot, PushEvent } from './types';
import { JobDispatch } from './JobDispatch';
import { messageOf, summarize } from './result';

const BACKOFF_MS = [1000, 2000, 4000, 5000];

interface PendingEntry {
  resolve: (outcome: { ok: boolean; result: unknown }) => void;
  reject: (error: Error) => void;
  timer: ReturnType<typeof setTimeout>;
}

// 连接状态机 + 动作表 + 请求关联 + 退避重连。业务只依赖 IotClient 接口，不碰插件。
export class IotService {
  private state: IotState = 'disconnected';
  private error?: string;
  private retryTimer: ReturnType<typeof setTimeout> | null = null;
  private retryStep = 0;
  private manualStop = false;
  private readonly pending = new Map<number, PendingEntry>();
  private readonly unsubscribe: () => void;
  private readonly jobDispatch: JobDispatch;

  constructor(
    private readonly client: IotClient,
    cloud: CloudFiles,
    private readonly store: IotSettingsStore,
    private readonly push: (event: PushEvent) => void,
    private readonly connectWithoutPassword = false,
  ) {
    this.unsubscribe = client.onEvent((event) => this.handleEvent(event));
    this.jobDispatch = new JobDispatch((method, params, timeoutMs) => this.request(method, params, timeoutMs), cloud, push);
  }

  async init(): Promise<void> {
    await this.store.load();
    if (this.store.hasPassword() || this.connectWithoutPassword) {
      this.setState('disconnected');
      await this.connect();
    } else {
      this.setState('unconfigured');
    }
  }

  getState(): IotStateSnapshot {
    return { state: this.state, error: this.error, deviceId: this.store.current().deviceId };
  }

  settings(): IotSettingsPublic {
    return this.store.publicInfo();
  }

  async applySettings(patch: IotSettingsPatch): Promise<IotSettingsPublic> {
    await this.store.update(patch);
    await this.reconnect();
    return this.store.publicInfo();
  }

  async run(action: ControlAction): Promise<void> {
    const spec = CONTROL_ACTIONS[action];
    const started = Date.now();
    try {
      const outcome = await this.request(spec.method, spec.params, spec.timeoutMs);
      this.push({ type: 'action-result', action, ok: outcome.ok, summary: summarize(outcome.result), ms: Date.now() - started });
    } catch (error) {
      this.push({ type: 'action-result', action, ok: false, summary: messageOf(error), ms: Date.now() - started });
    }
  }

  dispatchJob(bytes: Uint8Array): Promise<void> {
    return this.jobDispatch.run(bytes);
  }

  async reconnect(): Promise<void> {
    await this.disconnect();
    await this.connect();
  }

  async connect(): Promise<void> {
    if (this.state === 'connecting') return;
    const settings = this.store.current();
    const password = this.store.password();
    if (!password && !this.connectWithoutPassword) {
      this.setState('unconfigured');
      return;
    }
    this.manualStop = false;
    this.setState('connecting');
    try {
      await this.client.connect({
        brokerUrl: settings.brokerUrl,
        appId: settings.appId,
        password: password ?? '',
        deviceId: settings.deviceId,
      });
      this.retryStep = 0;
      this.setState('connected');
    } catch (error) {
      this.setState('disconnected', messageOf(error));
      this.scheduleRetry();
    }
  }

  async disconnect(): Promise<void> {
    this.manualStop = true;
    this.clearRetry();
    this.failPending('连接已断开');
    try {
      await this.client.disconnect();
    } catch {
      // 断开失败不阻塞状态切换
    }
    this.setState('disconnected');
  }

  dispose(): void {
    this.manualStop = true;
    this.clearRetry();
    this.unsubscribe();
    void this.client.disconnect().catch(() => {});
  }

  /** E2E 断线注入：触发 FakeIotClient 的传输断开。 */
  debugDrop(reason?: string): void {
    const client = this.client as IotClient & { drop?: (reason?: string) => void };
    client.drop?.(reason);
  }

  private request(method: string, params: unknown, timeoutMs: number): Promise<{ ok: boolean; result: unknown }> {
    if (this.state !== 'connected') return Promise.reject(new Error('设备未连接'));
    return this.client.send(method, params).then(
      ({ requestId }) =>
        new Promise<{ ok: boolean; result: unknown }>((resolve, reject) => {
          const timer = setTimeout(() => {
            this.pending.delete(requestId);
            reject(new Error(`请求超时（${timeoutMs} ms）`));
          }, timeoutMs);
          this.pending.set(requestId, {
            timer,
            resolve: (outcome) => {
              clearTimeout(timer);
              this.pending.delete(requestId);
              resolve(outcome);
            },
            reject: (error) => {
              clearTimeout(timer);
              this.pending.delete(requestId);
              reject(error);
            },
          });
        }),
    );
  }

  private handleEvent(event: IotEvent): void {
    switch (event.type) {
      case 'connection':
        if (event.state === 'connected') {
          this.retryStep = 0;
          this.setState('connected');
        } else if (event.state === 'disconnected') {
          this.failPending(event.error ?? '连接断开');
          this.setState('disconnected', event.error);
          this.scheduleRetry();
        }
        break;
      case 'response': {
        const entry = this.pending.get(event.requestId);
        if (entry) entry.resolve({ ok: event.ok, result: event.result });
        break;
      }
      case 'failed': {
        const entry = this.pending.get(event.requestId);
        if (entry) entry.reject(new Error(event.reason));
        break;
      }
      case 'event':
        break;
    }
  }

  private scheduleRetry(): void {
    if (this.manualStop || this.retryTimer) return;
    const delay = BACKOFF_MS[Math.min(this.retryStep, BACKOFF_MS.length - 1)];
    this.retryStep += 1;
    this.retryTimer = setTimeout(() => {
      this.retryTimer = null;
      void this.connect();
    }, delay);
  }

  private clearRetry(): void {
    if (this.retryTimer) {
      clearTimeout(this.retryTimer);
      this.retryTimer = null;
    }
    this.retryStep = 0;
  }

  private failPending(reason: string): void {
    const error = new Error(reason);
    for (const entry of this.pending.values()) entry.reject(error);
    this.pending.clear();
  }

  private setState(state: IotState, error?: string): void {
    this.state = state;
    this.error = error;
    this.push({ type: 'state', state, error, deviceId: this.store.current().deviceId });
  }
}
