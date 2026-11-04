import { useCallback, useEffect, useRef, useState } from 'react';

export interface IotActionResult {
  action: string;
  ok: boolean;
  summary: string;
  ms: number;
}

export interface IotJobStep {
  step: string;
  ok: boolean;
  ms: number;
  message?: string;
}

export interface IotJobDone {
  ok: boolean;
  ms: number;
  message?: string;
}

const initial: CavoIotState = { state: 'disconnected' };
const ACTIVE_JOB_PHASES = new Set<CavoDeviceJobPhase>(['downloading', 'downloaded', 'loading', 'loaded', 'running']);

// 订阅主进程推送，向 DevicePanel 提供连接状态、动作与作业结果。
export function useIot() {
  const [state, setState] = useState<CavoIotState>(initial);
  const [lastResult, setLastResult] = useState<IotActionResult | null>(null);
  const [jobSteps, setJobSteps] = useState<IotJobStep[]>([]);
  const [jobDone, setJobDone] = useState<IotJobDone | null>(null);
  const [settings, setSettings] = useState<CavoIotSettings | null>(null);
  const [dispatchPending, setDispatchPending] = useState(false);
  const dispatchPendingRef = useRef(false);

  const iot = typeof window === 'undefined' ? undefined : window.cavoNative?.iot;

  useEffect(() => {
    if (!iot) return;
    void iot.state().then(setState);
    void iot.settingsGet().then(setSettings);
    iot.onEvent((event) => {
      if (event.type === 'state') {
        setState((previous) => {
          const changedDevice = event.deviceId !== undefined && event.deviceId !== previous.deviceId;
          return {
            ...previous,
            state: event.state,
            error: event.error,
            deviceId: event.deviceId ?? previous.deviceId,
            ...(changedDevice ? { job: undefined, position: undefined } : {}),
          };
        });
      } else if (event.type === 'device-job-state') {
        setState((previous) => ({ ...previous, job: event.job }));
      } else if (event.type === 'device-position') {
        setState((previous) => ({ ...previous, position: event.position }));
      } else if (event.type === 'action-result') setLastResult(event);
      else if (event.type === 'job-progress') {
        setJobSteps((prev) => [...prev, event]);
      } else if (event.type === 'job-done') {
        setJobDone(event);
      }
    });
  }, [iot]);

  const run = useCallback((command: CavoIotCommand) => {
    return iot?.run(command) ?? Promise.resolve();
  }, [iot]);

  const trackDispatch = useCallback(async (dispatch: () => Promise<void> | void) => {
    if (dispatchPendingRef.current) return;
    dispatchPendingRef.current = true;
    setJobSteps([]);
    setJobDone(null);
    setDispatchPending(true);
    try {
      await dispatch();
    } finally {
      dispatchPendingRef.current = false;
      setDispatchPending(false);
    }
  }, []);

  const saveSettings = useCallback(async (patch: Record<string, unknown>) => {
    if (!iot) return;
    const next = await iot.settingsSet(patch);
    setSettings(next);
  }, [iot]);

  const deviceBusy = state.job ? ACTIVE_JOB_PHASES.has(state.job.phase) : false;
  const busy = dispatchPending || deviceBusy;
  const uploading = dispatchPending && !deviceBusy;

  return { state, lastResult, jobSteps, jobDone, settings, busy, uploading, run, trackDispatch, saveSettings };
}
