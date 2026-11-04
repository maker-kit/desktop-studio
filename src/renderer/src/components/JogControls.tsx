import { useCallback, useEffect, useRef, useState, type KeyboardEvent, type PointerEvent as ReactPointerEvent } from 'react';
import { t } from '../../../shell/i18n';
import { Button } from './ui';

interface JogControlsProps {
  disabled: boolean;
  run: (command: CavoIotCommand) => Promise<unknown>;
}

interface ActiveJog {
  axis: CavoJogAxis;
  direction: '+' | '-';
}

const FEEDRATE = 1200;

function jogKey(jog: ActiveJog): string {
  return `${jog.axis}${jog.direction}`;
}

// 一次按压只发一次 start；所有释放/失焦路径汇合到同一个幂等 stop。
export function JogControls({ disabled, run }: JogControlsProps) {
  const activeRef = useRef<ActiveJog | null>(null);
  const [activeKey, setActiveKey] = useState<string | null>(null);

  const stopActive = useCallback(() => {
    const active = activeRef.current;
    if (!active) return;
    activeRef.current = null;
    setActiveKey(null);
    void run({ type: 'jog-stop', axis: active.axis }).catch(() => {});
  }, [run]);

  const start = useCallback((axis: CavoJogAxis, direction: '+' | '-') => {
    if (disabled || activeRef.current) return;
    const active = { axis, direction } satisfies ActiveJog;
    activeRef.current = active;
    setActiveKey(jogKey(active));
    // 不等待 start 回执：用户提前释放时 stop 仍会立即排到同一命令通道。
    void run({ type: 'jog-start', axis, direction, feedrate: FEEDRATE }).catch(() => {});
  }, [disabled, run]);

  useEffect(() => {
    const onVisibility = () => {
      if (document.visibilityState === 'hidden') stopActive();
    };
    window.addEventListener('pointerup', stopActive);
    window.addEventListener('pointercancel', stopActive);
    window.addEventListener('blur', stopActive);
    document.addEventListener('visibilitychange', onVisibility);
    return () => {
      window.removeEventListener('pointerup', stopActive);
      window.removeEventListener('pointercancel', stopActive);
      window.removeEventListener('blur', stopActive);
      document.removeEventListener('visibilitychange', onVisibility);
      stopActive();
    };
  }, [stopActive]);

  useEffect(() => {
    if (disabled) stopActive();
  }, [disabled, stopActive]);

  const pointerDown = (axis: CavoJogAxis, direction: '+' | '-') => (event: ReactPointerEvent<HTMLButtonElement>) => {
    if (event.button !== 0 || !event.isPrimary) return;
    event.preventDefault();
    try {
      event.currentTarget.setPointerCapture(event.pointerId);
    } catch {
      // 全局 pointerup/blur 仍会执行安全 stop。
    }
    start(axis, direction);
  };

  const keyDown = (axis: CavoJogAxis, direction: '+' | '-') => (event: KeyboardEvent<HTMLButtonElement>) => {
    if ((event.key !== ' ' && event.key !== 'Enter') || event.repeat) return;
    event.preventDefault();
    start(axis, direction);
  };

  const keyUp = (event: KeyboardEvent<HTMLButtonElement>) => {
    if (event.key !== ' ' && event.key !== 'Enter') return;
    event.preventDefault();
    stopActive();
  };

  const control = (axis: CavoJogAxis, direction: '+' | '-', className: string) => {
    const key = `${axis}${direction}`;
    const label = `${axis.toUpperCase()}${direction}`;
    return (
      <Button
        key={key}
        size="sm"
        variant="secondary"
        className={`iot-jog__button ${className}`}
        active={activeKey === key}
        disabled={disabled}
        data-testid={`iot-jog-${axis}-${direction === '+' ? 'plus' : 'minus'}`}
        aria-label={t('iot.jogDirection', { direction: label })}
        onPointerDown={pointerDown(axis, direction)}
        onPointerUp={stopActive}
        onPointerCancel={stopActive}
        onLostPointerCapture={stopActive}
        onKeyDown={keyDown(axis, direction)}
        onKeyUp={keyUp}
        onBlur={stopActive}
      >
        {label}
      </Button>
    );
  };

  return (
    <div className="iot-jog" role="group" aria-label={t('iot.jogPad')}>
      {control('y', '+', 'iot-jog__y-plus')}
      {control('x', '-', 'iot-jog__x-minus')}
      <span className="iot-jog__center" aria-hidden="true">JOG</span>
      {control('x', '+', 'iot-jog__x-plus')}
      {control('y', '-', 'iot-jog__y-minus')}
      {control('z', '+', 'iot-jog__z-plus')}
      {control('z', '-', 'iot-jog__z-minus')}
    </div>
  );
}
