import { cx } from './cx';

export interface SwitchProps {
  checked: boolean;
  onChange: (checked: boolean) => void;
  label?: string;
  className?: string;
  'data-testid'?: string;
}

export function Switch({ checked, onChange, label, className, ...rest }: SwitchProps) {
  const button = (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      aria-label={label}
      data-testid={rest['data-testid']}
      className={cx('ui-switch', checked && 'is-on')}
      onClick={(event) => {
        event.stopPropagation();
        onChange(!checked);
      }}
    >
      <span className="ui-switch__thumb" />
    </button>
  );

  if (!label) return button;

  return (
    <span className={cx('ui-switch-row', className)} onClick={() => onChange(!checked)}>
      {button}
      <span className="ui-switch-row__label">{label}</span>
    </span>
  );
}
