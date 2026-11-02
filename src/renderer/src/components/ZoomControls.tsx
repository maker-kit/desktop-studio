import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { Button, IconButton } from './ui';

interface ZoomControlsProps {
  onZoomIn: () => void;
  onZoomOut: () => void;
  onFit: () => void;
}

/** 缩放控制：放在画布上方的栏里（不再浮在画布上）。 */
export function ZoomControls({ onZoomIn, onZoomOut, onFit }: ZoomControlsProps) {
  return (
    <span className="zoom-controls" data-testid="zoom-controls">
      <IconButton size="sm" label={t('stage.zoomOut')} onClick={onZoomOut} icon={<Icon name="minus" />} />
      <Button variant="ghost" size="sm" onClick={onFit}>{t('rail.fit')}</Button>
      <IconButton size="sm" label={t('stage.zoomIn')} onClick={onZoomIn} icon={<Icon name="plus" />} />
    </span>
  );
}
