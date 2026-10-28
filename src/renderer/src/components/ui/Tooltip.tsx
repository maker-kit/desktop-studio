import type { ReactNode } from 'react';
import { cx } from './cx';

export function Tooltip({ label, children, className }: { label: string; children: ReactNode; className?: string }) {
  return (
    <span className={cx('ui-tip-wrap', className)}>
      {children}
      <span className="ui-tip" role="tooltip">{label}</span>
    </span>
  );
}
