import type { InputHTMLAttributes, Ref } from 'react';
import { cx } from './cx';

export interface TextInputProps extends Omit<InputHTMLAttributes<HTMLInputElement>, 'size'> {
  size?: 'sm' | 'md';
  ref?: Ref<HTMLInputElement>;
}

export function TextInput({ size = 'md', className, ref, ...rest }: TextInputProps) {
  return <input ref={ref} className={cx('ui-input', `ui-input--${size}`, className)} {...rest} />;
}
