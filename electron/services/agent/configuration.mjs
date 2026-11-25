import { createHash } from 'node:crypto';

export function fault(code, message, details) {
  return Object.assign(new Error(message), { code, details });
}

export function trustedEndpoint(value) {
  let url;
  try { url = new URL(String(value).trim()); } catch { throw fault('invalid_arguments', '请输入有效的服务地址'); }
  if (url.username || url.password || url.search || url.hash) throw fault('invalid_arguments', '服务地址不能包含凭据或查询参数');
  const host = url.hostname.replace(/^\[|\]$/g, '').toLowerCase();
  const parts = host.split('.').map(Number);
  const ipv4 = parts.length === 4 && parts.every((n, i) => Number.isInteger(n) && n >= 0 && n <= 255 && String(n) === host.split('.')[i]);
  const local = host === 'localhost' || host === '::1' || host.endsWith('.local') || (ipv4 &&
    (parts[0] === 127 || parts[0] === 10 || (parts[0] === 192 && parts[1] === 168) ||
     (parts[0] === 172 && parts[1] >= 16 && parts[1] <= 31)));
  if (url.protocol !== 'https:' && !(url.protocol === 'http:' && local))
    throw fault('invalid_arguments', '公网服务须使用 HTTPS');
  return url;
}

function modelId(value) {
  return typeof value === 'string' && value.trim() === value && value.length > 0 && value.length <= 256 &&
    !/[\r\n]/.test(value) && value.toLowerCase() !== 'auto';
}

export function contextProfile(value) {
  const window = Number(typeof value === 'object' ? value?.effective_context_tokens : value);
  if (!Number.isSafeInteger(window) || window < 1024) return undefined;
  const effective = Math.min(window, 131072);
  const output = Number(value?.reserved_output_tokens), margin = Number(value?.safety_margin_tokens);
  return { effective_context_tokens: effective,
    reserved_output_tokens: Number.isSafeInteger(output) && output > 0 && output < effective ? output : Math.min(4096, Math.floor(effective / 4)),
    estimator_id: 'compat_bytes_v1', safety_margin_tokens: Number.isSafeInteger(margin) && margin >= 0 && margin < effective ? margin : 512 };
}

export function modelPreferences(input = {}, secret = '') {
  const selected = String(input.model ?? '').trim();
  const automatic = !selected || input.selection === 'auto' || input.automatic === true || selected.toLowerCase() === 'auto';
  const model = selected.toLowerCase() === 'auto' ? '' : selected;
  if (model && !modelId(model)) throw fault('invalid_arguments', '模型 ID 无效');
  const source = input.candidates ?? input.model_candidates ?? [];
  if (!Array.isArray(source) || source.length > 64) throw fault('invalid_arguments', '模型候选配置无效');
  const candidates = [];
  for (const entry of source) {
    if (!modelId(entry?.model) || (secret && entry.model.includes(secret)) || candidates.some(c => c.model === entry.model))
      throw fault('invalid_arguments', '模型候选身份无效');
    if (!Array.isArray(entry.capabilities) || entry.capabilities.some(c => !['chat', 'tools', 'image', 'reasoning_effort'].includes(c)))
      throw fault('invalid_arguments', '模型能力声明无效');
    const candidate = { model: entry.model, priority: Number.isInteger(entry.priority) ? entry.priority : 0,
      capabilities: [...new Set(entry.capabilities)], source: ['gateway', 'manual_compatibility'].includes(entry.source) ? entry.source : 'settings' };
    const profile = contextProfile(entry.context_profile ?? entry.context ?? entry.context_length);
    if (profile) candidate.context_profile = profile;
    candidates.push(candidate);
  }
  if (model && !candidates.some(c => c.model === model)) candidates.unshift({ model, priority: 100,
    capabilities: [], source: 'manual_compatibility' });
  return { baseUrl: String(input.baseUrl ?? input.base_url ?? '').trim(), model, automatic, candidates, imageSupport: Boolean(input.imageSupport ?? input.image_support),
    runTimeoutMs: Math.min(Math.max(Number(input.runTimeoutMs) || 300000, 1000), 900000) };
}

