import { useEffect, useState } from 'react';
import type { LaserAttr, LaserMode } from '../../../core/types';
import { clampPower, lineInterval } from '../../../core/laserLimits';
import { speedFromDisplay, speedToDisplay } from '../lib/units';
import { t } from '../../../shell/i18n';
import { formatNumber } from '../lib/format';
import type { LaserScope } from '../ui-types';
import { Button, NumberInput, Select, Switch, Tabs } from './ui';

interface LaserPanelProps {
  scope: LaserScope;
  attr: LaserAttr;
  onApply: (attr: LaserAttr) => void;
  /** 打开材料测试网格（R6）。 */
  onGridTest?: () => void;
}

interface Draft {
  power: string;
  speed: string;
  repeat: string;
  depth: string;
  grayscale: string;
  kerf: string;
  zOffset: string;
  overcut: string;
  airAssist: boolean;
  resumeFromBreak: boolean;
  scanMode: 'bi' | 'uni';
  rasterLineInterval: string;
}

type NumericKey = 'power' | 'speed' | 'repeat' | 'depth' | 'grayscale' | 'kerf' | 'zOffset' | 'overcut' | 'rasterLineInterval';

function toDraft(attr: LaserAttr): Draft {
  return {
    power: formatNumber(attr.power),
    speed: formatNumber(speedToDisplay(attr.speed)),
    repeat: formatNumber(attr.repeat),
    depth: formatNumber(attr.depth ?? 0),
    grayscale: formatNumber(attr.grayscale ?? 100),
    kerf: formatNumber(attr.kerf ?? 0),
    zOffset: formatNumber(attr.zOffset ?? 0),
    overcut: formatNumber(attr.overcut ?? 0),
    airAssist: attr.airAssist ?? true,
    resumeFromBreak: attr.resumeFromBreak ?? false,
    scanMode: attr.scanMode ?? 'bi',
    rasterLineInterval: formatNumber(lineInterval(attr)),
  };
}

function signature(attr: LaserAttr): string {
  const draft = toDraft(attr);
  return [attr.mode, draft.power, draft.speed, draft.repeat, draft.depth, draft.grayscale, draft.kerf, draft.zOffset, draft.overcut, draft.airAssist, draft.resumeFromBreak, draft.scanMode, draft.rasterLineInterval].join('|');
}

function build(draft: Draft, attr: LaserAttr, mode: LaserMode): LaserAttr {
  const read = (value: string, fallback: number): number => {
    const parsed = Number(value);
    return Number.isFinite(parsed) ? parsed : fallback;
  };
  return {
    ...attr,
    mode,
    power: clampPower(read(draft.power, attr.power)),
    // 未改动的显示值保持原存储值，避免 mm/s 取整把 2500 悄悄改成 2502。
    speed: draft.speed === formatNumber(speedToDisplay(attr.speed))
      ? attr.speed
      : Math.max(1, speedFromDisplay(read(draft.speed, speedToDisplay(attr.speed)))),
    repeat: Math.max(1, Math.round(read(draft.repeat, attr.repeat))),
    depth: Math.max(0, read(draft.depth, attr.depth ?? 0)),
    grayscale: Math.min(100, Math.max(0, read(draft.grayscale, attr.grayscale ?? 100))),
    kerf: Math.max(0, read(draft.kerf, attr.kerf ?? 0)),
    zOffset: read(draft.zOffset, attr.zOffset ?? 0),
    overcut: Math.max(0, read(draft.overcut, attr.overcut ?? 0)),
    airAssist: draft.airAssist,
    resumeFromBreak: draft.resumeFromBreak,
    scanMode: draft.scanMode,
    // 未改动的默认值保持未设置：换模式时跟随该模式的默认行距（旧工程行为不变）。
    rasterLineInterval: draft.rasterLineInterval === formatNumber(lineInterval(attr))
      ? attr.rasterLineInterval
      : Math.max(0.05, read(draft.rasterLineInterval, lineInterval(attr))),
  };
}

function sameLaser(a: LaserAttr, b: LaserAttr): boolean {
  return a.mode === b.mode
    && a.power === b.power
    && a.speed === b.speed
    && a.repeat === b.repeat
    && (a.depth ?? 0) === (b.depth ?? 0)
    && (a.grayscale ?? 100) === (b.grayscale ?? 100)
    && (a.kerf ?? 0) === (b.kerf ?? 0)
    && (a.zOffset ?? 0) === (b.zOffset ?? 0)
    && (a.overcut ?? 0) === (b.overcut ?? 0)
    && (a.airAssist ?? true) === (b.airAssist ?? true)
    && (a.resumeFromBreak ?? false) === (b.resumeFromBreak ?? false)
    && (a.scanMode ?? 'bi') === (b.scanMode ?? 'bi')
    && a.rasterLineInterval === b.rasterLineInterval
    && a.ditherMode === b.ditherMode;
}

