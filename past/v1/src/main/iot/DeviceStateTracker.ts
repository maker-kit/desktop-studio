import type { DeviceJobPhase, DeviceJobState, DevicePosition, DeviceProgress } from './types';

export type DeviceStateChange =
  | { type: 'job'; value: DeviceJobState; runtimeChanged: boolean }
  | { type: 'position'; value: DevicePosition; runtimeChanged: boolean };

type RuntimeDecision = 'same' | 'initial' | 'changed' | 'rejected';

const JOB_PHASES = new Set<DeviceJobPhase>([
  'empty',
  'downloading',
  'downloaded',
  'loading',
  'loaded',
  'running',
  'finished',
  'failed',
  'cancelled',
]);

function record(value: unknown): Record<string, unknown> | null {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
    ? value as Record<string, unknown>
    : null;
}

function finite(value: unknown): value is number {
  return typeof value === 'number' && Number.isFinite(value);
}

function sequence(value: unknown): value is number {
  return Number.isSafeInteger(value) && (value as number) >= 0;
}

function optionalNumber(source: Record<string, unknown>, key: string): number | undefined | null {
  const value = source[key];
  if (value === undefined) return undefined;
  return finite(value) && value >= 0 ? value : null;
}

function parseProgress(value: unknown): DeviceProgress | null {
  const source = record(value);
  if (!source || (source.mode !== 'determinate' && source.mode !== 'indeterminate')) return null;
  const percent = optionalNumber(source, 'percent');
  const bytesReceived = optionalNumber(source, 'bytes_received');
  const bytesTotal = optionalNumber(source, 'bytes_total');
  const segment = optionalNumber(source, 'segment');
  const etaSeconds = optionalNumber(source, 'eta_seconds');
  if (percent === null || bytesReceived === null || bytesTotal === null || segment === null || etaSeconds === null) return null;
  if (percent !== undefined && percent > 100) return null;
  if (source.mode === 'indeterminate' && percent !== undefined) return null;
  return {
    mode: source.mode,
    ...(percent === undefined ? {} : { percent }),
    ...(bytesReceived === undefined ? {} : { bytes_received: bytesReceived }),
    ...(bytesTotal === undefined ? {} : { bytes_total: bytesTotal }),
    ...(segment === undefined ? {} : { segment }),
    ...(etaSeconds === undefined ? {} : { eta_seconds: etaSeconds }),
  };
}

export function parseDeviceJobState(value: unknown): DeviceJobState | null {
  const source = record(value);
  if (!source || typeof source.runtime_id !== 'string' || !source.runtime_id || !sequence(source.device_seq)) return null;
  if (source.job_id !== null && typeof source.job_id !== 'string') return null;
  if (typeof source.phase !== 'string' || !JOB_PHASES.has(source.phase as DeviceJobPhase)) return null;
  const progress = parseProgress(source.progress);
  if (!progress || (source.reason !== null && typeof source.reason !== 'string')) return null;
  if (source.simulated !== true || !finite(source.time_scale) || source.time_scale <= 0) return null;
  return {
    runtime_id: source.runtime_id,
    device_seq: source.device_seq,
    job_id: source.job_id,
    phase: source.phase as DeviceJobPhase,
    progress,
    reason: source.reason,
    simulated: true,
    time_scale: source.time_scale,
  };
}

export function parseDevicePosition(value: unknown): DevicePosition | null {
  const source = record(value);
  if (!source || typeof source.runtime_id !== 'string' || !source.runtime_id || !sequence(source.device_seq)) return null;
  if (!finite(source.x) || !finite(source.y) || !finite(source.z) || source.simulated !== true) return null;
  return {
    runtime_id: source.runtime_id,
    device_seq: source.device_seq,
    x: source.x,
    y: source.y,
    z: source.z,
    simulated: true,
  };
}

// job 与 position 是两个稀疏事件流；同一 device_seq 必须能各自应用一次。
export class DeviceStateTracker {
  private runtimeId: string | null = null;
  private readonly retiredRuntimeIds = new Set<string>();
  private jobSeq = -1;
  private positionSeq = -1;
  private jobState?: DeviceJobState;
  private devicePosition?: DevicePosition;

  apply(method: string, params: unknown): DeviceStateChange | null {
    if (method === 'device.job.state') {
      const value = parseDeviceJobState(params);
      if (!value) return null;
      const runtime = this.acceptRuntime(value.runtime_id);
      if (runtime === 'rejected') return null;
      if (value.device_seq <= this.jobSeq) return null;
      this.jobSeq = value.device_seq;
      this.jobState = value;
      return { type: 'job', value, runtimeChanged: runtime === 'changed' };
    }
    if (method === 'device.jog.position') {
      const value = parseDevicePosition(params);
      if (!value) return null;
      const runtime = this.acceptRuntime(value.runtime_id);
      if (runtime === 'rejected') return null;
      if (value.device_seq <= this.positionSeq) return null;
      this.positionSeq = value.device_seq;
      this.devicePosition = value;
      return { type: 'position', value, runtimeChanged: runtime === 'changed' };
    }
    return null;
  }

  job(): DeviceJobState | undefined {
    return this.jobState;
  }

  position(): DevicePosition | undefined {
    return this.devicePosition;
  }

  reset(): void {
    this.runtimeId = null;
    this.retiredRuntimeIds.clear();
    this.jobSeq = -1;
    this.positionSeq = -1;
    this.jobState = undefined;
    this.devicePosition = undefined;
  }

  private acceptRuntime(next: string): RuntimeDecision {
    if (this.runtimeId === next) return 'same';
    if (this.retiredRuntimeIds.has(next)) return 'rejected';
    const changed = this.runtimeId !== null;
    if (this.runtimeId) this.retiredRuntimeIds.add(this.runtimeId);
    this.runtimeId = next;
    this.jobSeq = -1;
    this.positionSeq = -1;
    this.jobState = undefined;
    this.devicePosition = undefined;
    return changed ? 'changed' : 'initial';
  }
}
