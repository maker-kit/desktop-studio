import type { ReactNode } from 'react';
import { t } from '../../../shell/i18n';
import type { EmptyInspectorProps } from './EmptyInspector';
import { EmptyInspector } from './EmptyInspector';
import type { SelectionInspectorProps } from './SelectionInspector';
import { SelectionInspector } from './SelectionInspector';

interface InspectorProps {
  title: string;
  count: number;
  empty: EmptyInspectorProps | null;
  selection: SelectionInspectorProps | null;
  /** 顶部常驻：加工上下文（模式/材料/厚度）。 */
  context?: ReactNode;
  /** 底部常驻：预览 / 加工。 */
  actions?: ReactNode;
}

export function Inspector({ title, count, empty, selection, context, actions }: InspectorProps) {
  return (
    <aside className="inspector">
      <div className="inspector-head">
        <div>
          <div className="eyebrow">{t('stage.inspector')}</div>
          <h2 id="inspector-title" data-testid="inspector-title">{title}</h2>
        </div>
        <span id="selection-badge" className="count-badge">{count}</span>
      </div>
      {context}
      <div id="inspector-body" className="inspector-body" data-testid="inspector-body">
        {empty ? <EmptyInspector {...empty} /> : null}
        {selection ? <SelectionInspector {...selection} /> : null}
      </div>
      {actions}
    </aside>
  );
}
