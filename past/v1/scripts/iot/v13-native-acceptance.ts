import { createRequire } from 'node:module';
import { writeSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import { HttpCloudFiles } from '../../src/main/iot/CloudFiles.ts';
import type { IotEvent } from '../../src/main/iot/IotClient.ts';
import { IotService } from '../../src/main/iot/IotService.ts';
import { NativeIotClient, type NativeBridge } from '../../src/main/iot/nativeIotClient.ts';
import { IotSettingsStore } from '../../src/main/iot/settings.ts';
import type { DeviceJobState, DevicePosition, PushEvent } from '../../src/main/iot/types.ts';
import { renderGcode } from '../../src/core/gcodeDialect.ts';
import type { LaserJob } from '../../src/core/types.ts';

const require = createRequire(import.meta.url);
const TOTAL_TIMEOUT_MS = 120_000;
const STEP_TIMEOUT_MS = 15_000;
const WS_URL = 'ws://127.0.0.1:8787/api/ws';

type WsRuntime = {
  v: 1;
  type: 'snapshot' | 'state';
  runtime_id: string;
  seq: number;
  state: { job: DeviceJobState; position: DevicePosition };
};

type SafeSummary = {
  ok: true;
  identity: 'app:A';
  runtime_id: string;
  status_snapshot: { job_seq: number; position_seq: number; mqtt_ws_match: true };
  jog: { axis: 'y'; delta: number; stopped: true; mqtt_ws_positions: number };
  job: { job_id: string; phases: string[]; terminal: 'finished'; percent: 100; mqtt_ws_jobs: number };
  invalid_gcode: { terminal: 'failed'; rejected_as_success: false; reason_present: true };
  reconnect: { snapshot_methods: string[]; converged: true };
};

let service: IotService | undefined;
let websocket: WebSocket | undefined;
let rawUnsubscribe: (() => void) | undefined;
const traceStartedAt = Date.now();
let currentStage = 'boot';
let lastWsJobTrace = '';
let lastRawJobTrace = '';
let lastPushJobTrace = '';
let lastPositionTraceAt = 0;

function invariant(condition: unknown, message: string): asserts condition {
  if (!condition) throw new Error(message);
}

function finite(value: unknown): value is number {
  return typeof value === 'number' && Number.isFinite(value);
}

function round(value: number): number {
  return Math.round(value * 1000) / 1000;
}

function safeMessage(error: unknown): string {
  const raw = error instanceof Error ? error.message : String(error);
  return raw
    .replace(/https?:\/\/\S+/gi, '[url]')
    .replace(/(?:X-Amz-|Signature=|Credential=)[^\s&]+/gi, '[redacted]')
    .slice(0, 500);
}

function jobTrace(job: unknown): Record<string, unknown> | undefined {
  if (!job || typeof job !== 'object') return undefined;
  const value = job as Partial<DeviceJobState>;
  return {
    runtime_id: value.runtime_id,
    job_id: value.job_id,
    phase: value.phase,
    device_seq: value.device_seq,
    progress_mode: value.progress?.mode,
    percent: value.progress?.percent,
    reason_present: Boolean(value.reason),
  };
}

function positionTrace(position: unknown): Record<string, unknown> | undefined {
  if (!position || typeof position !== 'object') return undefined;
  const value = position as Partial<DevicePosition>;
  return {
    runtime_id: value.runtime_id,
    device_seq: value.device_seq,
    x: finite(value.x) ? round(value.x) : undefined,
    y: finite(value.y) ? round(value.y) : undefined,
    z: finite(value.z) ? round(value.z) : undefined,
  };
}

function serviceTrace(): Record<string, unknown> | undefined {
  if (!service) return undefined;
  const state = service.getState();
  return {
    connection: state.state,
    error: state.error ? safeMessage(state.error) : undefined,
    job: jobTrace(state.job),
    position: positionTrace(state.position),
  };
}

function trace(kind: string, data: Record<string, unknown> = {}): void {
  writeSync(2, `${JSON.stringify({
    trace: kind,
    elapsed_ms: Date.now() - traceStartedAt,
    stage: currentStage,
    ...data,
  })}\n`);
}

function setStage(stage: string, data: Record<string, unknown> = {}): void {
  currentStage = stage;
  trace('stage', { ...data, service: serviceTrace() });
}

function progressBucket(job: DeviceJobState): string {
  const percent = job.progress.percent;
  const bucket = finite(percent) ? Math.floor(percent / 10) * 10 : 'none';
  return `${job.job_id}:${job.phase}:${bucket}`;
}

function traceRawEvent(event: IotEvent): void {
  if (event.type === 'response') {
    trace('native.response', { request_id: event.requestId, ok: event.ok });
  } else if (event.type === 'failed') {
    trace('native.failed', { request_id: event.requestId, reason: safeMessage(event.reason) });
  } else if (event.type === 'connection') {
    trace('native.connection', { state: event.state, error: event.error ? safeMessage(event.error) : undefined });
  } else if (event.method === 'device.job.state') {
    const job = event.params as DeviceJobState;
    const key = progressBucket(job);
    if (key !== lastRawJobTrace) {
      lastRawJobTrace = key;
      trace('native.job', { job: jobTrace(job) });
    }
  } else if (event.method !== 'device.jog.position') {
    trace('native.event', { method: event.method });
  }
}

function tracePushEvent(event: PushEvent): void {
  if (event.type === 'state') {
    trace('service.state', { state: event.state, error: event.error ? safeMessage(event.error) : undefined });
  } else if (event.type === 'action-result') {
    trace('service.action', { action: event.action, ok: event.ok, ms: event.ms });
  } else if (event.type === 'job-progress') {
    trace('service.job_step', { step: event.step, ok: event.ok, ms: event.ms, message: event.message ? safeMessage(event.message) : undefined });
  } else if (event.type === 'job-done') {
    trace('service.job_done', { ok: event.ok, ms: event.ms, message: event.message ? safeMessage(event.message) : undefined });
  } else if (event.type === 'device-job-state') {
    const key = progressBucket(event.job);
    if (key !== lastPushJobTrace) {
      lastPushJobTrace = key;
      trace('service.job', { job: jobTrace(event.job) });
    }
  } else if (Date.now() - lastPositionTraceAt >= 500) {
    lastPositionTraceAt = Date.now();
    trace('service.position', { position: positionTrace(event.position) });
  }
}

async function waitUntil<T>(
  read: () => T | undefined | null | false,
  description: string,
  timeoutMs = STEP_TIMEOUT_MS,
): Promise<T> {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    const value = read();
    if (value) return value;
    await new Promise((resolve) => setTimeout(resolve, 20));
  }
  trace('wait.timeout', { description, service: serviceTrace() });
  throw new Error(`timed out waiting for ${description}`);
}

