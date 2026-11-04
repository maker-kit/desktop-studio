import type { CloudFiles } from './IotClient';
import { JOB_STEPS } from './actions';
import type { DeviceJobPhase, DeviceJobState, PushEvent } from './types';
import { messageOf, summarize } from './result';

type RequestFn = (method: string, params: unknown, timeoutMs: number) => Promise<{ ok: boolean; result: unknown }>;
type WaitForJobFn = (jobId: string, phases: DeviceJobPhase[], timeoutMs?: number) => Promise<DeviceJobState>;

function responseJobId(result: unknown): string | null {
  if (!result || typeof result !== 'object') return null;
  const value = (result as Record<string, unknown>).job_id;
  return typeof value === 'string' && value ? value : null;
}

function jobFailure(state: DeviceJobState, expected: DeviceJobPhase[]): string | null {
  if (state.phase === 'failed') return state.reason || '设备作业失败';
  if (state.phase === 'cancelled') return state.reason || '设备作业已取消';
  if (state.phase === 'finished' && !expected.includes('finished')) return '设备作业在步骤确认前已结束';
  return null;
}

// 作业下发：upload → download → load → start，逐步推送，任一步失败即停。
export class JobDispatch {
  constructor(
    private readonly request: RequestFn,
    private readonly waitForJob: WaitForJobFn,
    private readonly cloud: CloudFiles,
    private readonly push: (event: PushEvent) => void,
  ) {}

  async run(bytes: Uint8Array): Promise<void> {
    const started = Date.now();
    const step = (name: string, ok: boolean, message?: string) =>
      this.push({ type: 'job-progress', step: name, ok, ms: Date.now() - started, message });
    const done = (ok: boolean, message?: string) =>
      this.push({ type: 'job-done', ok, ms: Date.now() - started, message });

    let url: string;
    try {
      const uploaded = await this.cloud.upload(bytes, 'text/plain');
      url = uploaded.url;
      step('upload', true);
    } catch (error) {
      step('upload', false, messageOf(error));
      done(false, messageOf(error));
      return;
    }

    let jobId: string;
    try {
      const outcome = await this.request(JOB_STEPS.download.method, { file_url: url }, JOB_STEPS.download.timeoutMs);
      if (!outcome.ok) throw new Error(summarize(outcome.result));
      const acceptedJobId = responseJobId(outcome.result);
      if (!acceptedJobId) throw new Error('设备不支持作业状态确认（download Response 缺少 job_id）');
      jobId = acceptedJobId;
      const downloaded = await this.waitForJob(jobId, ['downloaded', 'loading', 'loaded', 'running'], JOB_STEPS.download.timeoutMs);
      const failure = jobFailure(downloaded, ['downloaded', 'loading', 'loaded', 'running']);
      if (failure) throw new Error(failure);
      step('download', true);
    } catch (error) {
      const message = messageOf(error);
      step('download', false, message);
      done(false, message);
      return;
    }

    try {
      const outcome = await this.request(JOB_STEPS.load.method, {}, JOB_STEPS.load.timeoutMs);
      if (!outcome.ok) throw new Error(summarize(outcome.result));
      const loaded = await this.waitForJob(jobId, ['loaded', 'running'], JOB_STEPS.load.timeoutMs);
      const failure = jobFailure(loaded, ['loaded', 'running']);
      if (failure) throw new Error(failure);
      step('load', true);
    } catch (error) {
      const message = messageOf(error);
      step('load', false, message);
      done(false, message);
      return;
    }

    try {
      const outcome = await this.request(JOB_STEPS.start.method, {}, JOB_STEPS.start.timeoutMs);
      if (!outcome.ok) throw new Error(summarize(outcome.result));
      const running = await this.waitForJob(jobId, ['running'], JOB_STEPS.start.timeoutMs);
      const failure = jobFailure(running, ['running']);
      if (failure) throw new Error(failure);
      step('start', true);

      const terminal = await this.waitForJob(jobId, ['finished']);
      const terminalFailure = jobFailure(terminal, ['finished']);
      if (terminalFailure) throw new Error(terminalFailure);
      done(true);
    } catch (error) {
      const message = messageOf(error);
      done(false, message);
    }
  }
}
