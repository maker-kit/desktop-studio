import { useEffect, useRef, useState, type ReactNode } from 'react';
import { cx } from './cx';

export interface TabItem {
  value: string;
  label: ReactNode;
  disabled?: boolean;
}

export interface TabsProps {
  items: TabItem[];
  value: string;
  onChange: (value: string) => void;
  className?: string;
  'aria-label'?: string;
}

export function Tabs({ items, value, onChange, className, ...rest }: TabsProps) {
  const wrapRef = useRef<HTMLDivElement>(null);
  const [indicator, setIndicator] = useState({ left: 0, width: 0, ready: false });
  const key = items.map((item) => item.value).join('|');

  useEffect(() => {
    const wrap = wrapRef.current;
    if (!wrap) return;
    const measure = () => {
      const active = wrap.querySelector<HTMLElement>('[data-active="true"]');
      if (!active) return;
      setIndicator({ left: active.offsetLeft, width: active.offsetWidth, ready: true });
    };
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(wrap);
    return () => observer.disconnect();
  }, [value, key]);

  return (
    <div ref={wrapRef} className={cx('ui-tabs', className)} role="tablist" aria-label={rest['aria-label']}>
      {items.map((item) => {
        const active = item.value === value;
        return (
          <button
            key={item.value}
            type="button"
            role="tab"
            aria-selected={active}
            data-active={active}
            disabled={item.disabled}
            className={cx('ui-tabs__item', active && 'is-active')}
            onClick={() => onChange(item.value)}
          >
            {item.label}
          </button>
        );
      })}
      <span
        className={cx('ui-tabs__indicator', indicator.ready && 'is-ready')}
        style={{ transform: `translateX(${indicator.left}px)`, width: indicator.width }}
      />
    </div>
  );
}
