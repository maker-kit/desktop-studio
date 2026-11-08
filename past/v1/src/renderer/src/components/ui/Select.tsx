import type { SelectHTMLAttributes } from 'react';
import { cx } from './cx';

export interface SelectProps extends Omit<SelectHTMLAttributes<HTMLSelectElement>, 'size'> {
  size?: 'sm' | 'md';
}

export function Select({ size = 'md', className, children, ...rest }: SelectProps) {
  return (
    <span className={cx('ui-select', `ui-select--${size}`, className)}>
      <select {...rest}>{children}</select>
    </span>
  );
}
