import { useCallback, useEffect, useState } from 'react';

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

// 订阅主进程推送，向 DevicePanel 提供连接状态、动作与作业结果。
export function useIot() {
  const [state, setState] = useState<CavoIotState>(initial);
  const [lastResult, setLastResult] = useState<IotActionResult | null>(null);
  const [jobSteps, setJobSteps] = useState<IotJobStep[]>([]);
  const [jobDone, setJobDone] = useState<IotJobDone | null>(null);
  const [settings, setSettings] = useState<CavoIotSettings | null>(null);
  const [busy, setBusy] = useState(false);

  const iot = typeof window === 'undefined' ? undefined : window.cavoNative?.iot;

  useEffect(() => {
    if (!iot) return;
    void iot.state().then(setState);
    void iot.settingsGet().then(setSettings);
    iot.onEvent((event) => {
      if (event.type === 'state') setState(event as unknown as CavoIotState);
      else if (event.type === 'action-result') setLastResult(event as unknown as IotActionResult);
      else if (event.type === 'job-progress') {
        setJobSteps((prev) => [...prev, event as unknown as IotJobStep]);
        setBusy(true);
      } else if (event.type === 'job-done') {
        setJobDone(event as unknown as IotJobDone);
        setBusy(false);
      }
    });
  }, [iot]);

  const run = useCallback((action: string) => {
    void iot?.run(action);
  }, [iot]);

  const dispatchJob = useCallback(async (bytes: Uint8Array) => {
    if (!iot) return;
    setJobSteps([]);
    setJobDone(null);
    setBusy(true);
    await iot.dispatchJob(bytes);
  }, [iot]);

  const saveSettings = useCallback(async (patch: Record<string, unknown>) => {
    if (!iot) return;
    const next = await iot.settingsSet(patch);
    setSettings(next);
  }, [iot]);

  return { state, lastResult, jobSteps, jobDone, settings, busy, run, dispatchJob, saveSettings };
}
