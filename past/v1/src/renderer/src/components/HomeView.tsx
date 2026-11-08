import { useCallback, useEffect, useState } from 'react';
import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { Button } from './ui';

interface HomeViewProps {
  onNew: () => void;
  onOpenDialog: () => void;
  onOpenPath: (filePath: string) => void;
}

function formatTime(iso: string): string {
  const date = new Date(iso);
  return Number.isNaN(date.getTime()) ? '' : date.toLocaleString();
}

// 首页（R12）：新建 / 打开 / 最近打开。云内容入口（案例库、我的空间等）不在本期。
export function HomeView({ onNew, onOpenDialog, onOpenPath }: HomeViewProps) {
  const [recent, setRecent] = useState<CavoRecentEntry[]>([]);
  const [message, setMessage] = useState<string | null>(null);

  const refresh = useCallback(() => {
    void window.cavoNative?.recentList?.().then(setRecent).catch(() => setRecent([]));
  }, []);
  useEffect(refresh, [refresh]);

  const openEntry = (entry: CavoRecentEntry) => {
    if (!entry.exists) {
      setMessage(t('home.missing', { name: entry.name }));
      void window.cavoNative?.recentRemove?.(entry.path).then(refresh);
      return;
    }
    onOpenPath(entry.path);
  };

  return (
    <div className="home" data-testid="home">
      <header className="home-head">
        <div className="brand">
          <span className="brand-mark">C</span>
          <span className="brand-name">Cavo</span>
        </div>
        <div className="home-actions">
          <Button variant="ghost" data-testid="home-open" onClick={onOpenDialog} icon={<Icon name="folder" />}>
            {t('home.open')}
          </Button>
          <Button variant="primary" data-testid="home-new" onClick={onNew} icon={<Icon name="plus" />}>
            {t('home.new')}
          </Button>
        </div>
      </header>
      <main className="home-body">
        <h2>{t('home.recent')}</h2>
        {message ? <p className="home-message" data-testid="home-message">{message}</p> : null}
        {recent.length === 0 ? (
          <p className="home-empty">{t('home.empty')}</p>
        ) : (
          <ul className="home-recent" data-testid="home-recent">
            {recent.map((entry) => (
              <li key={entry.path}>
                <button
                  type="button"
                  className={`home-recent__item${entry.exists ? '' : ' is-missing'}`}
                  data-testid="home-recent-item"
                  title={entry.path}
                  onClick={() => openEntry(entry)}
                >
                  <strong>{entry.name}</strong>
                  <span>{entry.path}</span>
                  <span>{formatTime(entry.openedAt)}</span>
                </button>
              </li>
            ))}
          </ul>
        )}
      </main>
    </div>
  );
}
