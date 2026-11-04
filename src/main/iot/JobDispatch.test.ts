import { describe, expect, it } from 'vitest';
import type { CloudFiles } from './IotClient';
import { JobDispatch } from './JobDispatch';
import type { PushEvent } from './types';

function makeCloud(url = 'file:///job.nc'): CloudFiles {
  return { upload: async () => ({ url, objectKey: 'k' }) };
}

describe('JobDispatch', () => {
  it('runs upload → download → load → start in order', async () => {
    const calls: string[] = [];
    const request = async (method: string) => {
      calls.push(method);
      return { ok: true, result: { accepted: method } };
    };
    const events: PushEvent[] = [];
    await new JobDispatch(request, makeCloud(), (event) => events.push(event)).run(new Uint8Array([1]));
    expect(calls).toEqual(['device.job.download', 'device.job.load', 'device.job.start']);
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
      return { ok: true, result: {} };
    };
    await new JobDispatch(request, makeCloud('http://s3/job.nc'), () => {}).run(new Uint8Array([1]));
    expect(params[0]).toEqual({ file_url: 'http://s3/job.nc' });
  });

  it('stops at the first failing device step and keeps prior progress', async () => {
    const calls: string[] = [];
    const request = async (method: string) => {
      calls.push(method);
      return method === 'device.job.load' ? { ok: false, result: { message: 'load requires a downloaded job file reference' } } : { ok: true, result: {} };
    };
    const events: PushEvent[] = [];
    await new JobDispatch(request, makeCloud(), (event) => events.push(event)).run(new Uint8Array([1]));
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
    await new JobDispatch(request, cloud, (event) => events.push(event)).run(new Uint8Array([1]));
    expect(calls).toBe(0);
    expect(events.at(-1)).toMatchObject({ type: 'job-done', ok: false });
  });
});
