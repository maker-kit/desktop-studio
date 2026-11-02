import type { ReactNode } from 'react';
import { cx } from './cx';

export interface DrawerProps {
  title: string;
  onClose: () => void;
  children: ReactNode;
  className?: string;
  'data-testid'?: string;
  closeLabel: string;
}

// 左侧覆盖式抽屉：应用中心、素材库、图像调节共用（避免各写一套面板）。画布仍可操作。
export function Drawer({ title, onClose, children, className, closeLabel, ...rest }: DrawerProps) {
  return (
    <section
      className={cx('ui-drawer', className)}
      aria-label={title}
      data-testid={rest['data-testid']}
      onKeyDown={(event) => {
        if (event.key === 'Escape') {
          event.stopPropagation();
          onClose();
        }
      }}
    >
      <header className="ui-drawer__head">
        <h3>{title}</h3>
        <button type="button" className="ui-drawer__close" aria-label={closeLabel} onClick={onClose}>×</button>
      </header>
      <div className="ui-drawer__body">{children}</div>
    </section>
  );
}
