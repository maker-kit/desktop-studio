// 动作表：与 8787 面板 model.rs 的 method/params 对齐（D 层契约），timeout 在 TS 层。

export interface ActionSpec {
  method: string;
  params: Record<string, unknown>;
  timeoutMs: number;
}

export const CONTROL_ACTIONS = {
  jog: {
    method: 'device.jog.start',
    params: { axis: 'x', direction: '+', feedrate: 1200.0 },
    timeoutMs: 5_000,
  },
  stop: {
    method: 'device.jog.stop',
    params: { axis: 'x' },
    timeoutMs: 5_000,
  },
  status: {
    method: 'device.device.get_status',
    params: {},
    timeoutMs: 5_000,
  },
} satisfies Record<string, ActionSpec>;

export const JOB_STEPS = {
  download: { method: 'device.job.download', timeoutMs: 60_000 },
  load: { method: 'device.job.load', timeoutMs: 15_000 },
  start: { method: 'device.job.start', timeoutMs: 15_000 },
} satisfies Record<string, { method: string; timeoutMs: number }>;

export type ControlAction = keyof typeof CONTROL_ACTIONS;
