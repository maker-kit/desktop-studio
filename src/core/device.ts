import type { LaserJob } from './types';

export interface DispatchResult {
  ok: boolean;
  message: string;
}

export interface IDeviceDispatch {
  dispatch(job: LaserJob, target: string): DispatchResult;
}

export class StubDispatch implements IDeviceDispatch {
  dispatch(_job: LaserJob, target: string): DispatchResult {
    return { ok: true, message: `Stub dispatch accepted for ${target || 'default device'}` };
  }
}
