import { beforeAll, describe, expect, it } from 'vitest';
import { changeLanguage, currentLanguage, initI18n, t } from './index';

beforeAll(() => {
  initI18n('en');
});

describe('i18n key lookup', () => {
  it('resolves keys from the English pack', () => {
    expect(t('toolbar.open')).toBe('Open');
    expect(t('stage.nothingSelected')).toBe('Nothing selected');
  });

  it('switches languages at runtime', async () => {
    await changeLanguage('zh');
    expect(currentLanguage()).toBe('zh');
    expect(t('toolbar.open')).toBe('打开');
    expect(t('status.selected', { count: 3 })).toBe('已选 3');
  });

  it('interpolates variables', async () => {
    await changeLanguage('en');
    expect(t('toast.opened', { name: 'design.cavo' })).toBe('Opened design.cavo');
    expect(t('status.objectsMany', { count: 12 })).toBe('12 objects');
  });

  it('falls back to English for unsupported languages', async () => {
    await changeLanguage('fr');
    expect(t('toolbar.open')).toBe('Open');
  });

  it('returns the key itself when no translation exists', async () => {
    await changeLanguage('en');
    expect(t('missing.key')).toBe('missing.key');
  });
});
