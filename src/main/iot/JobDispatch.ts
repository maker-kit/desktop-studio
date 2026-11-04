import type { CloudFiles } from './IotClient';
import { JOB_STEPS } from './actions';
import type { PushEvent } from './types';
import { messageOf, summarize } from './result';

type RequestFn = (method: string, params: unknown, timeoutMs: number) => Promise<{ ok: boolean; result: unknown }>;

// 作业下发：upload → download → load → start，逐步推送，任一步失败即停。
export class JobDispatch {
  constructor(
    private readonly request: RequestFn,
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

    const sequence: Array<{ name: keyof typeof JOB_STEPS; params: Record<string, unknown> }> = [
      { name: 'download', params: { file_url: url } },
      { name: 'load', params: {} },
      { name: 'start', params: {} },
    ];
    for (const item of sequence) {
      const spec = JOB_STEPS[item.name];
      try {
        const outcome = await this.request(spec.method, item.params, spec.timeoutMs);
        if (!outcome.ok) {
          step(item.name, false, summarize(outcome.result));
          done(false, summarize(outcome.result));
          return;
        }
        step(item.name, true);
      } catch (error) {
        step(item.name, false, messageOf(error));
        done(false, messageOf(error));
        return;
      }
    }
    done(true);
  }
}
