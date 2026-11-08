import { Component, StrictMode, type ReactNode } from 'react';
import { createRoot } from 'react-dom/client';
import '../../styles.css';
import './components/ui/ui.css';
import { Shell } from './Shell';
import { initI18n, t } from '../../shell/i18n';
import { initTheme } from '../../shell/theme';
import { loadPreference } from '../../shell/preference';
import { setCorePlatform } from '../../core/platform';
import { RendererPlatform } from './platform/RendererPlatform';

// 核的平台能力注入——必须在任何导入/CAM 调用前。
setCorePlatform(new RendererPlatform());

interface ErrorState {
  message: string | null;
}

class ErrorBoundary extends Component<{ children: ReactNode }, ErrorState> {
  state: ErrorState = { message: null };

  static getDerivedStateFromError(error: unknown): ErrorState {
    return { message: error instanceof Error ? error.stack ?? error.message : String(error) };
  }

  componentDidCatch(error: unknown): void {
    console.error(error);
  }

  render(): ReactNode {
    if (this.state.message === null) return this.props.children;
    return (
      <div className="fatal">
        <h1>{t('app.fatalTitle')}</h1>
        <pre>{this.state.message}</pre>
      </div>
    );
  }
}

const preference = loadPreference();
initI18n(preference.lang);
initTheme();

const host = document.getElementById('app');
if (!host) throw new Error('App root missing');

createRoot(host).render(
  <StrictMode>
    <ErrorBoundary>
      <Shell />
    </ErrorBoundary>
  </StrictMode>,
);