export function configuration(input = {}) {
  const apiKey = String(input.apiKey ?? input.api_key ?? '');
  trustedEndpoint(input.baseUrl ?? input.base_url);
  if (!apiKey.trim() || apiKey.length > 65536 || /[\r\n]/.test(apiKey)) throw fault('invalid_arguments', '请填写有效的 API Key');
  return { ...modelPreferences(input, apiKey), apiKey };
}

export function runOptions(config, { model, reasoningEffort = 'auto' } = {}) {
  if (!['auto', 'low', 'medium', 'high'].includes(reasoningEffort)) throw fault('invalid_arguments', '推理强度无效');
  const automatic = model === 'auto' || (model === undefined && config.automatic);
  const selected = model && model !== 'auto' ? model : config.model;
  if (!automatic && !modelId(selected)) throw fault('invalid_arguments', '请选择模型后发送');
  const requires = ['chat', 'tools', ...(reasoningEffort !== 'auto' ? ['reasoning_effort'] : [])];
  const candidates = config.candidates.filter(c => (automatic || c.model === selected) && requires.every(v => c.capabilities.includes(v)));
  if (automatic && !candidates.length) throw fault('unavailable', 'Auto 尚无声明满足当前任务能力的模型，请刷新或手动选择');
  if (reasoningEffort !== 'auto' && !candidates.length) throw fault('unavailable', '所选模型尚未声明支持推理强度');
  // A single-candidate route also carries the declared context window for a
  // manually selected model; an ID alone would silently retain the 8K default.
  const options = candidates.length ? { routing: { mode: 'auto', requires,
    candidates: candidates.map(({ model, priority, capabilities, context_profile }) =>
      ({ model, priority, capabilities, ...(context_profile ? { context_profile } : {}) })) } } : { model: selected };
  options.reasoning_effort = reasoningEffort;
  return options;
}

export function engineIdentity(config) {
  // Fixed-model runs resolve profiles from the engine configuration. Metadata
  // changes reload its exported history; selection alone keeps the same engine.
  return createHash('sha256').update(JSON.stringify({ baseUrl: config.baseUrl, apiKey: config.apiKey,
    imageSupport: config.imageSupport, reasoningSupport: config.candidates.some(c => c.capabilities.includes('reasoning_effort')),
    profiles: modelContextProfiles(config) })).digest('hex');
}

export function modelContextProfiles(config) {
  return Object.fromEntries(config.candidates.filter(c => c.context_profile)
    .sort((a, b) => a.model.localeCompare(b.model)).map(c => [c.model, c.context_profile]));
}

export function catalogExclusion(item, secret = '') {
  if (!modelId(item?.id) || (secret && item.id.includes(secret))) return null;
  const type = String(item.type || '').toLowerCase();
  return item.capabilities?.chat === false || ['image', '3d', 'image_generation', 'embedding', 'audio', 'video', '3d_generation'].includes(type) ? item.id : null;
}

export function catalogEntry(item, secret = '') {
  if (!modelId(item?.id) || (secret && item.id.includes(secret))) return null;
  const declared = item.capabilities;
  const flags = Array.isArray(declared) ? Object.fromEntries(declared.map(v => [v, true])) : declared || {};
  const type = String(item.type || '').toLowerCase();
  if (catalogExclusion(item, secret)) return null;
  const capabilities = ['chat', 'tools', 'image', 'reasoning_effort'].filter(c => flags[c] === true);
  if ((type === 'dialogue' || type === 'vlm') && !capabilities.includes('chat')) capabilities.push('chat');
  if (flags.tool_calling === true && !capabilities.includes('tools')) capabilities.push('tools');
  if (type === 'vlm' && !capabilities.includes('image')) capabilities.push('image');
  const profile = contextProfile(item.context_profile ?? item.context ?? item.context_length ?? item.context_window);
  return { model: item.id, priority: Number.isInteger(item.priority) ? item.priority : 0, capabilities, source: 'gateway', ...(profile ? { context_profile: profile } : {}) };
}

export function redact(value, secrets = []) {
  if (typeof value === 'string') return secrets.filter(Boolean).reduce((text, key) => text.split(key).join('[redacted]'), value);
  if (Array.isArray(value)) return value.map(child => redact(child, secrets));
  if (value && typeof value === 'object') return Object.fromEntries(Object.entries(value).map(([key, child]) =>
    [key, /^(api_?key|app_secret|password|authorization)$/i.test(key) ? '[redacted]' : redact(child, secrets)]));
  return value;
}
