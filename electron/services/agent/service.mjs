import { createHash, randomUUID } from 'node:crypto';
import { mkdir, mkdtemp, writeFile, rename } from 'node:fs/promises';
import { join } from 'node:path';
import { setImmediate as immediate } from 'node:timers/promises';
import { configuration, modelPreferences, engineIdentity, modelContextProfiles, fault, runOptions, catalogEntry, catalogExclusion, redact, trustedEndpoint } from './configuration.mjs';
import { buildHostManifest, systemPrompt } from './manifest.mjs';
import { NativeRun } from './run.mjs';

const emptyImages = Buffer.alloc(4);
const coreStatus = result => Number(result.code ?? result.value?.status ?? result.value);
const contextKey = scope => `${scope.id}:${scope.epoch}`;

export class AgentService {
  constructor({ native, workspace, storageRoot, emit = () => {}, settings = {}, fetchImpl = fetch }) {
    Object.assign(this, { native, workspace, storageRoot, emit, fetchImpl });
    this.contexts = new Map();
    this.active = null;
    this.catalogGeneration = 0;
    this.configurationRevision = 0;
    this.config = null;
    const initial = settings.agent ?? settings;
    this.preferences = modelPreferences(initial);
    if (initial.apiKey || initial.api_key) this.configure(initial);
  }

  prepareConfiguration(input) {
    const sameEndpoint = this.config?.baseUrl === String(input.baseUrl ?? '').trim();
    const apiKey = input.apiKey || (sameEndpoint ? this.config.apiKey : '');
    const sameConnection = sameEndpoint && apiKey === this.config?.apiKey;
    const discovered = this.discovered?.baseUrl === String(input.baseUrl ?? '').trim() && this.discovered.apiKey === apiKey ? this.discovered : null;
    const supplied = sameConnection ? input.candidates : input.candidates?.filter(c => c.source !== 'gateway');
    return configuration({ ...input, apiKey,
      candidates: discovered ? [...discovered.candidates, ...(supplied || []).filter(c => !discovered.excludedModels.includes(c.model) && !discovered.candidates.some(d => d.model === c.model))] : supplied });
  }

  configure(input, { restored = false } = {}) {
    const next = restored ? configuration(input) : this.prepareConfiguration(input);
    if (!this.config || next.baseUrl !== this.config.baseUrl || next.apiKey !== this.config.apiKey) {
      this.catalogAbort?.abort();
      this.catalogGeneration++;
    }
    this.config = next;
    this.discovered = null;
    this.preferences = modelPreferences(next);
    this.configurationRevision++;
    return this.publicConfiguration();
  }

  select(model) {
    const next = modelPreferences({ ...(this.config || this.preferences), model, automatic: model === 'auto' });
    this.preferences = next;
    if (this.config) this.config = { ...this.config, model: next.model, automatic: next.automatic, candidates: next.candidates };
    this.configurationRevision++;
    return this.publicConfiguration();
  }

  publicConfiguration() {
    if (!this.config) return { ...structuredClone(this.preferences), configured: false, hasApiKey: false, configurationRevision: this.configurationRevision,
      ...(this.connectionError ? { connectionError: this.connectionError } : {}) };
    const { apiKey, ...rest } = this.config;
    return { ...rest, configured: true, hasApiKey: Boolean(apiKey), configurationRevision: this.configurationRevision };
  }

