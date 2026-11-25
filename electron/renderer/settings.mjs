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

function modelSettings({ settings, request, changed = () => {} }) {
  const agent = settings.agent || {};
  const baseUrl = el('input', { type: 'url', value: agent.baseUrl || '', placeholder: 'https://…/v1', autocomplete: 'off' });
  const apiKey = el('input', { type: 'password', autocomplete: 'off', placeholder: agent.hasApiKey ? '留空保留已保存 Key' : '加密保存在此设备' });
  const manual = el('input', { value: agent.model || '', placeholder: '模型 ID', autocomplete: 'off' });
  const selection = el('select', { 'aria-label': '模型选择' });
  const fallback = el('details', { hidden: true }, el('summary', {}, '手动填写备用'), field('模型 ID', manual));
  const status = notice(agent.connectionError || '填写连接后自动获取模型列表。'); status.setAttribute('role', 'status');
  let candidates = structuredClone(agent.candidates || []), selected = agent.automatic !== false ? 'auto' : agent.model || 'auto';
  let catalogBase = agent.baseUrl || '', timer, generation = 0, pending, closed = false, saving = false, lastProbe = '';
  const connection = () => JSON.stringify([baseUrl.value.trim(), apiKey.value]);
  const ready = () => { try { return Boolean(new URL(baseUrl.value.trim()).host && (apiKey.value || (agent.hasApiKey && baseUrl.value.trim() === agent.baseUrl))); } catch { return false; } };
  const renderSelection = () => {
    selection.replaceChildren(el('option', { value: 'auto' }, 'Auto'), ...candidates.map(c => el('option', { value: c.model }, c.model)));
    if (selected !== 'auto' && !candidates.some(c => c.model === selected)) selection.append(el('option', { value: selected }, selected));
    selection.value = selected;
  };
  selection.addEventListener('change', () => { selected = selection.value; });
  manual.addEventListener('input', () => {
    selected = manual.value.trim() || 'auto'; renderSelection();
  });
  const discover = async () => {
    clearTimeout(timer);
    if (!ready() || closed) return false;
    const probe = connection();
    if (pending?.probe === probe) return pending.promise;
    const ticket = ++generation;
    refresh.disabled = true; status.textContent = '正在获取模型列表…';
    const promise = (async () => {
      try {
        const result = await request('agent.models', { baseUrl: baseUrl.value.trim(), apiKey: apiKey.value });
        if (closed || ticket !== generation || connection() !== probe) return false;
        const retained = catalogBase === result.baseUrl ? candidates : [];
        candidates = [...result.candidates, ...retained.filter(c => !result.excludedModels.includes(c.model) && !result.candidates.some(n => n.model === c.model))];
        catalogBase = result.baseUrl; lastProbe = probe; fallback.hidden = true; renderSelection();
        const eligible = candidates.some(c => c.capabilities.includes('chat') && c.capabilities.includes('tools'));
        status.textContent = `已获取 ${result.candidates.length} 个模型` + (eligible ? '' : '；目录未声明可用于 Auto 的模型，可选择具体模型。');
        return true;
      } catch (error) {
        if (!closed && ticket === generation && connection() === probe) { status.textContent = error.message; fallback.hidden = false; }
        return false;
      } finally {
        if (ticket === generation) { pending = null; refresh.disabled = saving; }
      }
    })();
    pending = { probe, promise }; return promise;
  };
  const schedule = () => {
    clearTimeout(timer); generation++; pending = null; refresh.disabled = saving;
    if (ready()) timer = setTimeout(() => void discover(), 650);
  };
  baseUrl.addEventListener('input', schedule); apiKey.addEventListener('input', schedule);
  const refresh = button('获取模型列表', () => void discover(), '', { 'aria-label': '获取模型列表' });
  const save = button('保存', async () => {
    if (saving) return;
    saving = true; save.disabled = true; selection.disabled = true; baseUrl.disabled = true; apiKey.disabled = true; manual.disabled = true;
    try {
      if (ready() && lastProbe !== connection()) {
        const found = await discover();
        const unchanged = agent.configured && baseUrl.value.trim() === agent.baseUrl && !apiKey.value;
        if (!found && selected === 'auto' && !unchanged) return;
      }
      const result = await request('agent.configure', { baseUrl: baseUrl.value.trim(), apiKey: apiKey.value,
        model: selected === 'auto' ? '' : selected, automatic: selected === 'auto', candidates });
      settings.agent = result; apiKey.value = ''; changed(settings); saving = false; modal.close();
      const saved = el('div', { className: 'toast', role: 'status' }, '模型配置已保存 · 下次发送生效');
      document.querySelector('#notifications')?.append(saved); setTimeout(() => saved.remove(), 4000);
    } catch (error) { status.textContent = error.message; }
    finally { saving = false; save.disabled = false; selection.disabled = false; refresh.disabled = false; baseUrl.disabled = false; apiKey.disabled = false; manual.disabled = false; }
  }, 'primary');
  renderSelection();
  const modal = showDialog('AI 模型设置', el('div', { className: 'stack', 'data-model-settings': 'true' },
    field('Base URL', baseUrl), field('API Key', apiKey), refresh, field('当前选择', selection), fallback, status, save));
  const dispose = () => { closed = true; generation++; clearTimeout(timer); };
  modal.dialog.addEventListener('cavo-close-request', event => { if (saving) event.preventDefault(); else dispose(); });
  modal.dialog.addEventListener('cancel', event => { if (saving) event.preventDefault(); else dispose(); });
  const close = modal.close; modal.close = () => { dispose(); close(); };
  if (ready()) void discover();
  return modal;
}
