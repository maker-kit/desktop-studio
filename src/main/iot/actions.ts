// 控制命令：renderer 只传受限数据，main 校验后映射为协议 method/params。

export interface ActionSpec {
  method: string;
  params: Record<string, unknown>;
  timeoutMs: number;
}

export type JogAxis = 'x' | 'y' | 'z';
export type JogDirection = '+' | '-';

export type ControlCommand =
  | { type: 'jog-start'; axis: JogAxis; direction: JogDirection; feedrate: number }
  | { type: 'jog-stop'; axis: JogAxis }
  | { type: 'status' };

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

function hasOnlyKeys(value: Record<string, unknown>, keys: string[]): boolean {
  const allowed = new Set(keys);
  return Object.keys(value).every((key) => allowed.has(key));
}

function isAxis(value: unknown): value is JogAxis {
  return value === 'x' || value === 'y' || value === 'z';
}

export function parseControlCommand(value: unknown): ControlCommand {
  if (!isRecord(value) || typeof value.type !== 'string') throw new Error('invalid iot command');

  if (value.type === 'status' && hasOnlyKeys(value, ['type'])) return { type: 'status' };
  if (value.type === 'jog-stop' && hasOnlyKeys(value, ['type', 'axis']) && isAxis(value.axis)) {
    return { type: 'jog-stop', axis: value.axis };
  }
  if (
    value.type === 'jog-start'
    && hasOnlyKeys(value, ['type', 'axis', 'direction', 'feedrate'])
    && isAxis(value.axis)
    && (value.direction === '+' || value.direction === '-')
    && typeof value.feedrate === 'number'
    && Number.isFinite(value.feedrate)
    && value.feedrate > 0
  ) {
    return { type: 'jog-start', axis: value.axis, direction: value.direction, feedrate: value.feedrate };
  }
  throw new Error('invalid iot command');
}

export function controlCommandSpec(command: ControlCommand): ActionSpec {
  switch (command.type) {
    case 'jog-start':
      return {
        method: 'device.jog.start',
        params: { axis: command.axis, direction: command.direction, feedrate: command.feedrate },
        timeoutMs: 5_000,
      };
    case 'jog-stop':
      return { method: 'device.jog.stop', params: { axis: command.axis }, timeoutMs: 5_000 };
    case 'status':
      return { method: 'device.device.get_status', params: {}, timeoutMs: 5_000 };
  }
}

export const JOB_STEPS = {
  download: { method: 'device.job.download', timeoutMs: 60_000 },
  load: { method: 'device.job.load', timeoutMs: 15_000 },
  start: { method: 'device.job.start', timeoutMs: 15_000 },
} satisfies Record<string, { method: string; timeoutMs: number }>;
