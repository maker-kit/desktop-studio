import type { InputHTMLAttributes } from 'react';
import { cx } from './cx';

export interface SliderProps extends Omit<InputHTMLAttributes<HTMLInputElement>, 'type' | 'onChange'> {
  value: number;
  onValueChange: (value: number) => void;
}

export function Slider({ value, onValueChange, className, ...rest }: SliderProps) {
  return (
    <input
      type="range"
      className={cx('ui-slider', className)}
      value={value}
      onChange={(event) => onValueChange(Number(event.target.value))}
      {...rest}
    />
  );
}
