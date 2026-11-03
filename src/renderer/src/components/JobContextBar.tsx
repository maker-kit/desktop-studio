import { useEffect, useState } from 'react';
import { MATERIAL_PRESETS } from '../../../core/material';
import { t } from '../../../shell/i18n';
import { formatNumber } from '../lib/format';
import { Button, NumberInput, Select } from './ui';

interface JobContextBarProps {
  materialId: string;
  thickness: number | undefined;
  onMaterial: (id: string) => void;
  onThickness: (value: number | undefined) => void;
  onProcessMode: () => void;
  dialect: 'standard' | 'xtool';
  onDialect: (dialect: 'standard' | 'xtool') => void;
}

// 右侧顶部常驻的加工上下文（R5）：模式 / 材料 / 厚度。选中与否都显示，值是工程属性。
export function JobContextBar({ materialId, thickness, onMaterial, onThickness, onProcessMode, dialect, onDialect }: JobContextBarProps) {
  const [draft, setDraft] = useState(thickness === undefined ? '' : formatNumber(thickness));
  useEffect(() => {
    setDraft(thickness === undefined ? '' : formatNumber(thickness));
  }, [thickness]);

  const commit = () => {
    const trimmed = draft.trim();
    const value = trimmed === '' ? undefined : Number(trimmed);
    if (value !== undefined && (!Number.isFinite(value) || value <= 0)) {
      setDraft(thickness === undefined ? '' : formatNumber(thickness));
      return;
    }
    if (value !== thickness) onThickness(value);
  };

  return (
    <div className="job-context" data-testid="job-context">
      <div className="job-context__row">
        <span>{t('job.mode')}</span>
        <Button variant="ghost" size="sm" data-testid="job-mode" onClick={onProcessMode}>
          {t('process.planar')}
        </Button>
      </div>
      <label className="job-context__row">
        <span>{t('material.label')}</span>
        <Select data-testid="job-material" value={materialId} onChange={(event) => onMaterial(event.target.value)}>
          {MATERIAL_PRESETS.map((preset) => (
            <option key={preset.id} value={preset.id}>{t(preset.name)}</option>
          ))}
        </Select>
      </label>
      <label className="job-context__row">
        <span>{t('job.thickness')}</span>
        <NumberInput
          size="sm"
          min="0"
          step="0.1"
          data-testid="job-thickness"
          value={draft}
          onValueChange={setDraft}
          onBlur={commit}
          onKeyDown={(event) => {
            if (event.key === 'Enter') {
              event.preventDefault();
              commit();
            }
          }}
        />
      </label>
      <label className="job-context__row">
        <span>{t('job.dialect')}</span>
        <Select data-testid="job-dialect" value={dialect} onChange={(event) => onDialect(event.target.value === 'xtool' ? 'xtool' : 'standard')}>
          <option value="standard">{t('job.dialectStandard')}</option>
          <option value="xtool">{t('job.dialectXtool')}</option>
        </Select>
      </label>
    </div>
  );
}
