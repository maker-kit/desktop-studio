import type { InputHTMLAttributes } from 'react';
import { cx } from './cx';

export interface NumberInputProps extends Omit<InputHTMLAttributes<HTMLInputElement>, 'type' | 'value' | 'onChange' | 'size'> {
  value: string | number;
  onValueChange: (value: string) => void;
  size?: 'sm' | 'md';
}

export function NumberInput({ value, onValueChange, size = 'md', className, step, ...rest }: NumberInputProps) {
  return (
    <input
      type="number"
      className={cx('ui-input', 'ui-input--number', `ui-input--${size}`, className)}
      value={value}
      step={step}
      onChange={(event) => onValueChange(event.target.value)}
      {...rest}
    />
  );
}
