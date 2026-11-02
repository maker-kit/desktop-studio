import { useState } from 'react';
import type { SceneObject, TextMeta } from '../../../core/types';
import { fontFileName } from '../lib/format';
import type { BoxTarget } from '../../../core/boxTransform';
import { worldBounds } from '../../../core/boxTransform';
import { unionBounds } from '../../../core/geometry';
import { t } from '../../../shell/i18n';
import { ALIGN_ACTIONS, DISTRIBUTE_ACTIONS, itemsFor, selectionKind } from '../lib/contextToolbarConfig';
import { Icon } from '../lib/icons';
import { CommitNumberInput } from './CommitInput';
import { Button, IconButton, Select, Tooltip } from './ui';

interface ContextToolbarProps {
  objects: SceneObject[];
  onBox: (target: BoxTarget) => void;
  onRotation: (id: string, degrees: number) => void;
  onAction: (action: string) => void;
  fontPaths: string[];
  onTextStyle: (id: string, patch: Partial<Omit<TextMeta, 'content'>>) => void;
}

// 对象上下文栏（R7）：选中后出现在画布上方；数值以世界包围盒（mm）为准。
export function ContextToolbar({ objects, onBox, onRotation, onAction, fontPaths, onTextStyle }: ContextToolbarProps) {
  const [locked, setLocked] = useState(true);
  if (objects.length === 0) return null;
  const kind = selectionKind(objects);
  const single = objects.length === 1 ? objects[0] : null;
  const bounds = single ? worldBounds(single) : unionBounds(objects.map(worldBounds));

  const setWidth = (width: number) => {
    if (!locked || bounds.width <= 0) return onBox({ width });
    onBox({ width, height: (bounds.height * width) / bounds.width });
  };
  const setHeight = (height: number) => {
    if (!locked || bounds.height <= 0) return onBox({ height });
    onBox({ height, width: (bounds.width * height) / bounds.height });
  };
  const runSelect = (value: string) => {
    if (value) onAction(value);
  };

  return (
    <div className="context-bar" data-testid="context-bar" data-kind={kind}>
      <div className="context-bar__group">
        <label className="context-field"><span>X</span><CommitNumberInput size="sm" step={0.1} testId="ctx-x" value={bounds.x} onCommit={(x) => onBox({ x })} /></label>
        <label className="context-field"><span>Y</span><CommitNumberInput size="sm" step={0.1} testId="ctx-y" value={bounds.y} onCommit={(y) => onBox({ y })} /></label>
        {single ? (
          <>
            <label className="context-field"><span>W</span><CommitNumberInput size="sm" step={0.1} testId="ctx-w" value={bounds.width} onCommit={setWidth} /></label>
            <Button
              variant="ghost"
              size="sm"
              active={locked}
              data-testid="ctx-lock"
              title={t('ctxbar.lockRatio')}
              aria-pressed={locked}
              icon={<Icon name="link" />}
              onClick={() => setLocked((value) => !value)}
            />
            <label className="context-field"><span>H</span><CommitNumberInput size="sm" step={0.1} testId="ctx-h" value={bounds.height} onCommit={setHeight} /></label>
            <label className="context-field"><span>∠</span><CommitNumberInput size="sm" step={1} testId="ctx-rotation" value={single.transform.rotation} onCommit={(value) => onRotation(single.id, value)} /></label>
          </>
        ) : null}
      </div>
      {single?.text ? (
        <div className="context-bar__group" data-testid="ctx-text-style">
          <Select
            size="sm"
            aria-label={t('text.font')}
            className="context-font"
            data-testid="ctx-font"
            value={single.text.fontPath}
            onChange={(event) => onTextStyle(single.id, { fontPath: event.target.value })}
          >
            {[...new Set([single.text.fontPath, ...fontPaths])].map((path) => (
              <option key={path} value={path}>{fontFileName(path)}</option>
            ))}
          </Select>
          <label className="context-field">
            <span>{t('text.size')}</span>
            <CommitNumberInput size="sm" step={1} testId="ctx-font-size" value={single.text.size} onCommit={(size) => size > 0 && onTextStyle(single.id, { size })} />
          </label>
          <label className="context-field">
            <span>{t('text.lineHeight')}</span>
            <CommitNumberInput size="sm" step={0.1} testId="ctx-line-height" value={single.text.lineHeight ?? 1.2} onCommit={(lineHeight) => lineHeight > 0 && onTextStyle(single.id, { lineHeight })} />
          </label>
        </div>
      ) : null}
      {kind === 'multi' ? (
        <div className="context-bar__group">
          <Select size="sm" aria-label={t('ctxbar.align')} data-testid="ctx-align" value="" onChange={(event) => runSelect(event.target.value)}>
            <option value="">{t('ctxbar.align')}</option>
            {ALIGN_ACTIONS.map((action) => <option key={action} value={action}>{t(`ctxbar.${action}`)}</option>)}
          </Select>
          <Select size="sm" aria-label={t('ctxbar.distribute')} data-testid="ctx-distribute" value="" disabled={objects.length < 3} onChange={(event) => runSelect(event.target.value)}>
            <option value="">{t('ctxbar.distribute')}</option>
            {DISTRIBUTE_ACTIONS.map((action) => <option key={action} value={action}>{t(`ctxbar.${action}`)}</option>)}
          </Select>
        </div>
      ) : null}
      <div className="context-bar__group">
        {itemsFor(kind).map((item) => {
          const blocked = item.disabled || objects.length < (item.minSelection ?? 1);
          if (item.icon && !item.disabled) {
            return (
              <IconButton
                key={item.key}
                size="sm"
                label={t(item.label)}
                disabled={blocked}
                data-testid={`ctx-${item.key}`}
                onClick={() => onAction(item.action)}
                icon={<Icon name={item.icon} />}
              />
            );
          }
          const button = (
            <Button
              key={item.key}
              variant="ghost"
              size="sm"
              disabled={blocked}
              data-testid={`ctx-${item.key}`}
              onClick={() => onAction(item.action)}
            >
              {t(item.label)}
            </Button>
          );
          return item.disabled ? <Tooltip key={item.key} label={t('ctxbar.notYet')}>{button}</Tooltip> : button;
        })}
      </div>
    </div>
  );
}