function parseWsRuntime(message: unknown): WsRuntime | null {
  if (!message || typeof message !== 'object') return null;
  const runtime = message as Partial<WsRuntime>;
  if (runtime.v !== 1 || (runtime.type !== 'snapshot' && runtime.type !== 'state')) return null;
  if (typeof runtime.runtime_id !== 'string' || !finite(runtime.seq)) return null;
  const state = runtime.state as WsRuntime['state'] | undefined;
  if (!state?.job || !state.position) return null;
  return runtime as WsRuntime;
}

async function openWebSocket(states: WsRuntime[]): Promise<WebSocket> {
  invariant(typeof WebSocket === 'function', 'Node built-in WebSocket is unavailable');
  const ws = new WebSocket(WS_URL);
  ws.addEventListener('message', (event) => {
    if (typeof event.data !== 'string') return;
    try {
      const runtime = parseWsRuntime(JSON.parse(event.data));
      if (runtime) {
        states.push(runtime);
        const key = progressBucket(runtime.state.job);
        if (key !== lastWsJobTrace) {
          lastWsJobTrace = key;
          trace('ws.state', {
            seq: runtime.seq,
            job: jobTrace(runtime.state.job),
            position: positionTrace(runtime.state.position),
          });
        }
      }
    } catch {
      // Non-state command results are irrelevant to this read-only observer.
    }
  });
  await new Promise<void>((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error('WebSocket open timed out')), 5_000);
    ws.addEventListener('open', () => {
      clearTimeout(timer);
      resolve();
    }, { once: true });
    ws.addEventListener('error', () => {
      clearTimeout(timer);
      reject(new Error('WebSocket connection failed'));
    }, { once: true });
  });
  await waitUntil(() => states[0], 'new C runtime WebSocket snapshot', 5_000);
  invariant(states[0].state.job.simulated === true, '8787 is not exposing the v13 simulated runtime contract');
  return ws;
}