  async models(commit = async next => { this.configure(next); }, draft) {
    if (!draft && !this.config) throw fault('unavailable', '请先配置 Base URL 和 API Key');
    const config = draft ? configuration({ baseUrl: draft.baseUrl,
      apiKey: draft.apiKey || (draft.baseUrl?.trim() === this.config?.baseUrl ? this.config.apiKey : '') }) : structuredClone(this.config);
    this.catalogAbort?.abort();
    const controller = new AbortController(); this.catalogAbort = controller;
    const generation = ++this.catalogGeneration;
    const url = trustedEndpoint(config.baseUrl);
    url.pathname = url.pathname.replace(/\/+$/, '').replace(/\/chat\/completions$/, '') + '/models';
    const deadline = setTimeout(() => controller.abort(fault('timeout', '读取模型列表超时')), 15000);
    try {
      const response = await this.fetchImpl(url, { headers: { Authorization: `Bearer ${config.apiKey}`, Accept: 'application/json' },
        signal: controller.signal, redirect: 'error' });
      if (!response.ok) throw fault(response.status === 401 || response.status === 403 ? 'permission_denied' : 'unavailable', '模型列表读取失败，可手动填写模型 ID');
      const reader = response.body.getReader(); let size = 0; const chunks = [];
      try {
        while (true) {
          const { done, value } = await reader.read(); if (done) break;
          size += value.byteLength;
          if (size > 1024 * 1024) throw fault('invalid_arguments', '模型列表超过允许大小');
          chunks.push(value);
        }
      } finally { await reader.cancel().catch(() => {}); }
      const payload = JSON.parse(Buffer.concat(chunks).toString('utf8'));
      if (!Array.isArray(payload.data)) throw fault('invalid_arguments', '模型列表格式无效');
      const excludedModels = [...new Set(payload.data.map(item => catalogExclusion(item, config.apiKey)).filter(Boolean))];
      const candidates = [...new Map(payload.data.map(item => catalogEntry(item, config.apiKey)).filter(c => c && !excludedModels.includes(c.model)).map(c => [c.model, c])).values()].slice(0, 64);
      if (generation !== this.catalogGeneration) throw fault('cancelled', '连接已变化，忽略旧模型列表');
      if (draft) {
        if (!candidates.length && !excludedModels.length) throw fault('unavailable', '服务未返回可用模型，原配置已保留');
        // A draft probe never changes the running connection or persisted settings.
        // Keep verified metadata in the host, so saving a new endpoint can adopt it.
        this.discovered = { baseUrl: config.baseUrl, apiKey: config.apiKey, candidates, excludedModels };
        return { baseUrl: config.baseUrl, models: candidates.map(c => c.model), candidates, excludedModels };
      }
      const isCurrent = () => generation === this.catalogGeneration && this.config.baseUrl === config.baseUrl && this.config.apiKey === config.apiKey;
      if (!isCurrent())
        throw fault('cancelled', '连接已变化，忽略旧模型列表');
      if (candidates.length || excludedModels.length) {
        const existing = this.config.candidates.filter(c => !excludedModels.includes(c.model) && !candidates.some(item => item.model === c.model));
        await commit({ ...this.config, candidates: [...candidates, ...existing].slice(0, 64) }, isCurrent);
      }
      const result = { models: this.config.candidates.map(c => c.model), ...this.publicConfiguration() };
      return result;
    } finally {
      clearTimeout(deadline);
      if (this.catalogAbort === controller) this.catalogAbort = null;
    }
  }

