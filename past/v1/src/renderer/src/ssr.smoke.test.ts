import { createElement } from 'react';
import { renderToString } from 'react-dom/server';
import { describe, expect, it } from 'vitest';
import { App } from './App';
import { initI18n } from '../../shell/i18n';

describe('renderer smoke', () => {
  it('renders the app shell without throwing', () => {
    initI18n('en');
    const html = renderToString(createElement(App));
    expect(html).toContain('data-testid="viewport"');
    expect(html).toContain('data-testid="inspector-title"');
    expect(html).toContain('Nothing selected');
    expect(html).toContain('data-testid="toolbar-save"');
  });
});