function sameProgress(left: DeviceJobState['progress'], right: DeviceJobState['progress']): boolean {
  return left.mode === right.mode
    && left.percent === right.percent
    && left.bytes_received === right.bytes_received
    && left.bytes_total === right.bytes_total
    && left.segment === right.segment
    && left.eta_seconds === right.eta_seconds;
}

function wsHasJob(states: WsRuntime[], job: DeviceJobState): boolean {
  return states.some((runtime) => {
    const candidate = runtime.state.job;
    return runtime.runtime_id === job.runtime_id
      && candidate.runtime_id === job.runtime_id
      && candidate.device_seq === job.device_seq
      && candidate.job_id === job.job_id
      && candidate.phase === job.phase
      && candidate.reason === job.reason
      && candidate.simulated === job.simulated
      && candidate.time_scale === job.time_scale
      && sameProgress(candidate.progress, job.progress);
  });
}

function wsHasPosition(states: WsRuntime[], position: DevicePosition): boolean {
  return states.some((runtime) => {
    const candidate = runtime.state.position;
    return runtime.runtime_id === position.runtime_id
      && candidate.runtime_id === position.runtime_id
      && candidate.device_seq === position.device_seq
      && Math.abs(candidate.x - position.x) < 1e-6
      && Math.abs(candidate.y - position.y) < 1e-6
      && Math.abs(candidate.z - position.z) < 1e-6
      && candidate.simulated === position.simulated;
  });
}

function wsHasState(
  states: WsRuntime[],
  job: DeviceJobState,
  position: DevicePosition,
): boolean {
  return states.some((runtime) => {
    const candidateJob = runtime.state.job;
    const candidatePosition = runtime.state.position;
    return runtime.runtime_id === job.runtime_id
      && runtime.runtime_id === position.runtime_id
      && runtime.seq === job.device_seq
      && runtime.seq === position.device_seq
      && candidateJob.runtime_id === job.runtime_id
      && candidateJob.device_seq === job.device_seq
      && candidateJob.job_id === job.job_id
      && candidateJob.phase === job.phase
      && candidateJob.reason === job.reason
      && candidateJob.simulated === job.simulated
      && candidateJob.time_scale === job.time_scale
      && sameProgress(candidateJob.progress, job.progress)
      && candidatePosition.runtime_id === position.runtime_id
      && candidatePosition.device_seq === position.device_seq
      && Math.abs(candidatePosition.x - position.x) < 1e-6
      && Math.abs(candidatePosition.y - position.y) < 1e-6
      && Math.abs(candidatePosition.z - position.z) < 1e-6
      && candidatePosition.simulated === position.simulated;
  });
}

async function runAction(
  command: Parameters<IotService['run']>[0],
  pushed: PushEvent[],
): Promise<void> {
  const start = pushed.length;
  await service!.run(command);
  const result = pushed.slice(start).find((event) => event.type === 'action-result');
  invariant(result?.type === 'action-result', `${command.type} produced no action result`);
  invariant(result.ok, `${command.type} was rejected: ${result.summary}`);
}

