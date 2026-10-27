import './styles.css';
import { App } from './shell/ui';
import { initTheme } from './shell/theme';
import { initI18n, t } from './shell/i18n';
import { loadPreference } from './shell/preference';

const preference = loadPreference();
initI18n(preference.lang);
initTheme();

const host = document.querySelector<HTMLElement>('#app');
if (!host) throw new Error('App root missing');

const app = new App();
app.start(host).catch((error) => {
  console.error(error);
  const message = error instanceof Error ? error.stack ?? error.message : String(error);
  host.innerHTML = `<div class="fatal"><h1>${t('app.fatalTitle')}</h1><pre>${message.replace(/[&<>]/g, (character) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' }[character] ?? character))}</pre></div>`;
});
