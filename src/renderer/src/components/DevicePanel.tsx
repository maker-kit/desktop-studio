import { useState } from 'react';
import { t } from '../../../shell/i18n';
import { useIot } from '../hooks/useIot';
import { Button } from './ui';
import { IotSettingsDialog } from './IotSettingsDialog';

interface DevicePanelProps {
  onDispatchJob: () => Promise<void> | void;
}

const ACTION_LABEL: Record<string, () => string> = {
  jog: () => t('iot.jog'),
  stop: () => t('iot.stop'),
  status: () => t('iot.status'),
};

const STEP_LABEL: Record<string, () => string> = {
  upload: () => t('iot.stepUpload'),
  download: () => t('iot.stepDownload'),
  load: () => t('iot.stepLoad'),
  start: () => t('iot.stepStart'),
};

function stateText(state: CavoIotState): string {
  if (state.state === 'connecting') return t('iot.connecting');
  if (state.state === 'connected') return t('iot.connected', { device: state.deviceId ?? '' });
  if (state.state === 'unconfigured') return t('iot.unconfigured');
  return t('iot.disconnected');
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
        <span data-testid="iot-state">{stateText(iot.state)}</span>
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

      <div className="iot-actions">
        <Button size="sm" variant="secondary" disabled={!connected || iot.busy} data-testid="iot-jog" onClick={() => iot.run('jog')}>
          {t('iot.jog')}
        </Button>
        <Button size="sm" variant="secondary" disabled={!connected || iot.busy} data-testid="iot-stop" onClick={() => iot.run('stop')}>
          {t('iot.stop')}
        </Button>
        <Button size="sm" variant="secondary" disabled={!connected || iot.busy} data-testid="iot-status" onClick={() => iot.run('status')}>
          {t('iot.status')}
        </Button>
        <Button size="sm" variant="primary" disabled={!connected || iot.busy} data-testid="iot-dispatch" onClick={() => void onDispatchJob()}>
          {t('iot.dispatch')}
        </Button>
      </div>

      {(iot.lastResult || iot.jobSteps.length > 0) && (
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
        </div>
      )}

      {settingsOpen && (
        <IotSettingsDialog settings={iot.settings} onClose={() => setSettingsOpen(false)} onSave={iot.saveSettings} />
      )}
    </div>
  );
}