function standardGcode(): Uint8Array {
  const job: LaserJob = {
    createdAt: '2026-11-05T00:00:00.000Z',
    passes: [{
      mode: 'cut',
      paths: [[
        { x: 0, y: 0 },
        { x: 100, y: 0 },
        { x: 100, y: 40 },
        { x: 0, y: 40 },
        { x: 0, y: 0 },
      ]],
      power: 25,
      speed: 600,
      repeat: 1,
      airAssist: true,
      sourceObjectIds: ['v13-native-acceptance'],
      order: 0,
    }],
  };
  return new TextEncoder().encode(renderGcode(job, 'standard'));
}

async function runAcceptance(): Promise<SafeSummary> {
  setStage('env.validate');
  const requiredEnv = [
    'CAVO_IOT_BROKER_URL',
    'CAVO_IOT_APP_PASSWORD',
    'CAVO_IOT_CLOUD_URL',
    'CAVO_IOT_OWNER_ID',
    'CAVO_NATIVE_BINDING',
  ];
  for (const name of requiredEnv) invariant(process.env[name], `${name} is required`);
  invariant(process.env.CAVO_IOT_APP_ID === 'A', 'acceptance must run as app A');
  invariant(process.env.CAVO_IOT_DEVICE_ID === 'A', 'acceptance must target device A');

  const wsStates: WsRuntime[] = [];
  setStage('ws.open.begin');
  websocket = await openWebSocket(wsStates);
  setStage('ws.open.complete', { runtime_id: wsStates[0].runtime_id, seq: wsStates[0].seq });

  const addon = require(process.env.CAVO_NATIVE_BINDING!) as {
    IotBridge?: new () => NativeBridge;
  };
  invariant(typeof addon.IotBridge === 'function', 'native binding has no IotBridge export');
  const client = new NativeIotClient(new addon.IotBridge());
  const rawEvents: IotEvent[] = [];
  rawUnsubscribe = client.onEvent((event) => {
    rawEvents.push(event);
    traceRawEvent(event);
  });

  const store = new IotSettingsStore(
    join(tmpdir(), `xt-v13-acceptance-no-store-${process.pid}`, 'iot.json'),
    {
      encrypt: () => { throw new Error('acceptance must not persist a password'); },
      decrypt: () => { throw new Error('acceptance must not read a persisted password'); },
    },
  );
  const pushed: PushEvent[] = [];
  const cloud = new HttpCloudFiles({
    cloudUrl: () => process.env.CAVO_IOT_CLOUD_URL!,
    ownerId: () => process.env.CAVO_IOT_OWNER_ID!,
  });
  service = new IotService(client, cloud, store, (event) => {
    pushed.push(event);
    tracePushEvent(event);
  });
  setStage('service.init.begin');
  await service.init();
  await waitUntil(() => service!.getState().state === 'connected' ? true : false, 'native app A MQTT connection');
  await waitUntil(() => {
    const state = service!.getState();
    return state.job && state.position ? state : undefined;
  }, 'get_status job and position snapshot');
  setStage('status.explicit.begin');
  await runAction({ type: 'status' }, pushed);
  setStage('status.explicit.complete');

  const initial = service.getState();
  invariant(initial.job && initial.position, 'get_status snapshot is incomplete');
  await waitUntil(
    () => wsHasJob(wsStates, initial.job!) && wsHasPosition(wsStates, initial.position!) ? true : false,
    'matching MQTT and WebSocket status snapshot',
  );
  setStage('status.mqtt_ws_match.complete');

  const initialY = initial.position.y;
  const positionStart = pushed.filter((event) => event.type === 'device-position').length;
  setStage('jog.start.begin', { initial_y: round(initialY) });
  await runAction({ type: 'jog-start', axis: 'y', direction: '+', feedrate: 600 }, pushed);
  const moved = await waitUntil(() => {
    const position = service!.getState().position;
    return position && position.y >= initialY + 2 ? position : undefined;
  }, 'continuous Y jog movement');
  setStage('jog.moved', { position: positionTrace(moved) });
  const beforeStopSeq = moved.device_seq;
  setStage('jog.stop.begin');
  await runAction({ type: 'jog-stop', axis: 'y' }, pushed);
  const stopped = await waitUntil(() => {
    const position = service!.getState().position;
    return position && position.device_seq > beforeStopSeq ? position : undefined;
  }, 'Y jog stop position');
  await new Promise((resolve) => setTimeout(resolve, 350));
  const afterStop = service.getState().position;
  invariant(afterStop && Math.abs(afterStop.y - stopped.y) < 1e-6, 'Y coordinate continued changing after stop');
  setStage('jog.stop.confirmed', { position: positionTrace(stopped) });
  const jogPositions = pushed
    .filter((event): event is Extract<PushEvent, { type: 'device-position' }> => event.type === 'device-position')
    .slice(positionStart)
    .map((event) => event.position);
  await waitUntil(() => jogPositions.every((position) => wsHasPosition(wsStates, position)) ? true : false, 'all MQTT jog positions on WebSocket');
  setStage('jog.mqtt_ws_match.complete', { positions: jogPositions.length });

  const jobPushStart = pushed.length;
  setStage('valid.dispatch.begin');
  await service.dispatchJob(standardGcode());
  setStage('valid.dispatch.returned');
  const jobPushes = pushed.slice(jobPushStart);
  const done = jobPushes.findLast((event) => event.type === 'job-done');
  invariant(done?.type === 'job-done' && done.ok, `valid job did not finish: ${done?.type === 'job-done' ? done.message ?? 'unknown' : 'missing result'}`);
  const jobStates = jobPushes
    .filter((event): event is Extract<PushEvent, { type: 'device-job-state' }> => event.type === 'device-job-state')
    .map((event) => event.job);
  const phases = [...new Set(jobStates.map((job) => job.phase))];
  for (const phase of ['downloading', 'downloaded', 'loading', 'loaded', 'running', 'finished']) {
    invariant(phases.includes(phase as DeviceJobState['phase']), `valid job never exposed phase ${phase} over MQTT`);
  }
  const finished = jobStates.findLast((job) => job.phase === 'finished');
  invariant(finished?.job_id && finished.progress.percent === 100, 'valid job lacks authoritative finished/100 state');
  setStage('valid.ws_match.begin', { job_id: finished.job_id, mqtt_job_events: jobStates.length });
  await waitUntil(() => jobStates.every((job) => wsHasJob(wsStates, job)) ? true : false, 'all MQTT job states on WebSocket');
  setStage('valid.ws_match.complete');

  const invalidPushStart = pushed.length;
  setStage('invalid.dispatch.begin');
  await service.dispatchJob(new TextEncoder().encode('G91\nG1 X1 Y1 F600\n'));
  setStage('invalid.dispatch.returned');
  const invalidPushes = pushed.slice(invalidPushStart);
  const invalidDone = invalidPushes.findLast((event) => event.type === 'job-done');
  invariant(invalidDone?.type === 'job-done' && !invalidDone.ok, 'invalid G-code was reported as successful');
  const invalidStates = invalidPushes
    .filter((event): event is Extract<PushEvent, { type: 'device-job-state' }> => event.type === 'device-job-state')
    .map((event) => event.job);
  const failed = invalidStates.findLast((job) => job.phase === 'failed');
  invariant(failed?.reason, 'invalid G-code did not expose an explicit failed reason');
  setStage('invalid.ws_match.begin', { job_id: failed.job_id, mqtt_job_events: invalidStates.length });
  await waitUntil(() => invalidStates.every((job) => wsHasJob(wsStates, job)) ? true : false, 'invalid-job MQTT states on WebSocket');
  setStage('invalid.ws_match.complete');

  const beforeReconnect = service.getState();
  const rawStart = rawEvents.length;
  setStage('reconnect.disconnect.begin');
  await service.disconnect();
  setStage('reconnect.connect.begin');
  await service.connect();
  await waitUntil(() => service!.getState().state === 'connected' ? true : false, 'app A reconnect');
  const replay = await waitUntil(() => {
    const events = rawEvents.slice(rawStart).filter((event) => event.type === 'event');
    const methods = new Set(events.map((event) => event.type === 'event' ? event.method : ''));
    return methods.has('device.job.state') && methods.has('device.jog.position') ? events : undefined;
  }, 'get_status replay after reconnect');
  const afterReconnect = service.getState();
  invariant(beforeReconnect.job && beforeReconnect.position, 'pre-reconnect state lacks job or position');
  invariant(afterReconnect.job && afterReconnect.position, 'reconnect snapshot lacks job or position');
  invariant(
    beforeReconnect.job.runtime_id === afterReconnect.job.runtime_id
      && beforeReconnect.position.runtime_id === afterReconnect.position.runtime_id
      && afterReconnect.job.runtime_id === afterReconnect.position.runtime_id
      && beforeReconnect.job.job_id === afterReconnect.job.job_id
      && beforeReconnect.job.phase === afterReconnect.job.phase
      && Math.abs(beforeReconnect.position.x - afterReconnect.position.x) < 1e-6
      && Math.abs(beforeReconnect.position.y - afterReconnect.position.y) < 1e-6
      && Math.abs(beforeReconnect.position.z - afterReconnect.position.z) < 1e-6
      && afterReconnect.position.device_seq >= beforeReconnect.position.device_seq,
    'reconnect snapshot did not converge to the previous device state',
  );
  await waitUntil(
    () => wsHasState(wsStates, afterReconnect.job!, afterReconnect.position!) ? true : false,
    'reconnect MQTT job and position snapshot on WebSocket',
  );
  setStage('reconnect.complete', { replay_events: replay.length });

  return {
    ok: true,
    identity: 'app:A',
    runtime_id: finished.runtime_id,
    status_snapshot: {
      job_seq: initial.job.device_seq,
      position_seq: initial.position.device_seq,
      mqtt_ws_match: true,
    },
    jog: {
      axis: 'y',
      delta: round(stopped.y - initialY),
      stopped: true,
      mqtt_ws_positions: jogPositions.length,
    },
    job: {
      job_id: finished.job_id,
      phases,
      terminal: 'finished',
      percent: 100,
      mqtt_ws_jobs: jobStates.length,
    },
    invalid_gcode: {
      terminal: 'failed',
      rejected_as_success: false,
      reason_present: true,
    },
    reconnect: {
      snapshot_methods: [...new Set(replay.map((event) => event.type === 'event' ? event.method : ''))].sort(),
      converged: true,
    },
  };
}