export function LaserPanel({ scope, attr, onApply, onGridTest }: LaserPanelProps) {
  const [draft, setDraft] = useState<Draft>(() => toDraft(attr));
  const sig = signature(attr);
  useEffect(() => {
    setDraft(toDraft(attr));
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [sig]);

  const mode = attr.mode;
  const fill = mode === 'engrave' || mode === 'depth';

  const commit = (nextDraft: Draft, modeOverride?: LaserMode) => {
    const nextMode = modeOverride ?? mode;
    const next = build(nextDraft, attr, nextMode);
    if (!modeOverride && sameLaser(next, attr)) return;
    onApply(next);
  };

  const commitDraft = (patch: Partial<Draft>, modeOverride?: LaserMode) => {
    const nextDraft = { ...draft, ...patch };
    setDraft(nextDraft);
    commit(nextDraft, modeOverride);
  };

  const field = (label: string, name: NumericKey, step = 1) => (
    <label className="field">
      <span>{label}</span>
      <NumberInput
        step={step}
        value={draft[name]}
        onValueChange={(value) => setDraft({ ...draft, [name]: value })}
        onBlur={() => commit(draft)}
        onKeyDown={(event) => {
          if (event.key === 'Enter') {
            event.preventDefault();
            commit(draft);
          }
        }}
      />
    </label>
  );

  return (
    <div className="laser-panel" data-scope={scope}>
      <Tabs
        aria-label={t('selection.laser')}
        value={fill ? 'engrave' : mode}
        onChange={(value) => commit(draft, value as LaserMode)}
        items={[
          { value: 'engrave-line', label: t('laser.tabLine') },
          { value: 'engrave', label: t('laser.tabFill') },
          { value: 'raster', label: t('laser.tabRaster') },
          { value: 'cut', label: t('laser.tabCut') },
        ]}
      />
      {fill ? (
        <Switch
          checked={mode === 'depth'}
          label={t('laser.depth25')}
          onChange={(checked) => commit(draft, checked ? 'depth' : 'engrave')}
        />
      ) : null}
      {onGridTest ? (
        <Button variant="secondary" block data-testid="grid-test" onClick={onGridTest}>
          {t('materialTest.open')}
        </Button>
      ) : null}
      <div className="field-grid two">
        {field(t('laser.power'), 'power')}
        {field(t('laser.speed'), 'speed', 1)}
      </div>
      <div className="field-grid two">
        {field(t('laser.repeat'), 'repeat')}
        {field(t('laser.zOffset'), 'zOffset', 0.1)}
      </div>
      {mode === 'cut' ? (
        <div className="field-grid two">
          {field(t('laser.kerf'), 'kerf', 0.05)}
          {field(t('laser.overcut'), 'overcut', 0.1)}
        </div>
      ) : null}
      {fill ? (
        <>
          <div className="field-grid two">
            {field(t('laser.depth'), 'depth', 0.1)}
            {field(t('laser.grayPower'), 'grayscale', 5)}
          </div>
          {field(t('laser.density'), 'rasterLineInterval', 0.05)}
          <label className="field">
            <span>{t('laser.scanMode')}</span>
            <Select
              value={draft.scanMode}
              onChange={(event) => commitDraft({ scanMode: event.target.value === 'uni' ? 'uni' : 'bi' })}
            >
              <option value="bi">{t('laser.scanBi')}</option>
              <option value="uni">{t('laser.scanUni')}</option>
            </Select>
          </label>
        </>
      ) : null}
      {mode === 'engrave-line' ? field(t('laser.grayPower'), 'grayscale', 5) : null}
      {mode === 'raster' ? (
        <>
          <label className="field">
            <span>{t('laser.imageMode')}</span>
            <Select
              data-testid="laser-image-mode"
              value={attr.ditherMode ?? 'grayscale'}
              onChange={(event) => onApply({
                ...build(draft, attr, mode),
                ditherMode: event.target.value === 'jarvis' ? 'jarvis' : undefined,
              })}
            >
              <option value="grayscale">{t('laser.imageModeGray')}</option>
              <option value="jarvis">Jarvis</option>
            </Select>
          </label>
          {field(t('laser.density'), 'rasterLineInterval', 0.05)}
          <label className="field">
            <span>{t('laser.scanMode')}</span>
            <Select
              value={draft.scanMode}
              onChange={(event) => commitDraft({ scanMode: event.target.value === 'uni' ? 'uni' : 'bi' })}
            >
              <option value="bi">{t('laser.scanBi')}</option>
              <option value="uni">{t('laser.scanUni')}</option>
            </Select>
          </label>
        </>
      ) : null}
      <Switch
        checked={draft.airAssist}
        label={t('laser.airAssist')}
        onChange={(checked) => commitDraft({ airAssist: checked })}
      />
      <Switch
        checked={draft.resumeFromBreak}
        label={t('laser.resume')}
        onChange={(checked) => commitDraft({ resumeFromBreak: checked })}
      />
      <Button variant="primary" block className="section-action" onClick={() => commit(draft)}>
        {scope === 'object' ? t('laser.applyToObject') : t('laser.applyToLayer')}
      </Button>
    </div>
  );
}
