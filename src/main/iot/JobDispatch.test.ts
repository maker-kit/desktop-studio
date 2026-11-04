import { describe, expect, it } from 'vitest';
import type { CloudFiles } from './IotClient';
import { JobDispatch } from './JobDispatch';
import type { DeviceJobPhase, DeviceJobState, PushEvent } from './types';

function makeCloud(url = 'file:///job.nc'): CloudFiles {
  return { upload: async () => ({ url, objectKey: 'k' }) };
}

function job(phase: DeviceJobPhase, jobId = 'job-1'): DeviceJobState {
  return {
    runtime_id: 'runtime-1',
    device_seq: 1,
    job_id: jobId,
    phase,
    progress: { mode: phase === 'loading' ? 'indeterminate' : 'determinate', ...(phase === 'loading' ? {} : { percent: 100 }) },
    reason: phase === 'failed' ? 'device failure' : null,
    simulated: true,
    time_scale: 10,
  };
}

describe('JobDispatch', () => {
  it('runs upload → download → load → start in order', async () => {
    const calls: string[] = [];
    const request = async (method: string) => {
      calls.push(method);
      return { ok: true, result: { accepted: method, ...(method === 'device.job.download' ? { job_id: 'job-1' } : {}) } };
    };
    const waits: DeviceJobPhase[][] = [];
    const waitForJob = async (_jobId: string, phases: DeviceJobPhase[]) => {
      waits.push(phases);
      if (phases.includes('downloaded')) return job('downloaded');
      if (phases.includes('loaded')) return job('loaded');
      if (phases.includes('running')) return job('running');
      return job('finished');
    };
    const events: PushEvent[] = [];
    await new JobDispatch(request, waitForJob, makeCloud(), (event) => events.push(event)).run(new Uint8Array([1]));
    expect(calls).toEqual(['device.job.download', 'device.job.load', 'device.job.start']);
    expect(waits).toHaveLength(4);
    expect(events.map((event) => event.type)).toEqual([
      'job-progress',
      'job-progress',
      'job-progress',
      'job-progress',
      'job-done',
    ]);
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: true });
  });

  it('passes the presigned url to download', async () => {
    const params: unknown[] = [];
    const request = async (_method: string, p: unknown) => {
      params.push(p);
      return { ok: true, result: { job_id: 'job-1' } };
    };
    const wait = async (_jobId: string, phases: DeviceJobPhase[]) => job(phases.includes('running') ? 'running' : phases.includes('loaded') ? 'loaded' : phases.includes('downloaded') ? 'downloaded' : 'finished');
    await new JobDispatch(request, wait, makeCloud('http://s3/job.nc'), () => {}).run(new Uint8Array([1]));
    expect(params[0]).toEqual({ file_url: 'http://s3/job.nc' });
  });

  it('stops at the first failing device step and keeps prior progress', async () => {
    const calls: string[] = [];
    const request = async (method: string) => {
      calls.push(method);
      return method === 'device.job.load'
        ? { ok: false, result: { message: 'load requires a downloaded job file reference' } }
        : { ok: true, result: { job_id: 'job-1' } };
    };
    const events: PushEvent[] = [];
    await new JobDispatch(request, async () => job('downloaded'), makeCloud(), (event) => events.push(event)).run(new Uint8Array([1]));
    expect(calls).toEqual(['device.job.download', 'device.job.load']);
    expect(events.filter((event) => event.type === 'job-progress' && event.ok)).toHaveLength(2); // upload + download
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false });
  });

  it('fails fast when the upload step fails', async () => {
    let calls = 0;
    const request = async () => {
      calls += 1;
      return { ok: true, result: {} };
    };
    const cloud: CloudFiles = { upload: async () => Promise.reject(new Error('presign denied')) };
    const events: PushEvent[] = [];
    await new JobDispatch(request, async () => job('finished'), cloud, (event) => events.push(event)).run(new Uint8Array([1]));
    expect(calls).toBe(0);
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false });
  });

  it('does not report completion for an accepted-only legacy download response', async () => {
    const events: PushEvent[] = [];
    const request = async () => ({ ok: true, result: { accepted: 'download' } });
    await new JobDispatch(request, async () => job('finished'), makeCloud(), (event) => events.push(event)).run(new Uint8Array([1]));
    expect(events.at(-2)).toMatchObject({
      type: 'job-progress',
      step: 'download',
      ok: false,
      message: expect.stringContaining('不支持作业状态确认'),
    });
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false });
  });

  it('does not send later commands when a job finishes before download is confirmed', async () => {
    const calls: string[] = [];
    const request = async (method: string) => {
      calls.push(method);
      return { ok: true, result: { job_id: 'job-1' } };
    };
    const events: PushEvent[] = [];
    await new JobDispatch(request, async () => job('finished'), makeCloud(), (event) => events.push(event)).run(new Uint8Array([1]));
    expect(calls).toEqual(['device.job.download']);
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false, message: '设备作业在步骤确认前已结束' });
  });
});