async function cleanup(): Promise<void> {
  setStage('cleanup.begin');
  rawUnsubscribe?.();
  if (service) {
    try {
      await service.disconnect();
    } catch {
      // Best-effort cleanup; the acceptance result already captures the failure.
    }
    service.dispose();
  }
  if (websocket && websocket.readyState < WebSocket.CLOSING) websocket.close(1000, 'acceptance complete');
  await new Promise((resolve) => setTimeout(resolve, 100));
  setStage('cleanup.complete');
}

let timeout: ReturnType<typeof setTimeout> | undefined;
try {
  const result = await Promise.race([
    runAcceptance(),
    new Promise<never>((_resolve, reject) => {
      timeout = setTimeout(() => {
        trace('total.timeout', { timeout_ms: TOTAL_TIMEOUT_MS, service: serviceTrace() });
        reject(new Error(`total timeout exceeded (${TOTAL_TIMEOUT_MS} ms)`));
      }, TOTAL_TIMEOUT_MS);
    }),
  ]);
  writeSync(1, `${JSON.stringify(result)}\n`);
} catch (error) {
  process.exitCode = 1;
  writeSync(2, `${JSON.stringify({ ok: false, error: safeMessage(error) })}\n`);
} finally {
  if (timeout) clearTimeout(timeout);
  await cleanup();
}

// The native bridge owns a ThreadsafeFunction/worker whose lifetime is not part
// of this one-shot harness contract. Exit explicitly after all network cleanup.
process.exit(process.exitCode ?? 0);
