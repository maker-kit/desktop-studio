import { el, field, button, showDialog, notice } from './dom.mjs';
import { palettes } from './themes.mjs';

export function settingsDialog({ settings, request, changed, onError }) {
  const content = el('div', { className: 'stack' });
  const dark = el('input', { type: 'checkbox', checked: settings.dark });
  const swatches = el('div', { className: 'theme-grid' });
  const update = async patch => { try { const result = await request('settings.update', patch); Object.assign(settings, result); changed(settings); renderThemes(); } catch (error) { onError(error); } };
  const renderThemes = () => {
    const key = dark.checked ? 'darkTheme' : 'lightTheme';
    swatches.replaceChildren(...Object.entries(palettes).map(([id, palette]) => button([
      el('span', { className: 'theme-dot', style: `background:${palette.fill || palette.button}` }), palette.name
    ], () => update({ [key]: id }), `theme-swatch${settings[key] === id ? ' selected' : ''}`)));
  };
  dark.addEventListener('change', () => update({ dark: dark.checked })); renderThemes();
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
  content.append(el('h3', {}, '外观'), field('深色模式', dark), swatches, el('h3', {}, 'AI 连接'),
    field('Base URL', baseUrl), field('模型', model), field('API Key', apiKey), field('上下文窗口 · 最大 128K', context), status, save);
  return showDialog('设置', content);
}
