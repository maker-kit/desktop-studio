import type { SceneState } from '../../../core/types';
import type { PreflightReport } from '../../../core/preflight';
import { t } from '../../../shell/i18n';
import { formatNumber } from '../lib/format';
import { describeIssue, modeLabel } from '../lib/laserLabels';
import { speedToDisplay } from '../lib/units';

interface ParamOverviewProps {
  scene: SceneState;
  report: PreflightReport;
  onSelect: (ids: string[]) => void;
}

// 参数总览：按加工组汇总参数，未设参的组标“请调整参数”；点一行选中组内对象。
export function ParamOverview({ scene, report, onSelect }: ParamOverviewProps) {
  if (report.groups.length === 0) return null;
  const boundsIssue = report.issues.find((issue) => issue.kind === 'out-of-bounds');
  return (
    <div className="section" data-testid="param-overview">
      <div className="section-title">
        <span>{t('preflight.overview')}</span>
        <span className="section-meta">{report.groups.length}</span>
      </div>
      {report.groups.map((group) => (
        <button
          key={group.key}
          type="button"
          className={`overview-row${group.implicit ? ' is-warning' : ''}`}
          data-testid="overview-row"
          onClick={() => onSelect(group.objectIds)}
        >
          <span className="overview-head">
            <strong>{modeLabel(group.mode)}</strong>
            <span className="overview-count">{t('preflight.objects', { count: group.objectIds.length })}</span>
          </span>
          {group.implicit ? <span className="overview-warn">{t('preflight.adjust')}</span> : null}
          <span className="overview-values">
            <span>{formatNumber(group.power)}%</span>
            <span>{formatNumber(speedToDisplay(group.speed))} mm/s</span>
            <span>×{group.repeat}</span>
          </span>
        </button>
      ))}
      {boundsIssue ? <p className="overview-note is-warning">{describeIssue(boundsIssue, scene)}</p> : null}
    </div>
  );
}
