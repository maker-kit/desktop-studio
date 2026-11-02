import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { Button, Tooltip } from './ui';

interface JobActionsProps {
  previewActive: boolean;
  onPreview: () => void;
  onProcess: () => void;
}

// 右侧底部常驻的主出口（R14）。设备接缝（v10）未接通前恒为“未连接”，“加工”= 导出 G-code。
export function JobActions({ previewActive, onPreview, onProcess }: JobActionsProps) {
  return (
    <div className="job-actions" data-testid="job-actions">
      <div className="job-device">
        <span className="job-device__dot" />
        <span data-testid="job-device">{t('job.disconnected')}</span>
      </div>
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
