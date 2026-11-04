// IotService 与 renderer 共享的推送事件/状态类型。

export type IotState = 'disconnected' | 'connecting' | 'connected' | 'unconfigured';

export type PushEvent =
  | { type: 'state'; state: IotState; error?: string; deviceId?: string }
  | { type: 'action-result'; action: string; ok: boolean; summary: string; ms: number }
  | { type: 'job-progress'; step: string; ok: boolean; ms: number; message?: string }
  | { type: 'job-done'; ok: boolean; ms: number; message?: string };

export interface IotStateSnapshot {
  state: IotState;
  error?: string;
  deviceId?: string;
}
