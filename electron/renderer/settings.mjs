import { el, field, button, showDialog, notice, icon } from './dom.mjs';
import { palettes } from './themes.mjs';

export function settingsDialog({ settings, request, changed, onError }) {
  const existing = document.querySelector('.settings-popover');
  if (existing) { existing.dispatchEvent(new Event('cavo-dismiss')); return; }
  const popover = el('section', { className: 'settings-popover', role: 'dialog', 'aria-label': '设置' });
  const close = () => { popover.remove(); document.removeEventListener('pointerdown', outside); document.removeEventListener('keydown', keyboard); };
  const outside = event => { if (!popover.contains(event.target) && !event.target.closest('[aria-label="设置"]')) close(); };
  const keyboard = event => { if (event.key === 'Escape') { close(); document.querySelector('.rail [aria-label="设置"]')?.focus(); } };
  const update = async patch => { try { Object.assign(settings, await request('settings.update', patch)); changed(settings); render(); } catch (error) { onError(error); } };
  const render = () => {
    const select = key => {
      const input = el('select', { 'aria-label': key === 'lightTheme' ? '浅色主题' : '深色主题' }, Object.entries(palettes).map(([id, palette]) => el('option', { value: id }, palette.name)));
      input.value = settings[key]; input.addEventListener('change', () => update({ [key]: input.value })); return input;
    };
    popover.replaceChildren(el('header', {}, el('strong', {}, '设置'), button(icon('close'), close, 'icon-button', { 'aria-label': '关闭设置' })),
      button(['AI 模型', settings.agent?.model || '未配置'], () => { close(); modelSettings({ settings, request, changed, onError }); }, '', { 'aria-label': 'AI 模型设置' }),
      el('div', { className: 'settings-mode' }, button('Light', () => update({ dark: false }), settings.dark ? '' : 'active', { 'aria-pressed': String(!settings.dark) }),
        button('Dark', () => update({ dark: true }), settings.dark ? 'active' : '', { 'aria-pressed': String(settings.dark) })),
      field('Light 主题', select('lightTheme')), field('Dark 主题', select('darkTheme')));
  };
  popover.addEventListener('cavo-dismiss', close);
  render(); document.body.append(popover); document.addEventListener('pointerdown', outside); document.addEventListener('keydown', keyboard);
}

function modelSettings({ settings, request, changed }) {
  const agent = settings.agent || {};
  const baseUrl = el('input', { type: 'url', value: agent.baseUrl || '', placeholder: 'https://…/v1', autocomplete: 'off' });
  const model = el('input', { value: agent.model || '', placeholder: '模型 ID', autocomplete: 'off' });
  const apiKey = el('input', { type: 'password', autocomplete: 'off', placeholder: '仅保存在当前应用内存' });
  const context = el('input', { type: 'number', value: 131072, min: 16384, max: 131072 });
  const status = notice('API Key 关闭应用后需重新填写。');
  const save = button('连接模型', async () => {
    save.disabled = true;
    try {
      const result = await request('agent.configure', { baseUrl: baseUrl.value, apiKey: apiKey.value, model: model.value,
        automatic: false, candidates: model.value.trim() ? [{ model: model.value.trim(), priority: 100, capabilities: ['chat', 'tools'], context_profile: { effective_context_tokens: Number(context.value) } }] : [] });
      apiKey.value = ''; settings.agent = result; status.textContent = '连接配置已保存，可返回当前对话发送。'; changed(settings);
    } catch (error) { status.textContent = error.message; }
    finally { save.disabled = false; }
  }, 'primary');
  return showDialog('AI 模型设置', el('div', { className: 'stack' }, field('Base URL', baseUrl), field('模型', model), field('API Key', apiKey), field('上下文窗口 · 最大 128K', context), status, save));
}
