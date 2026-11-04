import { describe, expect, it } from 'vitest';
import { DeviceStateTracker, parseDeviceJobState } from './DeviceStateTracker';

const job = (deviceSeq: number, phase = 'running', runtimeId = 'runtime-1') => ({
  runtime_id: runtimeId,
  device_seq: deviceSeq,
  job_id: 'job-1',
  phase,
  progress: { mode: 'determinate', percent: 25 },
  reason: null,
  simulated: true,
  time_scale: 10,
});

const position = (deviceSeq: number, runtimeId = 'runtime-1') => ({
  runtime_id: runtimeId,
  device_seq: deviceSeq,
  x: 1,
  y: 2,
  z: 3,
  simulated: true,
});

describe('DeviceStateTracker', () => {
  it('applies job and position independently when they share a device_seq', () => {
    const tracker = new DeviceStateTracker();
    expect(tracker.apply('device.job.state', job(4))?.type).toBe('job');
    expect(tracker.apply('device.jog.position', position(4))?.type).toBe('position');
    expect(tracker.job()?.device_seq).toBe(4);
    expect(tracker.position()?.device_seq).toBe(4);
  });

  it('drops duplicate and older events per stream', () => {
    const tracker = new DeviceStateTracker();
    expect(tracker.apply('device.job.state', job(5))).not.toBeNull();
    expect(tracker.apply('device.job.state', job(5, 'finished'))).toBeNull();
    expect(tracker.apply('device.job.state', job(3))).toBeNull();
    expect(tracker.job()?.phase).toBe('running');
  });

  it('resets both stream watermarks when runtime_id changes', () => {
    const tracker = new DeviceStateTracker();
    tracker.apply('device.job.state', job(8));
    tracker.apply('device.jog.position', position(8));
    expect(tracker.apply('device.job.state', job(1, 'empty', 'runtime-2'))).toMatchObject({ runtimeChanged: true });
    expect(tracker.position()).toBeUndefined();
    expect(tracker.apply('device.jog.position', position(1, 'runtime-2'))).not.toBeNull();
  });

  it('does not switch back to a retired runtime when an old event arrives late', () => {
    const tracker = new DeviceStateTracker();
    tracker.apply('device.job.state', job(8, 'running', 'runtime-1'));
    tracker.apply('device.job.state', job(1, 'empty', 'runtime-2'));
    expect(tracker.apply('device.job.state', job(9, 'finished', 'runtime-1'))).toBeNull();
    expect(tracker.job()).toMatchObject({ runtime_id: 'runtime-2', phase: 'empty' });
  });

  it('clears state and runtime history when the selected device changes', () => {
    const tracker = new DeviceStateTracker();
    tracker.apply('device.job.state', job(8));
    tracker.apply('device.jog.position', position(8));
    tracker.reset();
    expect(tracker.job()).toBeUndefined();
    expect(tracker.position()).toBeUndefined();
    expect(tracker.apply('device.job.state', job(1))).not.toBeNull();
  });

  it('rejects indeterminate progress that invents a percentage', () => {
    expect(parseDeviceJobState({
      ...job(1),
      progress: { mode: 'indeterminate', percent: 50 },
    })).toBeNull();
  });
});
