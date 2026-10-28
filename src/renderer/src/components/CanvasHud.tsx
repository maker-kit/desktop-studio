import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { Button, IconButton } from './ui';

interface CanvasHudProps {
  sizeLabel: string;
  onZoomIn: () => void;
  onZoomOut: () => void;
  onFit: () => void;
}

export function CanvasHud({ sizeLabel, onZoomIn, onZoomOut, onFit }: CanvasHudProps) {
  return (
    <>
      <div className="viewport-hud left">
        <span className="hud-label">{t('stage.canvas')}</span>
        <strong id="canvas-label">{sizeLabel}</strong>
      </div>
      <div className="viewport-hud right">
        <IconButton size="sm" label={t('stage.zoomOut')} onClick={onZoomOut} icon={<Icon name="minus" />} />
        <Button variant="ghost" size="sm" onClick={onFit}>{t('rail.fit')}</Button>
        <IconButton size="sm" label={t('stage.zoomIn')} onClick={onZoomIn} icon={<Icon name="plus" />} />
      </div>
    </>
  );
}
