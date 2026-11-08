import { t } from '../../../shell/i18n';
import type { UnsavedChoice } from '../hooks/useProjectIO';
import { Button, Dialog } from './ui';

export function UnsavedDialog({ onResolve }: { onResolve: (choice: UnsavedChoice) => void }) {
  return (
    <div data-testid="unsaved-dialog">
      <Dialog
        labelledBy="unsaved-title"
        onKeyDown={(event) => {
          if (event.key === 'Escape') {
            event.preventDefault();
            onResolve('cancel');
          }
        }}
      >
        <div className="dialog-form">
          <h3 id="unsaved-title">{t('unsaved.message')}</h3>
          <p className="dialog-empty">{t('unsaved.detail')}</p>
          <div className="ui-dialog__actions">
            <Button variant="ghost" data-testid="unsaved-cancel" onClick={() => onResolve('cancel')}>{t('dialog.cancel')}</Button>
            <Button variant="secondary" data-testid="unsaved-discard" onClick={() => onResolve('discard')}>{t('unsaved.discard')}</Button>
            <Button variant="primary" data-testid="unsaved-save" onClick={() => onResolve('save')}>{t('toolbar.save')}</Button>
          </div>
        </div>
      </Dialog>
    </div>
  );
}