  async send(input) {
    if (this.active || this.resetting) throw fault('conflict', '请等待当前回合结束，或先停止');
    if (!this.config) throw fault('unavailable', '请先配置 AI 模型');
    const text = String(input?.text || '');
    if (!text.trim()) throw fault('invalid_arguments', '请输入创作要求');
    const snapshot = this.workspace.snapshot();
    if (!snapshot?.id || !snapshot.root) throw fault('unavailable', '请先创建或打开工程');
    const config = structuredClone(this.config);
    const options = runOptions(config, input);
    const scope = structuredClone({ id: snapshot.id, epoch: snapshot.epoch, root: snapshot.root, revision: snapshot.revision,
      selection: snapshot.selection || {}, view: snapshot.view || {}, authority: { selection: snapshot.selection || {}, view: snapshot.view || {} } });
    if (snapshot.readOnly || ['ready', 'opening', 'generating'].includes(snapshot.proposal?.state)) throw fault('conflict', '请先应用或拒绝候选，或结束当前操作');
    const controller = new AbortController();
    const token = { id: randomUUID(), controller, scope, config, context: null, run: null, promise: null };
    this.active = token;
    this.workspace.publish?.();
    const emit = payload => this.emit({ type: 'agent', payload: redact({ ...payload, turnId: token.id, projectId: scope.id }, [config.apiKey]) });
    emit({ type: 'user', text });
    emit({ type: 'status', state: 'initializing', message: '正在准备当前工程上下文' });
    token.promise = (async () => {
      try {
        const context = await this.context(scope, config, controller.signal);
        token.context = context;
        controller.signal.throwIfAborted();
        await this.reconcileInterrupted(context, controller.signal);
        controller.signal.throwIfAborted();
        const current = this.workspace.snapshot();
        if (current.id !== scope.id || current.epoch !== scope.epoch || current.revision !== scope.revision)
          throw fault('conflict', '工程或选择上下文已变化，请按当前版本重新发送');
        await immediate(); controller.signal.throwIfAborted();
        const { mode, explosion, assemblyStep } = scope.view;
        const makerContext = { owner_context_id: scope.id, project_revision: scope.revision,
          ...(scope.selection.nodeId ? { selected_node_id: scope.selection.nodeId } : {}),
          ...(scope.selection.objectId ? { selected_object_id: scope.selection.objectId } : {}),
          ...(scope.selection.objectIds?.length > 1 ? { selected_object_ids: scope.selection.objectIds } : {}),
          ...(scope.selection.surfaceBindingId ? { surface_binding_id: scope.selection.surfaceBindingId } : {}), view: { mode, explosion, assemblyStep } };
        const goal = `${text}\n\n<maker_context>${JSON.stringify(makerContext)}</maker_context>`;
        const status = coreStatus(this.call('status', context.engine));
        const method = status === 0 ? 'submit' : 'continue';
        const run = this.call(method, context.engine, options, emptyImages, goal).handle;
        if (!run) throw fault('failed', 'AI 未创建执行回合');
        emit({ type: 'status', state: 'waiting', message: '等待模型回复' });
        token.run = new NativeRun({ native: this.native, engine: context.engine, run, workspace: this.workspace,
          scope, emit, signal: controller.signal, operations: context.operations, timeoutMs: config.runTimeoutMs });
        return await token.run.promise;
      } catch (error) {
        const reason = controller.signal.aborted ? controller.signal.reason : error;
        const code = reason?.code || 'failed';
        emit({ type: code === 'cancelled' ? 'stopped' : 'error', reason: code, message: reason?.message || 'AI 执行失败' });
        if (code === 'cancelled') return { state: 'stopped' };
        throw Object.assign(fault(code, redact(reason?.message || 'AI 执行失败', [config.apiKey])), { cause: undefined });
      } finally { if (this.active === token) { this.active = null; this.workspace.publish?.(); } }
    })();
    return token.promise;
  }

  call(method, handle, request = {}, data = Buffer.alloc(0), extra = '') {
    return this.native.invoke('core', method, handle, request, data, extra);
  }

  async context(scope, config, signal, inherited = null) {
    const key = contextKey(scope);
    const fingerprint = engineIdentity(config);
    let context = this.contexts.get(key);
    if (context?.fingerprint === fingerprint) return context;
    const root = join(this.storageRoot, 'agent', createHash('sha256').update(scope.root).digest('hex'));
    await mkdir(root, { recursive: true, mode: 0o700 }); signal.throwIfAborted();
    // Empty visible Chat means a fresh taskdir. Disk histories remain intact;
    // only an open tab/config change or explicit Apply may inherit a context.
    if (context) await this.reconcileInterrupted(context, signal);
    const envelope = context ? this.call('export', context.engine).value : inherited;
    const directory = await mkdtemp(join(root, 'conversation-'));
    signal.throwIfAborted(); await immediate(); signal.throwIfAborted();
    const selected = config.candidates.find(c => c.model === config.model) || config.candidates.find(c => c.capabilities.includes('chat') && c.capabilities.includes('tools'));
    const engineConfig = { taskdir: directory, base_url: config.baseUrl, model: selected?.model || config.model,
      model_context_profiles: modelContextProfiles(config),
      image_support: config.imageSupport, reasoning_effort_support: config.candidates.some(c => c.capabilities.includes('reasoning_effort')) ? 'supported' : 'unknown',
      builtin_tools: false, approval_mode: 'full-access', system_prompt: systemPrompt,
      max_turns: 64, model_timeout_ms: 120000, tool_timeout_ms: 60000 };
    let engine;
    try {
      engine = this.call(envelope ? 'load' : 'create', 0, engineConfig, Buffer.from(config.apiKey), envelope ? JSON.stringify(envelope) : '').handle;
      if (!engine) throw fault('failed', 'AI 会话创建失败');
      this.call('registerTools', engine, buildHostManifest(this.workspace.capabilities));
      signal.throwIfAborted(); await immediate(); signal.throwIfAborted();
      const pending = join(root, `.active-${randomUUID()}.json`);
      await writeFile(pending, JSON.stringify({ directory }), { mode: 0o600 });
      await rename(pending, join(root, 'active.json'));
    } catch (error) {
      if (engine) this.call('releaseEngine', engine);
      throw error;
    }
    if (context) this.call('releaseEngine', context.engine);
    context = { engine, directory, fingerprint, operations: context?.operations || new Map() };
    this.contexts.set(key, context);
    return context;
  }

