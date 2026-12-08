import { button, el, icon, markdown, notice } from './dom.mjs';

const processEvents = new Set(['action_request', 'action_result', 'tool_result', 'tool_error', 'host_tool', 'execution_fact']);
const appliedStates = new Set(['opened', 'applied']);
const proposalStatus = {
  generating: '正在生成方案', opening: '正在应用', ready: '已在画布预览，应用后继续编辑',
  discarded: '已放弃生成方案', error: '生成方案未完成'
};

export class ChatPanel {
  constructor(container, { request, onError, onSettings, onClose, onStart, agent, onAgentChanged = () => {} }) {
    this.onAgentChanged = onAgentChanged;
    this.onStart = onStart; this.onClose = onClose; this.request = request; this.onError = onError; this.messages = []; this.proposals = new Map(); this.busy = false;
    this.list = el('div', { className: 'chat-messages', role: 'log', 'aria-live': 'polite', 'aria-relevant': 'additions text' });
    this.scope = el('span', { className: 'scope-label' }, '当前工程');
    this.status = el('span', { className: 'agent-status' });
    this.draft = el('textarea', { rows: 3, placeholder: '描述你的创意，或继续修改…', 'aria-label': 'AI 对话输入' });
    this.draft.addEventListener('keydown', event => {
      if (event.key === 'Enter' && !event.shiftKey && !event.isComposing && event.keyCode !== 229) { event.preventDefault(); this.send(); }
    });
    this.models = el('select', { className: 'model-select', 'aria-label': '本轮模型' }, el('option', { value: 'auto' }, 'Auto'));
    this.refresh = button('↻', () => this.refreshModels(), 'icon-button', { title: '刷新模型列表', 'aria-label': '刷新模型列表' });
    this.sendButton = button(icon('send'), () => this.busy ? this.stop() : this.send(), 'send-button primary', { 'aria-label': '发送' });
    this.models.addEventListener('change', () => this.selectModel());
    this.model = 'auto';
    const newChat = this.newChatButton = button('+', () => this.newConversation(), 'icon-button', { title: '开启新对话', 'aria-label': '开启新对话' });
    container.replaceChildren(el('header', { className: 'panel-header' }, el('strong', {}, 'AI 助手'), newChat, button(icon('close'), onClose, 'icon-button', { 'aria-label': '收起 AI 助手' })),
      el('div', { className: 'chat-context' }, this.scope), this.list, this.quotePreview = el('div', { className: 'quote-preview', hidden: true }), el('div', { className: 'chat-composer' }, el('div', { className: 'chat-status-line' }, this.status), this.draft,
        el('div', { className: 'composer-actions' }, this.models,
          el('div', { className: 'composer-tools' }, this.refresh, button('设置', onSettings, 'text-button'), this.sendButton))));
    this.list.append(notice('在画布中预览生成方案，确认后应用。你可以随时继续修改。'));
    this.configure(agent || { automatic: true });
  }
  updateWorkspace(workspace) {
    this.workspace = workspace;
    const node = workspace?.scene?.space3d?.nodes?.find(value => value.id === workspace.selection?.nodeId);
    const object = workspace?.scene?.objects?.find(value => value.id === workspace.selection?.objectId);
    this.scope.textContent = workspace?.view?.mode === 'surface' ? `${node?.name || '选中板件'} · 表面` : object?.name || node?.name || '当前工程';
    if (workspace?.proposal) this.proposal(workspace.proposal);
  }
  append(role, text = '') {
    const content = el('div', { className: 'message-content' });
    const node = el('article', { className: `chat-message ${role}` }, el('div', { className: 'message-role' }, role === 'user' ? '你' : 'Cavo'), content);
    const actions = el('footer', { className: 'message-actions' });
    const pending = el('div', { className: 'chat-pending', hidden: true, 'aria-label': '正在回复' }, el('span', { className: 'thinking-dots', 'aria-hidden': 'true' }, [0, 1, 2].map(() => el('span'))));
    const routeStatus = el('div', { className: 'message-model', hidden: true, role: 'status' });
    if (role === 'assistant') node.append(routeStatus);
    node.append(pending, actions);
    this.list.append(node); const entry = { node, content, text, role, facts: [], pending, routeStatus, routeEvents: [] };
    actions.append(button(icon('copy'), () => navigator.clipboard.writeText(entry.text).catch(this.onError), 'icon-button', { 'aria-label': '复制消息', title: '复制' }),
      button(icon('quote'), () => this.quote(entry), 'icon-button', { 'aria-label': '引用消息', title: '引用' }));
    this.messages.push(entry); content.append(markdown(text)); this.scroll(); return entry;
  }
  scroll() { if (this.list.scrollHeight - this.list.scrollTop - this.list.clientHeight < 160 || this.busy) this.list.scrollTop = this.list.scrollHeight; }
  async send(text = this.draft.value, { recorded = false } = {}) {
    const goal = text.trim(); if (!goal || this.busy || this.resetting || this.selecting) return;
    if (!this.workspace && this.onStart) {
      if (this.starting) return;
      this.starting = true; this.sendButton.disabled = true;
      try { return await this.onStart(goal); } catch (error) { this.onError(error); }
      finally { this.starting = false; this.sendButton.disabled = false; }
      return;
    }
    const quoted = this.quoted;
    if (!recorded) { const entry = this.append('user', goal); if (quoted) entry.content.prepend(el('blockquote', {}, quoted)); }
    if (!recorded || !this.current) this.current = this.append('assistant');
    this.current.automatic = this.models.value === 'auto';
    const turn = this.current;
    const isCurrentTurn = () => (this.current?.processOwner || this.current) === turn;
    this.setBusy(true); this.status.textContent = '正在准备';
    try {
      const result = await this.request('agent.send', { text: quoted ? `引用：\n${quoted}\n\n${goal}` : goal, model: this.models.value });
      if (!isCurrentTurn()) return;
      if (this.draft.value.trim() === goal) this.draft.value = ''; this.clearQuote();
      if (result?.text && !this.current.text) { this.current.text = result.text; this.current.content.replaceChildren(markdown(result.text)); }
      if (['done', 'failed', 'cancelled', 'stopped'].includes(result?.state)) this.setBusy(false);
    } catch (error) {
      if (!isCurrentTurn()) return;
      this.fact({ type: 'error', message: error.message }); this.status.textContent = '未能发送'; this.setBusy(false); this.onError(error);
      if (!this.draft.value) this.draft.value = goal;
    }
  }
  initialPrompt(text) {
    if (this.initialText !== text || !this.current) { this.append('user', text); this.current = this.append('assistant'); }
    this.initialText = text; this.setBusy(true); this.sendButton.disabled = true; this.status.textContent = '正在创建创作空间';
  }
  failedInitial(text, error) {
    this.setBusy(false); this.scope.textContent = '尚未创建工程'; this.status.textContent = '创作空间未能创建';
    this.draft.value = text; this.fact({ type: 'error', code: error.code, message: error.message });
  }
  event(payload) {
    const event = payload?.event || payload || {}, type = event.type;
    if (type === 'text_delta') {
      if (!this.current) this.current = this.append('assistant');
      this.current.text += event.delta ?? event.text ?? event.content ?? '';
      this.current.content.replaceChildren(markdown(this.current.text)); this.scroll();
    } else if (type === 'model_route' || type === 'model_usage') this.route(event);
    else if (['status', 'phase', 'model', 'model_selected', 'run_started'].includes(type)) {
      this.status.textContent = event.message || event.status || event.model || '正在处理';
      if (event.model || event.actual_model) this.status.title = `本轮模型：${event.model || event.actual_model}`;
      this.setBusy(true);
    } else if (type === 'stream_reset') {
      const previous = this.current;
      if (previous?.text) {
        this.fact({ type: 'previous_attempt', text: previous.text, message: '上一轮输出' });
        previous.pending.hidden = true;
        this.current = this.append('assistant'); this.current.automatic = previous.automatic;
        this.current.processOwner = previous.processOwner || previous;
        for (const route of previous.routeEvents) this.route(route);
      } else if (!previous) this.current = this.append('assistant');
      this.current.pending.hidden = !this.busy;
    } else if (['done', 'stopped', 'cancelled', 'error'].includes(type)) {
      this.setBusy(false); this.status.textContent = type === 'done' ? '回复已结束 · 修改见执行记录' : type === 'error' ? '本轮未完成' : '已停止';
      if (type === 'error') this.fact(event);
      const answer = event.text || (type === 'done' && event.answer);
      if (answer && !this.current?.text) { if (!this.current) this.current = this.append('assistant'); this.current.content.replaceChildren(markdown(answer)); this.current.text = answer; }
    } else if (processEvents.has(type) || type === 'need_confirm') this.fact(event);
    else if (type === 'proposal') this.proposal(event.proposal || event);
    this.scroll();
  }
  route(event) {
    const entry = this.current;
    if (!entry || !event.model) return;
    entry.routeEvents.push(event);
    if (event.type === 'model_route' && event.stage === 'failed') entry.failedRoute = event;
    if (event.type === 'model_route' && event.stage === 'cooldown') return;
    const switched = event.type === 'model_route' && event.stage === 'selected' && entry.failedRoute?.logical_request_id === event.logical_request_id && entry.failedRoute.model !== event.model;
    const message = switched ? `模型暂不可用，已切换至 ${event.model}` : `${entry.automatic ? 'Auto → ' : '本轮模型：'}${event.model}`;
    if (switched) entry.switchMessage = message;
    entry.routeStatus.hidden = false; entry.routeStatus.dataset.actualModel = event.model;
    entry.routeStatus.textContent = entry.switchMessage ? `${entry.switchMessage} · 当前 ${event.model}` : message;
    entry.routeStatus.title = `实际模型：${event.model}`;
  }
  fact(event) {
    const grouped = processEvents.has(event.type) && !event.requires_approval && this.current?.role === 'assistant';
    const entry = grouped ? this.current.processOwner || this.current : this.current;
    if (entry) entry.facts.push(event);
    const failed = Boolean(event.is_error || event.ok === false || ['error', 'tool_error'].includes(event.type));
    const label = event.summary || event.message || event.tool_name || event.tool || event.name || (failed ? '操作未完成' : '执行记录');
    const raw = JSON.stringify(event, null, 2), details = el('details', { className: `execution-fact${failed ? ' attempt-failed' : ''}` }, el('summary', {}, label));
    const content = el('pre'); let populated = false;
    details.addEventListener('toggle', () => { if (details.open && !populated) { content.textContent = raw.length > 24000 ? `${raw.slice(0, 24000)}\n…完整记录可复制` : raw; populated = true; } });
    details.append(content, button('复制原始记录', () => navigator.clipboard.writeText(raw).catch(this.onError), 'text-button'));
    if (grouped) {
      if (!entry.process) {
        entry.process = el('details', { className: 'generation-process', open: this.busy }, el('summary', {}, '生成过程'));
        entry.node.append(entry.process);
      }
      entry.process.append(details);
    } else (entry?.node || this.list).append(details);
    this.scroll();
  }
  proposal(proposal) {
    if (!proposal?.id) return;
    const entry = this.proposals.get(proposal.id) || {};
    const applied = appliedStates.has(proposal.state);
    // Older snapshots or replayed events must not bring back actions for a finished candidate.
    if (entry.proposal?.state === 'expired' || (appliedStates.has(entry.proposal?.state) && !applied)) return;
    entry.proposal = proposal;
    entry.apply = null;
    this.proposals.set(proposal.id, entry);
    if (proposal.state === 'expired') {
      entry.node?.remove();
      entry.node = null;
      return;
    }
    if (!entry.node) {
      entry.node = el('div', { className: 'proposal-card' });
      this.list.append(entry.node);
    }
    entry.node.dataset.proposalId = proposal.id; entry.node.dataset.proposalState = proposal.state;
    const detail = proposal.message === proposal.state ? null : proposal.message;
    const status = applied ? '已应用' : detail || proposalStatus[proposal.state] || '方案状态暂不可用';
    entry.node.replaceChildren(el('strong', {}, proposal.title || '生成方案'), notice(status));
    if (proposal.state === 'ready') {
      entry.apply = button(proposal.kind === 'model' ? '应用到工程' : '应用到画布', () => this.request('proposal.apply', { id: proposal.id }).catch(this.onError), 'primary');
      const reject = button('拒绝', () => this.request('proposal.reject', { id: proposal.id }).catch(this.onError));
      entry.apply.disabled = this.busy;
      entry.node.append(el('div', { className: 'row' }, reject, entry.apply));
    }
    this.scroll();
  }
  quote(entry) { this.quoted = entry.text; this.quotePreview.hidden = false; this.quotePreview.replaceChildren(el('span', {}, entry.text), button(icon('close'), () => this.clearQuote(), 'icon-button', { 'aria-label': '取消引用' })); this.draft.focus(); }
  clearQuote() { this.quoted = ''; this.quotePreview.hidden = true; }
  setBusy(busy) {
    this.sendButton.disabled = Boolean(this.resetting || (this.selecting && !busy));
    if (this.current?.pending) this.current.pending.hidden = !busy;
    const process = (this.current?.processOwner || this.current)?.process;
    if (this.busy && !busy && process) process.open = false;
    this.busy = busy; this.sendButton.replaceChildren(icon(busy ? 'stop' : 'send')); this.sendButton.setAttribute('aria-label', busy ? '停止' : '发送');
    this.sendButton.classList.toggle('is-stopping', busy); this.models.disabled = Boolean(this.selecting); this.refresh.disabled = Boolean(this.refreshing);
    for (const entry of this.proposals.values()) if (entry.apply) entry.apply.disabled = busy;
  }
  async stop() {
    this.status.textContent = '正在停止';
    try { await this.request('agent.stop'); } catch (error) { this.onError(error); }
  }
  async refreshModels() {
    if (this.refreshing) return;
    this.refreshing = true; this.refresh.disabled = true;
    try {
      const result = await this.request('agent.models'); this.onAgentChanged(result);
    } catch (error) { this.onError(error); }
    finally { this.refreshing = false; this.refresh.disabled = false; }
  }
  configure(agent) {
    if ((this.agent?.configurationRevision ?? 0) > (agent.configurationRevision ?? 0)) return;
    this.agent = agent;
    if (this.selecting) return;
    const selected = agent.automatic !== false || !agent.model ? 'auto' : agent.model;
    this.models.replaceChildren(el('option', { value: 'auto' }, 'Auto'));
    for (const { model } of agent.candidates || []) this.models.append(el('option', { value: model }, model));
    if (selected !== 'auto' && ![...this.models.options].some(option => option.value === selected)) this.models.append(el('option', { value: selected }, selected));
    this.models.value = selected; this.model = selected;
    this.models.title = '选择将保存为偏好，下次发送生效';
  }
  async selectModel() {
    if (this.selecting) return;
    const selected = this.models.value, previous = this.model;
    this.selecting = true; this.models.disabled = true;
    if (!this.busy) this.sendButton.disabled = true;
    try {
      const agent = await this.request('agent.select', { model: selected });
      this.selecting = false; this.onAgentChanged(agent); this.configure(agent);
      this.status.textContent = '下次发送生效';
    } catch (error) { this.selecting = false; this.models.value = previous; this.onError(error); }
    finally { this.selecting = false; this.configure(this.agent); this.models.disabled = false; this.sendButton.disabled = Boolean(this.resetting); }
  }
  async newConversation() {
    if (this.resetting || this.starting || this.sendButton.disabled) return;
    this.resetting = true; this.newChatButton.disabled = true; this.sendButton.disabled = true;
    try {
      if (this.workspace) await this.request('agent.newConversation');
      this.list.replaceChildren(); this.messages = []; this.current = null; this.initialText = null;
      this.proposals.clear(); this.clearQuote(); this.draft.value = ''; this.status.textContent = '';
    }
    catch (error) { this.onError(error); }
    finally { this.resetting = false; this.newChatButton.disabled = false; this.setBusy(this.busy); }
  }
  exportState() { return { messages: this.messages.map(({ role, text, facts, routeEvents, automatic }) => ({ role, text, facts, routeEvents, automatic })), draft: this.draft.value, quoted: this.quoted,
    proposals: [...this.proposals.values()].map(entry => entry.proposal) }; }
  restore(state) {
    this.setBusy(false);
    if (state.quoted) this.quote({ text: state.quoted });
    this.list.replaceChildren(); this.messages = []; this.current = null;
    this.proposals.clear();
    for (const message of state.messages) { this.current = this.append(message.role, message.text); this.current.automatic = message.automatic;
      for (const event of message.routeEvents || []) this.route(event); for (const fact of message.facts) this.fact(fact); }
    for (const proposal of state.proposals) this.proposal(proposal);
    this.draft.value = state.draft; this.setBusy(false);
  }
}
