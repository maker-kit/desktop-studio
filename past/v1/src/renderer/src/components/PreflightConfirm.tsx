import type { SceneState } from '../../../core/types';
import type { PreflightIssue } from '../../../core/preflight';
import { t } from '../../../shell/i18n';
import { describeIssue } from '../lib/laserLabels';
import { Button, Dialog } from './ui';

interface PreflightConfirmProps {
  scene: SceneState;
  issues: PreflightIssue[];
  onResolve: (proceed: boolean) => void;
}

export function PreflightConfirm({ scene, issues, onResolve }: PreflightConfirmProps) {
  return (
    <div id="preflight-confirm" data-testid="preflight-confirm">
      <Dialog
        labelledBy="preflight-title"
        onKeyDown={(event) => {
          if (event.key === 'Escape') {
            event.preventDefault();
            onResolve(false);
          }
        }}
      >
        <div className="dialog-form">
          <h3 id="preflight-title">{t('preflight.title')}</h3>
          <ul className="preflight-list">
            {issues.map((issue) => (
              <li key={`${issue.kind}-${issue.groupKey ?? ''}`}>{describeIssue(issue, scene)}</li>
            ))}
          </ul>
          <div className="ui-dialog__actions">
            <Button variant="ghost" data-testid="preflight-cancel" onClick={() => onResolve(false)}>
              {t('dialog.cancel')}
            </Button>
            <Button variant="primary" data-testid="preflight-proceed" onClick={() => onResolve(true)}>
              {t('preflight.proceed')}
            </Button>
          </div>
        </div>
      </Dialog>
    </div>
  );
}
