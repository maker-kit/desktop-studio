import { t } from '../../../shell/i18n';
import { formatNumber } from '../lib/format';

interface StatusbarProps {
  objectCount: number;
  selectionCount: number;
  zoom: number;
  measureDistance?: number | null;
}

export function Statusbar({ objectCount, selectionCount, zoom, measureDistance }: StatusbarProps) {
  return (
    <footer className="statusbar">
      <span id="status-objects" data-testid="status-objects">
        {t(objectCount === 1 ? 'status.objectsOne' : 'status.objectsMany', { count: objectCount })}
      </span>
      <span className="status-sep" />
      <span id="status-selection" data-testid="status-selection">
        {t('status.selected', { count: selectionCount })}
      </span>
      <span className="status-sep" />
      <span id="status-zoom" data-testid="status-zoom">{Math.round(zoom * 100)}%</span>
      {measureDistance != null ? (
        <>
          <span className="status-sep" />
          <span id="status-measure" data-testid="status-measure">
            {t('measure.distance')}: {formatNumber(measureDistance)} mm
          </span>
        </>
      ) : null}
      <span className="status-spacer" />
      <span className="status-hint">{t('stage.hint')}</span>
    </footer>
  );
}
