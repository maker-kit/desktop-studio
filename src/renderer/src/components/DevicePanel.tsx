import { useState } from 'react';
import { t } from '../../../shell/i18n';
import { useIot } from '../hooks/useIot';
import { JogControls } from './JogControls';
import { Button } from './ui';
import { IotSettingsDialog } from './IotSettingsDialog';

interface DevicePanelProps {
  onDispatchJob: () => Promise<void> | void;
}

const ACTION_LABEL: Record<string, () => string> = {
  'jog-start': () => t('iot.jog'),
  'jog-stop': () => t('iot.stop'),
  status: () => t('iot.status'),
};

const STEP_LABEL: Record<string, () => string> = {
  upload: () => t('iot.stepUpload'),
  download: () => t('iot.stepDownload'),
  load: () => t('iot.stepLoad'),
  start: () => t('iot.stepStart'),
};

const PHASE_LABEL: Record<CavoDeviceJobPhase, () => string> = {
  empty: () => t('iot.phaseEmpty'),
  downloading: () => t('iot.phaseDownloading'),
  downloaded: () => t('iot.phaseDownloaded'),
  loading: () => t('iot.phaseLoading'),
  loaded: () => t('iot.phaseLoaded'),
  running: () => t('iot.phaseRunning'),
  finished: () => t('iot.phaseFinished'),
  failed: () => t('iot.phaseFailed'),
  cancelled: () => t('iot.phaseCancelled'),
};

function stateText(state: CavoIotState): string {
  if (state.state === 'connecting') return t('iot.connecting');
  if (state.state === 'connected') return t('iot.connected');
  if (state.state === 'unconfigured') return t('iot.unconfigured');
  return t('iot.disconnected');
}

function coordinate(value: number): string {
  return Number.isInteger(value) ? String(value) : value.toFixed(3).replace(/0+$/, '').replace(/\.$/, '');
}

function progressText(progress: CavoDeviceProgress): string {
  if (progress.mode === 'indeterminate') return t('iot.progressIndeterminate');
  return progress.percent === undefined
    ? t('iot.progressDeterminateUnknown')
    : t('iot.progressPercent', { percent: progress.percent });
}

function DeviceProgressBar({ progress }: { progress: CavoDeviceProgress }) {
  const value = progress.mode === 'determinate' ? progress.percent : undefined;
  return (
    <div className="iot-progress" data-testid="iot-device-progress">
      <progress max={100} {...(value === undefined ? {} : { value })} />
      <span>{progressText(progress)}</span>
    </div>
  );
}

// 右侧底部“未连接设备”一行的替换：连接状态 + 四个动作 + 最近结果 + 设置入口。
export function DevicePanel({ onDispatchJob }: DevicePanelProps) {
  const iot = useIot();
  const [settingsOpen, setSettingsOpen] = useState(false);
  const connected = iot.state.state === 'connected';
  const label = (record: Record<string, () => string>, key: string) => record[key]?.() ?? key;

  return (
    <div className="iot-panel" data-testid="iot-panel">
      <div className="job-device" data-testid="job-device">
        <span className={`job-device__dot${connected ? ' is-connected' : ''}`} />
        <span data-testid="iot-device-name">{t('iot.deviceName', { device: iot.state.deviceId ?? '' })}</span>
        <span data-testid="iot-state">{t('iot.stateLabel', { state: stateText(iot.state) })}</span>
        <button
          type="button"
          className="iot-settings-btn"
          data-testid="iot-settings"
          aria-label={t('iot.settings')}
          onClick={() => setSettingsOpen(true)}
        >
          ⚙
        </button>
      </div>

      <JogControls disabled={!connected || iot.busy} run={iot.run} />

      <div className="iot-telemetry" data-testid="iot-telemetry">
        <div className="iot-telemetry__line" data-testid="iot-position">
          <span>{t('iot.position')}</span>
          <code>X {coordinate(iot.state.position?.x ?? 0)} · Y {coordinate(iot.state.position?.y ?? 0)} · Z {coordinate(iot.state.position?.z ?? 0)}</code>
        </div>
        {iot.state.job && (
          <>
            <div className="iot-telemetry__line" data-testid="iot-job-state">
              <span>{t('iot.job')}</span>
              <code data-phase={iot.state.job.phase}>{iot.state.job.job_id ?? '—'} · {PHASE_LABEL[iot.state.job.phase]()} ({iot.state.job.phase})</code>
            </div>
            <DeviceProgressBar progress={iot.state.job.progress} />
            <div className="iot-telemetry__line" data-testid="iot-runtime-state">
              <span>{t('iot.runtime')}</span>
              <code>{t('iot.simulated')} · {t('iot.timeScale', { scale: iot.state.job.time_scale })}</code>
            </div>
            {iot.state.job.reason && (
              <div className="iot-telemetry__reason is-error" data-testid="iot-job-reason">{iot.state.job.reason}</div>
            )}
          </>
        )}
        {iot.uploading && (
          <div className="iot-progress" data-testid="iot-upload-progress">
            <progress max={100} />
            <span>{t('iot.uploading')}</span>
          </div>
        )}
      </div>

      <div className="iot-actions">
        <Button size="sm" variant="secondary" disabled={!connected} data-testid="iot-status" onClick={() => void iot.run({ type: 'status' })}>
          {t('iot.status')}
        </Button>
        <Button size="sm" variant="primary" disabled={!connected || iot.busy} data-testid="iot-dispatch" onClick={() => void iot.trackDispatch(onDispatchJob)}>
          {t('iot.dispatch')}
        </Button>
      </div>

      {(iot.lastResult || iot.jobSteps.length > 0 || iot.jobDone) && (
        <div className="iot-result" data-testid="iot-result">
          {iot.jobSteps.map((step, index) => (
            <div key={`${step.step}-${index}`} className={`iot-result__line${step.ok ? '' : ' is-error'}`}>
              {step.ok ? '✓' : '✗'} {label(STEP_LABEL, step.step)} · {step.ms} ms{step.message ? ` · ${step.message}` : ''}
            </div>
          ))}
          {iot.lastResult && (
            <div className={`iot-result__line${iot.lastResult.ok ? '' : ' is-error'}`}>
              {iot.lastResult.ok ? '✓' : '✗'} {label(ACTION_LABEL, iot.lastResult.action)} · {iot.lastResult.summary} · {iot.lastResult.ms} ms
            </div>
          )}
          {iot.jobDone && (
            <div className={`iot-result__line${iot.jobDone.ok ? '' : ' is-error'}`} data-testid="iot-job-done">
              {iot.jobDone.ok ? '✓' : '✗'} {iot.jobDone.ok ? t('iot.done') : t('iot.failed')} · {iot.jobDone.ms} ms{iot.jobDone.message ? ` · ${iot.jobDone.message}` : ''}
            </div>
          )}
        </div>
      )}

      {settingsOpen && (
        <IotSettingsDialog settings={iot.settings} onClose={() => setSettingsOpen(false)} onSave={iot.saveSettings} />
      )}
    </div>
  );
}
