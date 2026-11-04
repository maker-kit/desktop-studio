import { describe, expect, it } from 'vitest';
import { controlCommandSpec, parseControlCommand } from './actions';

describe('iot control commands', () => {
  it('accepts every supported jog axis and direction', () => {
    for (const axis of ['x', 'y', 'z'] as const) {
      for (const direction of ['+', '-'] as const) {
        const command = parseControlCommand({ type: 'jog-start', axis, direction, feedrate: 1200 });
        expect(controlCommandSpec(command)).toEqual({
          method: 'device.jog.start',
          params: { axis, direction, feedrate: 1200 },
          timeoutMs: 5000,
        });
      }
      expect(controlCommandSpec(parseControlCommand({ type: 'jog-stop', axis }))).toEqual({
        method: 'device.jog.stop',
        params: { axis },
        timeoutMs: 5000,
      });
    }
  });

  it('maps the status command without exposing a raw method', () => {
    expect(controlCommandSpec(parseControlCommand({ type: 'status' }))).toEqual({
      method: 'device.device.get_status',
      params: {},
      timeoutMs: 5000,
    });
  });

  it.each([
    'jog-start',
    { type: 'jog-start', axis: 'a', direction: '+', feedrate: 1200 },
    { type: 'jog-start', axis: 'x', direction: 'left', feedrate: 1200 },
    { type: 'jog-start', axis: 'x', direction: '+', feedrate: 0 },
    { type: 'jog-start', axis: 'x', direction: '+', feedrate: Number.NaN },
    { type: 'jog-stop', axis: 'x', method: 'device.device.estop' },
    { type: 'status', params: {} },
    { type: 'device.device.estop' },
  ])('rejects invalid or expanded renderer input: %j', (value) => {
    expect(() => parseControlCommand(value)).toThrow('invalid iot command');
  });
});