  async reconcileInterrupted(context, signal) {
    const status = coreStatus(this.call('status', context.engine));
    if (!context.recoveryRun && status !== 1 && status !== 6) return;
    // Old selection/epoch authority cannot be reconstructed after app restart.
    // Resume only to cancel/drain; never dispatch unfinished tools on new scope.
    const run = context.recoveryRun || this.call('resume', context.engine).handle;
    if (!run) throw fault('unavailable', '原回合无法恢复，未启动新修改');
    context.recoveryRun = run;
    this.call('cancel', run);
    const until = Date.now() + 30000;
    let terminal = false;
    while (!terminal && Date.now() < until) {
      for (let count = 0; count < 64; count++) {
        const event = this.call('poll', run);
        if (event.code === 3 || ['done', 'error'].includes(event.value?.event?.type)) { terminal = true; break; }
        if (event.code === 2) break;
      }
      while (true) { const host = this.call('pollHost', context.engine); if (host.code !== 1) break; }
      if (!terminal) await new Promise(resolve => setTimeout(resolve, 10));
    }
    if (!terminal) throw fault('unavailable', '原回合仍未停止，未启动新修改');
    this.call('releaseRun', run);
    context.recoveryRun = null;
    signal.throwIfAborted();
  }

  stop() {
    if (!this.active) return { stopping: false };
    this.active.controller.abort(fault('cancelled', '已停止，已完成的工程修改保留'));
    return { stopping: true, turnId: this.active.id };
  }

  async adopt(source, target) {
    if (this.active || this.resetting) throw fault('conflict', '请等待当前回合结束');
    const original = this.contexts.get(contextKey(source));
    if (!original || !this.config) return;
    const envelope = this.call('export', original.engine).value;
    await this.context(target, this.config, new AbortController().signal, envelope);
  }

  async newConversation() {
    if (this.resetting) throw fault('conflict', '正在结束当前对话');
    const source = this.workspace.current();
    this.resetting = true;
    try {
      const pending = this.active;
      if (pending) { this.stop(); await pending.promise.catch(() => {}); }
      if (this.workspace.current() !== source || this.workspace.contextBusy(source) || this.workspace.workflowLocked)
        throw fault('conflict', '请等待当前工程操作及原生任务结束');
      source.busy = true;
      try {
        await this.releaseContext(source);
        this.workspace.proposals.invalidate(source, '新对话已开始，旧候选已过期');
        source.proposal = undefined; source.proposalLease = null;
        this.emit({ type: 'agent', payload: { type: 'conversation_reset', projectId: source.id } });
        return { reset: true };
      } finally { source.busy = false; }
    } finally { this.resetting = false; this.workspace.publish(); }
  }

  async releaseContext(scope) {
    if (this.active?.scope.id === scope.id) throw fault('conflict', '请先停止当前回合并等待终态');
    const key = contextKey(scope), context = this.contexts.get(key);
    if (context) {
      await this.reconcileInterrupted(context, new AbortController().signal);
      this.call('releaseEngine', context.engine); this.contexts.delete(key);
    }
  }

  async shutdown() {
    this.catalogAbort?.abort();
    const pending = this.active;
    if (pending) { this.stop(); await pending.promise.catch(() => {}); }
    for (const context of this.contexts.values()) {
      await this.reconcileInterrupted(context, new AbortController().signal);
      this.call('releaseEngine', context.engine);
    }
    this.contexts.clear();
  }
}
