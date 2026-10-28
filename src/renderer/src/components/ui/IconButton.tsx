import type { ButtonHTMLAttributes, ReactNode } from 'react';
import { cx } from './cx';
import { Tooltip } from './Tooltip';

export interface IconButtonProps extends ButtonHTMLAttributes<HTMLButtonElement> {
  icon: ReactNode;
  label: string;
  active?: boolean;
  size?: 'sm' | 'md';
}

export function IconButton({ icon, label, active = false, size = 'md', className, type = 'button', ...rest }: IconButtonProps) {
  return (
    <Tooltip label={label}>
      <button
        type={type}
        aria-label={label}
        className={cx('btn', 'icon-btn', `icon-btn--${size}`, 'btn--ghost', active && 'is-active', className)}
        {...rest}
      >
        <span className="btn__icon">{icon}</span>
      </button>
    </Tooltip>
  );
}
