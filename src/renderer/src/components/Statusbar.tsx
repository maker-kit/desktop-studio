import { t } from '../../../shell/i18n';

interface StatusbarProps {
  objectCount: number;
  selectionCount: number;
  zoom: number;
}

export function Statusbar({ objectCount, selectionCount, zoom }: StatusbarProps) {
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
      <span className="status-spacer" />
      <span className="status-hint">{t('stage.hint')}</span>
    </footer>
  );
}
