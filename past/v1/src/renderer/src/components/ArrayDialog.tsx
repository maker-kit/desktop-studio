import { useState, type FormEvent } from 'react';
import { t } from '../../../shell/i18n';
import type { RadialArrayParams, SquareArrayParams } from '../../../core/arrayUtils';
import { Button, Dialog, NumberInput, Switch, Tabs } from './ui';

export type ArrayKind = 'square' | 'radial';

interface ArrayDialogProps {
  onCancel: () => void;
  onApplySquare: (params: SquareArrayParams) => void;
  onApplyRadial: (params: RadialArrayParams) => void;
  initialKind?: ArrayKind;
}

export function ArrayDialog({ onCancel, onApplySquare, onApplyRadial, initialKind = 'square' }: ArrayDialogProps) {
  const [kind, setKind] = useState<ArrayKind>(initialKind);
  const [rows, setRows] = useState('2');
  const [cols, setCols] = useState('3');
  const [gapX, setGapX] = useState('40');
  const [gapY, setGapY] = useState('40');
  const [count, setCount] = useState('6');
  const [radius, setRadius] = useState('60');
  const [rotate, setRotate] = useState(false);

  const num = (value: string, fallback: number) => {
    const parsed = Number(value);
    return Number.isFinite(parsed) ? parsed : fallback;
  };

  const submit = (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    if (kind === 'square') {
      onApplySquare({
        rows: Math.max(1, Math.floor(num(rows, 1))),
        cols: Math.max(1, Math.floor(num(cols, 1))),
        gapX: num(gapX, 0),
        gapY: num(gapY, 0),
      });
    } else {
      onApplyRadial({
        count: Math.max(2, Math.floor(num(count, 2))),
        radius: Math.max(0, num(radius, 0)),
        rotateToCenter: rotate,
      });
    }
  };

  return (
    <div id="array-dialog">
      <Dialog
        labelledBy="array-dialog-title"
        onKeyDown={(event) => {
          if (event.key === 'Escape') {
            event.preventDefault();
            onCancel();
          }
        }}
      >
        <form className="dialog-form" onSubmit={submit}>
          <h3 id="array-dialog-title">{t('array.title')}</h3>
          <Tabs
            aria-label={t('array.title')}
            value={kind}
            onChange={(value) => setKind(value as ArrayKind)}
            items={[
              { value: 'square', label: t('array.square') },
              { value: 'radial', label: t('array.radial') },
            ]}
          />
          {kind === 'square' ? (
            <>
              <div className="field-grid two">
                <label className="field">
                  <span>{t('array.rows')}</span>
                  <NumberInput id="array-rows" min="1" step="1" value={rows} onValueChange={setRows} />
                </label>
                <label className="field">
                  <span>{t('array.cols')}</span>
                  <NumberInput id="array-cols" min="1" step="1" value={cols} onValueChange={setCols} />
                </label>
              </div>
              <div className="field-grid two">
                <label className="field">
                  <span>{t('array.gapX')}</span>
                  <NumberInput id="array-gap-x" step="1" value={gapX} onValueChange={setGapX} />
                </label>
                <label className="field">
                  <span>{t('array.gapY')}</span>
                  <NumberInput id="array-gap-y" step="1" value={gapY} onValueChange={setGapY} />
                </label>
              </div>
            </>
          ) : (
            <>
              <div className="field-grid two">
                <label className="field">
                  <span>{t('array.count')}</span>
                  <NumberInput id="array-count" min="2" step="1" value={count} onValueChange={setCount} />
                </label>
                <label className="field">
                  <span>{t('array.radius')}</span>
                  <NumberInput id="array-radius" min="0" step="1" value={radius} onValueChange={setRadius} />
                </label>
              </div>
              <Switch
                data-testid="array-rotate"
                checked={rotate}
                onChange={setRotate}
                label={t('array.rotate')}
              />
            </>
          )}
          <div className="ui-dialog__actions">
            <Button variant="ghost" onClick={onCancel}>{t('dialog.cancel')}</Button>
            <Button variant="primary" type="submit" data-testid="array-dialog-confirm">{t('array.apply')}</Button>
          </div>
        </form>
      </Dialog>
    </div>
  );
}
