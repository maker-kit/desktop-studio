import type { LaserMode, SceneState } from '../../../core/types';
import { DEFAULT_LASER } from '../../../core/types';
import type { PreflightIssue } from '../../../core/preflight';
import { t } from '../../../shell/i18n';

export function modeLabel(mode: LaserMode): string {
  if (mode === 'cut') return t('laser.tabCut');
  if (mode === 'engrave-line') return t('laser.tabLine');
  if (mode === 'raster') return t('laser.tabRaster');
  if (mode === 'depth') return t('laser.depth25');
  return t('laser.tabFill');
}

function names(scene: SceneState, ids: string[]): string {
  const list = ids.map((id) => scene.objects.get(id)?.name ?? id);
  return list.length > 3 ? `${list.slice(0, 3).join('、')} …` : list.join('、');
}

/** 预检问题的一句话说明（含对象名）。 */
export function describeIssue(issue: PreflightIssue, scene: SceneState): string {
  const count = issue.objectIds.length;
  if (issue.kind === 'implicit-params') {
    return t('preflight.implicit', {
      count,
      names: names(scene, issue.objectIds),
      mode: modeLabel(DEFAULT_LASER.mode),
      power: DEFAULT_LASER.power,
    });
  }
  if (issue.kind === 'out-of-bounds') return t('preflight.outOfBounds', { count, names: names(scene, issue.objectIds) });
  if (issue.kind === 'dialect-unverified') return t('preflight.dialectUnverified');
  if (issue.kind === 'power-clamped') return t('preflight.powerClamped', { count, names: names(scene, issue.objectIds) });
  return t('preflight.nothing');
}
