// IotService 与 renderer 共享的推送事件/状态类型。

export type IotState = 'disconnected' | 'connecting' | 'connected' | 'unconfigured';

export type DeviceJobPhase =
  | 'empty'
  | 'downloading'
  | 'downloaded'
  | 'loading'
  | 'loaded'
  | 'running'
  | 'finished'
  | 'failed'
  | 'cancelled';

export interface DeviceProgress {
  mode: 'determinate' | 'indeterminate';
  percent?: number;
  bytes_received?: number;
  bytes_total?: number;
  segment?: number;
  eta_seconds?: number;
}

export interface DeviceJobState {
  runtime_id: string;
  device_seq: number;
  job_id: string | null;
  phase: DeviceJobPhase;
  progress: DeviceProgress;
  reason: string | null;
  simulated: true;
  time_scale: number;
}

export interface DevicePosition {
  runtime_id: string;
  device_seq: number;
  x: number;
  y: number;
  z: number;
  simulated: true;
}

export type PushEvent =
  | { type: 'state'; state: IotState; error?: string; deviceId?: string }
  | { type: 'action-result'; action: string; ok: boolean; summary: string; ms: number }
  | { type: 'job-progress'; step: string; ok: boolean; ms: number; message?: string }
  | { type: 'job-done'; ok: boolean; ms: number; message?: string }
  | { type: 'device-job-state'; job: DeviceJobState }
  | { type: 'device-position'; position: DevicePosition };

export interface IotStateSnapshot {
  state: IotState;
  error?: string;
  deviceId?: string;
  job?: DeviceJobState;
  position?: DevicePosition;
}
