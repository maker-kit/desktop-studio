import { useState, type FormEvent } from 'react';
import type { LaserMode } from '../../../core/types';
import type { MaterialTestParams } from '../../../core/materialTest';
import { t } from '../../../shell/i18n';
import { speedFromDisplay } from '../lib/units';
import { Button, Dialog, NumberInput, Select } from './ui';

interface MaterialTestDialogProps {
  onCancel: () => void;
  onApply: (params: MaterialTestParams) => void;
}

const MODES: Array<{ value: LaserMode; label: string }> = [
  { value: 'engrave-line', label: 'laser.tabLine' },
  { value: 'engrave', label: 'laser.tabFill' },
  { value: 'cut', label: 'laser.tabCut' },
];

// 材料测试网格（R6）。速度按 mm/s 输入（D1），提交时换成存储单位 mm/min。
export function MaterialTestDialog({ onCancel, onApply }: MaterialTestDialogProps) {
  const [mode, setMode] = useState<LaserMode>('engrave');
  const [values, setValues] = useState({
    powerMin: '20', powerMax: '80', cols: '4',
    speedMin: '10', speedMax: '50', rows: '3',
    cellSize: '10', gap: '4',
  });
  const set = (key: keyof typeof values) => (value: string) => setValues((current) => ({ ...current, [key]: value }));
  const num = (value: string, fallback: number) => {
    const parsed = Number(value);
    return Number.isFinite(parsed) ? parsed : fallback;
  };

  const submit = (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    onApply({
      mode,
      powerMin: num(values.powerMin, 20),
      powerMax: num(values.powerMax, 80),
      cols: Math.max(1, Math.min(10, Math.floor(num(values.cols, 4)))),
      speedMin: speedFromDisplay(num(values.speedMin, 10)),
      speedMax: speedFromDisplay(num(values.speedMax, 50)),
      rows: Math.max(1, Math.min(10, Math.floor(num(values.rows, 3)))),
      cellSize: Math.max(2, num(values.cellSize, 10)),
      gap: Math.max(0, num(values.gap, 4)),
      origin: { x: 10, y: 10 },
    });
  };

  const field = (key: keyof typeof values, label: string, testId: string) => (
    <label className="field">
      <span>{t(label)}</span>
      <NumberInput data-testid={testId} value={values[key]} onValueChange={set(key)} />
    </label>
  );

  return (
    <div data-testid="material-test-dialog">
      <Dialog
        labelledBy="material-test-title"
        onKeyDown={(event) => {
          if (event.key === 'Escape') {
            event.preventDefault();
            onCancel();
          }
        }}
      >
        <form className="dialog-form" onSubmit={submit}>
          <h3 id="material-test-title">{t('apps.materialTest')}</h3>
          <label className="field">
            <span>{t('laser.mode')}</span>
            <Select value={mode} data-testid="mt-mode" onChange={(event) => setMode(event.target.value as LaserMode)}>
              {MODES.map((item) => <option key={item.value} value={item.value}>{t(item.label)}</option>)}
            </Select>
          </label>
          <div className="field-grid three">
            {field('powerMin', 'materialTest.powerMin', 'mt-power-min')}
            {field('powerMax', 'materialTest.powerMax', 'mt-power-max')}
            {field('cols', 'materialTest.cols', 'mt-cols')}
          </div>
          <div className="field-grid three">
            {field('speedMin', 'materialTest.speedMin', 'mt-speed-min')}
            {field('speedMax', 'materialTest.speedMax', 'mt-speed-max')}
            {field('rows', 'materialTest.rows', 'mt-rows')}
          </div>
          <div className="field-grid two">
            {field('cellSize', 'materialTest.cellSize', 'mt-cell')}
            {field('gap', 'materialTest.gap', 'mt-gap')}
          </div>
          <div className="ui-dialog__actions">
            <Button variant="ghost" onClick={onCancel}>{t('dialog.cancel')}</Button>
            <Button variant="primary" type="submit" data-testid="mt-apply">{t('materialTest.insert')}</Button>
          </div>
        </form>
      </Dialog>
    </div>
  );
}
