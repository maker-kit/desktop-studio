import type { CloudFiles, IotClient, IotEvent } from './IotClient';
import { controlCommandSpec, type ControlCommand } from './actions';
import { DeviceStateTracker } from './DeviceStateTracker';
import type { IotSettingsPatch, IotSettingsPublic, IotSettingsStore } from './settings';
import type { DeviceJobPhase, DeviceJobState, IotState, IotStateSnapshot, PushEvent } from './types';
import { JobDispatch } from './JobDispatch';
import { messageOf, summarize } from './result';

const BACKOFF_MS = [1000, 2000, 4000, 5000];

interface PendingEntry {
  resolve: (outcome: { ok: boolean; result: unknown }) => void;
  reject: (error: Error) => void;
  timer: ReturnType<typeof setTimeout>;
}

interface JobWaiter {
  jobId: string;
  phases: Set<DeviceJobPhase>;
  resolve: (state: DeviceJobState) => void;
  reject: (error: Error) => void;
  timer?: ReturnType<typeof setTimeout>;
}

type EarlyOutcome =
  | { type: 'response'; outcome: { ok: boolean; result: unknown } }
  | { type: 'failed'; error: Error };

const TERMINAL_JOB_PHASES = new Set<DeviceJobPhase>(['finished', 'failed', 'cancelled']);
const MAX_EARLY_OUTCOMES = 64;

// 连接状态机 + 动作表 + 请求关联 + 退避重连。业务只依赖 IotClient 接口，不碰插件。
export class IotService {
  private state: IotState = 'disconnected';
  private error?: string;
  private retryTimer: ReturnType<typeof setTimeout> | null = null;
  private retryStep = 0;
  private manualStop = false;
  private disposed = false;
  private readonly pending = new Map<number, PendingEntry>();
  private readonly earlyOutcomes = new Map<number, EarlyOutcome>();
  private sendsInFlight = 0;
  private requestEpoch = 0;
  private requestAbortReason = '连接已断开';
  private readonly jobWaiters = new Set<JobWaiter>();
  private readonly deviceState = new DeviceStateTracker();
  private readonly unsubscribe: () => void;
  private readonly jobDispatch: JobDispatch;
  private jobDispatchInFlight: Promise<void> | null = null;

  constructor(
    private readonly client: IotClient,
    cloud: CloudFiles,
    private readonly store: IotSettingsStore,
    private readonly push: (event: PushEvent) => void,
    private readonly connectWithoutPassword = false,
  ) {
    this.unsubscribe = client.onEvent((event) => this.handleEvent(event));
    this.jobDispatch = new JobDispatch(
      (method, params, timeoutMs) => this.request(method, params, timeoutMs),
      (jobId, phases, timeoutMs) => this.waitForJobState(jobId, phases, timeoutMs),
      cloud,
      push,
    );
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
    return {
      state: this.state,
      error: this.error,
      deviceId: this.store.current().deviceId,
      job: this.deviceState.job(),
      position: this.deviceState.position(),
    };
  }

  settings(): IotSettingsPublic {
    return this.store.publicInfo();
  }

  async applySettings(patch: IotSettingsPatch): Promise<IotSettingsPublic> {
    const previousDeviceId = this.store.current().deviceId;
    await this.store.update(patch);
    if (this.store.current().deviceId !== previousDeviceId) this.deviceState.reset();
    await this.reconnect();
    return this.store.publicInfo();
  }

  async run(command: ControlCommand): Promise<void> {
    const spec = controlCommandSpec(command);
    const started = Date.now();
    try {
      const outcome = await this.request(spec.method, spec.params, spec.timeoutMs);
      this.push({ type: 'action-result', action: command.type, ok: outcome.ok, summary: summarize(outcome.result), ms: Date.now() - started });
    } catch (error) {
      this.push({ type: 'action-result', action: command.type, ok: false, summary: messageOf(error), ms: Date.now() - started });
    }
  }

