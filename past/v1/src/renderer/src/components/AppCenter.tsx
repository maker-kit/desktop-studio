import { useState } from 'react';
import { t } from '../../../shell/i18n';
import { loadRecentApps, saveRecentApps } from '../../../shell/preference';
import { APPS, filterApps, pushRecent, type AppEntry, type AppGroup } from '../lib/appRegistry';
import { Icon } from '../lib/icons';
import { Drawer, TextInput } from './ui';

interface AppCenterProps {
  onClose: () => void;
  onRun: (action: string) => void;
}

const GROUPS: AppGroup[] = ['efficiency', 'generator'];

// 应用中心（R11）：低频工具的统一容器，避免继续塞进属性面板。
export function AppCenter({ onClose, onRun }: AppCenterProps) {
  const [query, setQuery] = useState('');
  const [recent, setRecent] = useState<string[]>(() => loadRecentApps());
  const visible = filterApps(APPS, query, (entry) => t(entry.label));

  const run = (entry: AppEntry) => {
    if (entry.disabled) return;
    const next = pushRecent(recent, entry.key);
    setRecent(next);
    saveRecentApps(next);
    onRun(entry.action);
  };

  const card = (entry: AppEntry) => (
    <button
      key={entry.key}
      type="button"
      className="app-card"
      data-testid={`app-${entry.key}`}
      disabled={entry.disabled}
      onClick={() => run(entry)}
    >
      <Icon name={entry.icon} />
      <span className="app-card__name">{t(entry.label)}</span>
      <span className="app-card__desc">{entry.disabled ? t('ctxbar.notYet') : t(entry.desc)}</span>
    </button>
  );

  const recentEntries = recent
    .map((key) => APPS.find((entry) => entry.key === key))
    .filter((entry): entry is AppEntry => Boolean(entry) && visible.includes(entry as AppEntry));

  return (
    <Drawer title={t('apps.title')} closeLabel={t('dialog.cancel')} onClose={onClose} data-testid="app-center">
      <TextInput
        data-testid="app-search"
        placeholder={t('apps.search')}
        value={query}
        onChange={(event) => setQuery(event.target.value)}
      />
      {recentEntries.length > 0 ? (
        <div className="app-group" data-testid="app-recent">
          <h4>{t('apps.recent')}</h4>
          <div className="app-grid">{recentEntries.map(card)}</div>
        </div>
      ) : null}
      {GROUPS.map((group) => {
        const entries = visible.filter((entry) => entry.group === group);
        if (entries.length === 0) return null;
        return (
          <div className="app-group" key={group}>
            <h4>{t(`apps.group.${group}`)}</h4>
            <div className="app-grid">{entries.map(card)}</div>
          </div>
        );
      })}
    </Drawer>
  );
}
