import { cx } from './cx';

export interface ToastData {
  text: string;
  kind: 'ok' | 'error';
}

export function Toast({ toast }: { toast: ToastData | null }) {
  return (
    <div className={cx('ui-toast', toast && 'is-shown', toast && `ui-toast--${toast.kind}`)} role="status">
      {toast?.text ?? ''}
    </div>
  );
}