  dispatchJob(bytes: Uint8Array): Promise<void> {
    if (this.jobDispatchInFlight) return Promise.reject(new Error('已有作业正在下发'));
    const run = this.jobDispatch.run(bytes);
    this.jobDispatchInFlight = run;
    return run.finally(() => {
      if (this.jobDispatchInFlight === run) this.jobDispatchInFlight = null;
    });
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
      void this.refreshDeviceState();
    } catch (error) {
      this.setState('disconnected', messageOf(error));
      this.scheduleRetry();
    }
  }

  async disconnect(): Promise<void> {
    this.manualStop = true;
    this.clearRetry();
    this.failPending('连接已断开');
    this.failJobWaiters('连接已断开');
    try {
      await this.client.disconnect();
    } catch {
      // 断开失败不阻塞状态切换
    }
    this.setState('disconnected');
  }

  dispose(): void {
    this.disposed = true;
    this.manualStop = true;
    this.clearRetry();
    this.failPending('服务已关闭');
    this.failJobWaiters('服务已关闭');
    this.unsubscribe();
    void this.client.disconnect().catch(() => {});
  }

  /** E2E 断线注入：触发 FakeIotClient 的传输断开。 */
  debugDrop(reason?: string): void {
    const client = this.client as IotClient & { drop?: (reason?: string) => void };
    client.drop?.(reason);
  }

  private request(method: string, params: unknown, timeoutMs: number): Promise<{ ok: boolean; result: unknown }> {
    if (this.disposed) return Promise.reject(new Error('服务已关闭'));
    if (this.state !== 'connected') return Promise.reject(new Error('设备未连接'));
    const epoch = this.requestEpoch;
    this.sendsInFlight += 1;
    return this.client.send(method, params).then(
      ({ requestId }) => {
        const early = this.earlyOutcomes.get(requestId);
        this.earlyOutcomes.delete(requestId);
        this.finishSend();
        if (epoch !== this.requestEpoch) return Promise.reject(new Error(this.requestAbortReason));
        if (early?.type === 'response') return Promise.resolve(early.outcome);
        if (early?.type === 'failed') return Promise.reject(early.error);
        return new Promise<{ ok: boolean; result: unknown }>((resolve, reject) => {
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
        });
      },
      (error) => {
        this.finishSend();
        throw error;
      },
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
          this.failJobWaiters(event.error ?? '连接断开');
          this.setState('disconnected', event.error);
          this.scheduleRetry();
        }
        break;
      case 'response': {
        const entry = this.pending.get(event.requestId);
        if (entry) entry.resolve({ ok: event.ok, result: event.result });
        else if (this.sendsInFlight > 0) {
          this.cacheEarlyOutcome(event.requestId, { type: 'response', outcome: { ok: event.ok, result: event.result } });
        }
        break;
      }
      case 'failed': {
        const entry = this.pending.get(event.requestId);
        if (entry) entry.reject(new Error(event.reason));
        else if (this.sendsInFlight > 0) {
          this.cacheEarlyOutcome(event.requestId, { type: 'failed', error: new Error(event.reason) });
        }
        break;
      }
      case 'event':
        this.applyDeviceEvent(event.method, event.params);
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
    this.requestAbortReason = reason;
    this.requestEpoch += 1;
    this.earlyOutcomes.clear();
    const error = new Error(reason);
    for (const entry of this.pending.values()) entry.reject(error);
    this.pending.clear();
  }

  private refreshDeviceState(): Promise<void> {
    return this.request('device.device.get_status', {}, 5_000).then(() => undefined, () => undefined);
  }

  private applyDeviceEvent(method: string, params: unknown): void {
    const change = this.deviceState.apply(method, params);
    if (!change) return;
    if (change.runtimeChanged) this.failJobWaiters('设备运行时已重启');
    if (change.type === 'position') {
      this.push({ type: 'device-position', position: change.value });
      return;
    }
    this.push({ type: 'device-job-state', job: change.value });
    for (const waiter of [...this.jobWaiters]) {
      if (this.matchesJobWaiter(waiter, change.value)) this.resolveJobWaiter(waiter, change.value);
    }
  }

  private waitForJobState(jobId: string, phases: DeviceJobPhase[], timeoutMs?: number): Promise<DeviceJobState> {
    // A response and a transport drop can cross in the same microtask turn. Do
    // not register a waiter after the disconnect cleanup has already run.
    if (this.disposed) return Promise.reject(new Error('服务已关闭'));
    if (this.state !== 'connected') return Promise.reject(new Error(this.error || '连接已断开'));
    const current = this.deviceState.job();
    const phaseSet = new Set(phases);
    if (current?.job_id === jobId && (phaseSet.has(current.phase) || TERMINAL_JOB_PHASES.has(current.phase))) {
      return Promise.resolve(current);
    }
    return new Promise<DeviceJobState>((resolve, reject) => {
      const waiter: JobWaiter = { jobId, phases: phaseSet, resolve, reject };
      if (timeoutMs !== undefined) {
        waiter.timer = setTimeout(() => {
          this.jobWaiters.delete(waiter);
          reject(new Error(`等待设备作业状态超时（${timeoutMs} ms）`));
        }, timeoutMs);
      }
      this.jobWaiters.add(waiter);
    });
  }

  private matchesJobWaiter(waiter: JobWaiter, state: DeviceJobState): boolean {
    return state.job_id === waiter.jobId && (waiter.phases.has(state.phase) || TERMINAL_JOB_PHASES.has(state.phase));
  }

  private resolveJobWaiter(waiter: JobWaiter, state: DeviceJobState): void {
    if (waiter.timer) clearTimeout(waiter.timer);
    this.jobWaiters.delete(waiter);
    waiter.resolve(state);
  }

  private failJobWaiters(reason: string): void {
    const error = new Error(reason);
    for (const waiter of this.jobWaiters) {
      if (waiter.timer) clearTimeout(waiter.timer);
      waiter.reject(error);
    }
    this.jobWaiters.clear();
  }

  private cacheEarlyOutcome(requestId: number, outcome: EarlyOutcome): void {
    if (!this.earlyOutcomes.has(requestId) && this.earlyOutcomes.size >= MAX_EARLY_OUTCOMES) {
      const oldest = this.earlyOutcomes.keys().next().value as number | undefined;
      if (oldest !== undefined) this.earlyOutcomes.delete(oldest);
    }
    this.earlyOutcomes.set(requestId, outcome);
  }

  private finishSend(): void {
    this.sendsInFlight = Math.max(0, this.sendsInFlight - 1);
    if (this.sendsInFlight === 0) this.earlyOutcomes.clear();
  }

  private setState(state: IotState, error?: string): void {
    this.state = state;
    this.error = error;
    this.push({ type: 'state', state, error, deviceId: this.store.current().deviceId });
  }
}
