import { useState, type FormEvent } from 'react';
import { t } from '../../../shell/i18n';
import type { SquareArrayParams } from '../../../core/arrayUtils';
import { Button, Dialog, NumberInput, Tooltip } from './ui';

export type ProcessMode = 'planar' | 'batch';

interface ProcessModeDialogProps {
  onCancel: () => void;
  /** 平面：沿用现状 CAM，仅关闭对话框。 */
  onPlanar: () => void;
  /** 批量：按阵列复制选中对象，整体产出多份加工。 */
  onBatch: (params: SquareArrayParams) => void;
}

// 依赖硬件附件的模式：本期占位置灰，真机行为留 iot。
const DISABLED_MODES: Array<{ key: string; label: string }> = [
  { key: 'roller', label: 'process.roller' },
  { key: 'chuck', label: 'process.chuck' },
  { key: 'knifeStrip', label: 'process.knifeStrip' },
];

export function ProcessModeDialog({ onCancel, onPlanar, onBatch }: ProcessModeDialogProps) {
  const [mode, setMode] = useState<ProcessMode>('planar');
  const [rows, setRows] = useState('2');
  const [cols, setCols] = useState('2');
  const [gapX, setGapX] = useState('60');
  const [gapY, setGapY] = useState('60');

  const num = (value: string, fallback: number) => {
    const parsed = Number(value);
    return Number.isFinite(parsed) ? parsed : fallback;
  };

  const submit = (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    if (mode === 'planar') {
      onPlanar();
      return;
    }
    onBatch({
      rows: Math.max(1, Math.floor(num(rows, 1))),
      cols: Math.max(1, Math.floor(num(cols, 1))),
      gapX: num(gapX, 0),
      gapY: num(gapY, 0),
    });
  };

  return (
    <div id="process-mode-dialog">
      <Dialog
        labelledBy="process-mode-title"
        onKeyDown={(event) => {
          if (event.key === 'Escape') {
            event.preventDefault();
            onCancel();
          }
        }}
      >
        <form className="dialog-form" onSubmit={submit}>
          <h3 id="process-mode-title">{t('process.title')}</h3>
          <div className="process-mode-list">
            <label className="process-mode-option">
              <input type="radio" name="process-mode" value="planar" checked={mode === 'planar'} onChange={() => setMode('planar')} data-testid="process-planar" />
              <span>{t('process.planar')}</span>
            </label>
            <label className="process-mode-option">
              <input type="radio" name="process-mode" value="batch" checked={mode === 'batch'} onChange={() => setMode('batch')} data-testid="process-batch" />
              <span>{t('process.batch')}</span>
            </label>
            {DISABLED_MODES.map((item) => (
              <Tooltip key={item.key} label={t('process.needsAttachment')}>
                <label className="process-mode-option is-disabled">
                  <input type="radio" name="process-mode" disabled data-testid={`process-${item.key}`} />
                  <span>{t(item.label)}</span>
                </label>
              </Tooltip>
            ))}
          </div>
          {mode === 'batch' ? (
            <>
              <div className="field-grid two">
                <label className="field">
                  <span>{t('array.rows')}</span>
                  <NumberInput id="process-rows" min="1" step="1" value={rows} onValueChange={setRows} />
                </label>
                <label className="field">
                  <span>{t('array.cols')}</span>
                  <NumberInput id="process-cols" min="1" step="1" value={cols} onValueChange={setCols} />
                </label>
              </div>
              <div className="field-grid two">
                <label className="field">
                  <span>{t('array.gapX')}</span>
                  <NumberInput id="process-gap-x" step="1" value={gapX} onValueChange={setGapX} />
                </label>
                <label className="field">
                  <span>{t('array.gapY')}</span>
                  <NumberInput id="process-gap-y" step="1" value={gapY} onValueChange={setGapY} />
                </label>
              </div>
            </>
          ) : null}
          <div className="ui-dialog__actions">
            <Button variant="ghost" onClick={onCancel}>{t('dialog.cancel')}</Button>
            <Button variant="primary" type="submit" data-testid="process-confirm">{t('process.apply')}</Button>
          </div>
        </form>
      </Dialog>
    </div>
  );
}
