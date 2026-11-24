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
      button(['AI 模型', settings.agent?.automatic !== false ? 'Auto' : settings.agent.model], () => { close(); modelSettings({ settings, request, changed, onError }); }, '', { 'aria-label': 'AI 模型设置' }),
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
  const model = el('input', { value: agent.model || '', placeholder: '手动添加模型 ID', autocomplete: 'off' });
  const apiKey = el('input', { type: 'password', autocomplete: 'off', placeholder: agent.hasApiKey ? '留空保留本次连接的 Key' : '仅保存在当前应用内存' });
  const context = el('input', { type: 'number', value: agent.candidates?.find(c => c.model === agent.model)?.context_profile?.effective_context_tokens || 131072, min: 16384, max: 131072 });
  const candidates = structuredClone(agent.candidates || []);
  const selection = el('select', { 'aria-label': '模型选择' }, el('option', { value: 'auto' }, 'Auto'),
    candidates.map(c => el('option', { value: c.model }, c.model)), el('option', { value: 'manual' }, '手动填写…'));
  if (agent.model && !candidates.some(c => c.model === agent.model)) selection.append(el('option', { value: agent.model }, agent.model));
  selection.value = agent.automatic !== false ? 'auto' : agent.model || 'manual';
  selection.addEventListener('change', () => {
    if (selection.value === 'auto' || selection.value === 'manual') return;
    model.value = selection.value;
    context.value = candidates.find(c => c.model === selection.value)?.context_profile?.effective_context_tokens || 131072;
  });
  let manualEdited = false;
  model.addEventListener('input', () => { manualEdited = true; if (selection.value !== 'auto') selection.value = 'manual'; });
  const pool = el('div', { className: 'model-candidates' });
  const enabled = new Set(candidates.map(c => c.model));
  const renderCandidates = () => pool.replaceChildren(...candidates.map(c => {
    const check = el('input', { type: 'checkbox', checked: enabled.has(c.model), 'aria-label': `Auto 候选 ${c.model}` });
    check.addEventListener('change', () => check.checked ? enabled.add(c.model) : enabled.delete(c.model));
    return el('label', { className: 'model-candidate' }, check, el('span', {}, c.model), el('small', {}, c.capabilities.join(' · ') || '能力未声明'));
  }));
  renderCandidates();
  const status = notice('Auto 仅使用已声明支持 chat + tools 的候选。Key 关闭应用后需重新填写；保存不连接模型。');
  const save = button('连接模型', async () => {
    save.disabled = true;
    try {
      const id = model.value.trim();
      const next = candidates.filter(c => enabled.has(c.model));
      const selected = selection.value === 'manual' ? id : selection.value;
      if (id && manualEdited) {
        const existing = next.find(c => c.model === id);
        const declared = { model: id, priority: existing?.priority ?? 100, source: 'settings',
          capabilities: [...new Set([...(existing?.capabilities || []), 'chat', 'tools'])],
          context_profile: { effective_context_tokens: Number(context.value) } };
        if (existing) Object.assign(existing, declared); else next.push(declared);
      } else if (id && selected === id) {
        const existing = next.find(c => c.model === id);
        if (existing) existing.context_profile = { effective_context_tokens: Number(context.value) };
      }
      const result = await request('agent.configure', { baseUrl: baseUrl.value, apiKey: apiKey.value,
        model: selected === 'auto' ? '' : selected, automatic: selected === 'auto', candidates: next });
      apiKey.value = ''; settings.agent = result; status.textContent = '连接配置已保存 · 下次发送生效。'; changed(settings);
    } catch (error) { status.textContent = error.message; }
    finally { save.disabled = false; }
  }, 'primary');
  return showDialog('AI 模型设置', el('div', { className: 'stack' }, field('Base URL', baseUrl), field('当前选择', selection),
    field('模型', model), notice('手动添加的 ID 由你确认支持对话和工具调用；未知能力不会从模型名称推测。'),
    field('API Key', apiKey), field('手动模型上下文窗口 · 最大 128K', context),
    el('details', {}, el('summary', {}, 'Auto 候选'), pool), status, save));
}
