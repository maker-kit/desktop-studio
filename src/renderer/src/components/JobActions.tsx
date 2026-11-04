import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { Button, Tooltip } from './ui';
import { DevicePanel } from './DevicePanel';

interface JobActionsProps {
  previewActive: boolean;
  onPreview: () => void;
  onProcess: () => void;
  onDispatchJob: () => Promise<void> | void;
}

// 右侧底部常驻的主出口。设备桥（v12）接通后，“未连接设备”一行由 DevicePanel 接管。
export function JobActions({ previewActive, onPreview, onProcess, onDispatchJob }: JobActionsProps) {
  return (
    <div className="job-actions" data-testid="job-actions">
      <DevicePanel onDispatchJob={onDispatchJob} />
      <Button
        variant="secondary"
        block
        active={previewActive}
        data-testid="job-preview"
        onClick={onPreview}
        icon={<Icon name="play" />}
      >
        {t('toolbar.preview')}
      </Button>
      <Tooltip className="job-tip" label={t('job.exportHint')}>
        <Button variant="primary" block data-testid="job-process" onClick={onProcess} icon={<Icon name="code" />}>
          {t('job.process')}
        </Button>
      </Tooltip>
    </div>
  );
}
