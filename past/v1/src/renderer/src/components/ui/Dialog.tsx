import type { KeyboardEventHandler, ReactNode } from 'react';
import { cx } from './cx';

export interface DialogProps {
  children: ReactNode;
  labelledBy?: string;
  className?: string;
  onKeyDown?: KeyboardEventHandler<HTMLDivElement>;
}

export function Dialog({ children, labelledBy, className, onKeyDown }: DialogProps) {
  return (
    <div className="ui-dialog-backdrop">
      <div
        className={cx('ui-dialog', className)}
        role="dialog"
        aria-modal="true"
        aria-labelledby={labelledBy}
        onKeyDown={onKeyDown}
      >
        {children}
      </div>
    </div>
  );
}
