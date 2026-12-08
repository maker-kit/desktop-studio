import { el, button, icon, notice, showDialog } from './dom.mjs';
import { applyTheme } from './themes.mjs';
import { AssetCache } from './artwork.mjs';
import { Canvas2d } from './canvas2d.mjs';
import { Viewport3d } from './viewport3d.mjs';
import { CamView } from './rendering/cam-view.mjs';
import { ChatPanel } from './chat.mjs';
import { fdmLayerBar } from './fdm.mjs';
import { Inspector, stamp } from './inspector.mjs';
import { homeView, recentView } from './home.mjs';
import { settingsDialog } from './settings.mjs';
import { nativeRequest } from './bridge.mjs';
import { inkEditor } from './ink.mjs';
import { accountDialog, communityDialog } from './connections.mjs';
import { selectedIds, artworkBounds } from './selection.mjs';
import { projectDialog } from './projects.mjs';
import { CreationPanel } from './creation.mjs';
import { inlineTextEditor } from './inline-text.mjs';
import { modelImportDialog } from './models.mjs';

let boot, workspace, connections, canvas2d, viewport3d, camView, page = 'home', chatVisible = false, studio;
const chats = new Map();
const inkDrafts = new Map();
const chatOpen = new Map();
const root = document.querySelector('#app'), body = el('div', { className: 'body' }), tabs = el('nav', { className: 'tabs', 'aria-label': '工程' });
const creationHost = el('aside', { id: 'creation-panel', className: 'creation-panel', 'aria-label': '创作图形', hidden: true });
let chatToggle, renderedId, home, startingChat, promptStarting = false, currentAgent;
const topbar = el('header', { className: 'topbar' }), rail = el('nav', { className: 'rail', 'aria-label': '工具' });
const viewport = el('div', { className: 'viewport-wrap' }), canvas = el('canvas', { 'aria-label': '二维画布' }), glCanvas = el('canvas', { 'aria-label': '三维画布', hidden: true });
const tools = el('div', { className: 'canvas-tools', role: 'toolbar', 'aria-label': '画布工具' });
const placementHandle = el('div', { className: 'fdm-move-handle', role: 'img', 'aria-label': '拖动摆放模型', title: '按住左键，沿打印床移动整个模型', hidden: true }, icon('move'), '拖动摆放模型');
const viewControls = el('div', { className: 'view-controls', role: 'group', 'aria-label': '三维视图控制', hidden: true });
const canvasLoading = el('div', { className: 'canvas-loading', hidden: true }, el('div', { className: 'brand-status', role: 'status' }, el('span', { className: 'brand-v', 'aria-hidden': 'true' }), el('p', {}, '正在更新作品')));
const startFailure = el('div', { className: 'empty-state', hidden: true, role: 'status' });
const canvasContext = el('div', { className: 'canvas-context' });
const banner = el('div', { className: 'preview-banner', hidden: true });
const inspectorHost = el('aside', { className: 'inspector', 'aria-label': '编辑与加工' });
const chatHost = el('aside', { className: 'chat-host', 'aria-label': 'AI 助手' });
const splitter = el('div', { className: 'chat-resizer', role: 'separator', tabindex: 0, 'aria-label': '调整助手宽度', 'aria-orientation': 'vertical' });
const onError = error => {
  const toast = el('div', { className: 'toast' }, error.message || String(error), button(icon('close'), () => toast.remove(), 'icon-button', { 'aria-label': '关闭错误' }));
  document.querySelector('#notifications').append(toast); setTimeout(() => toast.remove(), 15000);
};
const request = (method, args = {}) => nativeRequest(method, { ...(workspace ? stamp(workspace) : {}), ...args });
const act = (method, args = {}) => request(method, args).catch(onError);
const theme = settings => { const selected = settings.dark ? settings.darkTheme : settings.lightTheme; applyTheme({ dark: settings.dark, theme: selected }); canvas2d?.draw(); viewport3d?.draw(); };
const agentChanged = agent => {
  if (!currentAgent || (agent.configurationRevision ?? 0) >= (currentAgent.configurationRevision ?? 0)) currentAgent = agent;
  boot.settings.agent = currentAgent; for (const { panel } of chats.values()) panel.configure(currentAgent);
};
const settings = () => settingsDialog({ settings: boot.settings, request, changed: value => { theme(value); agentChanged(value.agent); }, onError, anchor: rail });
const assets = new AssetCache(request, () => { canvas2d?.draw(); viewport3d?.assetsChanged(); }, onError);
const inspector = new Inspector(inspectorHost, { request, onError, pointView: value => viewport3d?.pointView(value) });
let communityPage;
const community = () => {
  if (page === 'community') return;
  page = 'community';
  renderLayout();
};
const recentChanged = value => { boot.recent = value; };
async function showRecents() {
  if (promptStarting || page !== 'home') return;
  try {
    const current = await request('app.bootstrap');
    if (promptStarting || page !== 'home') return;
    boot.recent = current.recent; page = 'recents'; renderLayout();
  }
  catch (error) { onError(error); }
}
let accountModal;
const account = (initial = 'account') => accountModal = accountDialog({ request, onError, state: connections, initial });
inspector.onUpdate = () => viewport3d?.setPlacementMode(inspector.mode === 'print');
inspector.onAccount = () => account('devices');
const layerBar = fdmLayerBar(inspector.fdmState, () => {
  const { layer, show, layerMode } = inspector.fdmState;
  viewport3d?.fdmLayer(layer, show, layerMode);
});
function updateLayerBar() {
  const job = workspace?.fdm?.job;
  const active = page === 'workspace' && uses3d() && !camView?.enabled && !workspace.proposalId
    && job && !job.stale && job.id === inspector.fdmState.previewJob && viewport3d?.fdm.jobId === job.id;
  layerBar.update(active ? viewport3d.fdm.layers : 0);
  if (active) viewControls.hidden = true;
}
inspector.fdmView = {
  async show(job) {
    try {
      ensureGpuViewport();
      const frozen = workspace.id, data = await request('fdm.preview', { jobId: job.id });
      if (workspace?.id !== frozen || workspace.fdm?.job?.id !== job.id) return;
      viewport3d.fdmPreview(job, data, workspace.fdm.slots, inspector.fdmState.show);
      Object.assign(inspector.fdmState, { previewJob: job.id, layer: data.layers, layerMode: 'cumulative' }); updateLayerBar(); inspector.update(workspace);
    } catch (error) { onError(error); }
  },
  layer: (index, show, mode) => viewport3d?.fdmLayer(index, show, mode),
  hide() { viewport3d?.fdmPreview(null); inspector.fdmState.previewJob = null; updateLayerBar(); renderViewControls(uses3d()); inspector.update(workspace); }
};
function ensureGpuViewport() {
  if (!viewport3d) viewport3d = new Viewport3d(glCanvas, { request, assets, onError, placementHandle });
  if (!camView) camView = new CamView(glCanvas, { runtime: viewport3d.runtime, request, onError });
}
function activateCanvas() {
  const three = uses3d(), cam = camView?.enabled;
  canvas.hidden = Boolean(three || cam); glCanvas.hidden = !three && !cam;
  glCanvas.setAttribute('aria-label', cam ? '二维加工画布' : '三维画布');
  if (cam) { viewport3d.setActive(false); viewport3d.runtime.activate('cam'); } else viewport3d?.setActive(three);
  updateLayerBar();
}
const fitCanvas = () => camView?.enabled ? camView.fit() : uses3d() ? viewport3d?.fit() : canvas2d.fit();
inspector.camView = async (enabled, fraction = 1) => {
  try {
    if (enabled) ensureGpuViewport();
    await camView?.show(enabled, workspace, fraction); activateCanvas();
    if (uses3d()) viewport3d?.update(workspace); else if (!camView?.enabled) canvas2d.resize();
  } catch (error) { onError(error); }
};
const uses3d = () => !camView?.enabled && workspace?.view.mode !== 'surface' && workspace?.view.mode !== 'layout' && Boolean(workspace?.scene.space3d?.nodes?.length);
function setCanvasTool(tool) {
  if (uses3d()) viewport3d?.setTool(tool);
  else if (!camView?.enabled) canvas2d.tool = tool;
  syncCanvasTools();
}
function syncCanvasTools() {
  const tool = uses3d() ? viewport3d?.tool : camView?.enabled ? null : canvas2d.tool;
  for (const button of tools.querySelectorAll('[data-canvas-tool]')) {
    const selected = button.dataset.canvasTool === tool;
    button.classList.toggle('active', selected);
    button.setAttribute('aria-pressed', String(selected));
  }
}
const toolButton = (name, label, action) => button(icon(name), action, 'icon-button', { title: label, 'aria-label': label });
function chatFor(id) {
  if (!chats.has(id)) {
    const container = el('section', { className: 'chat-container' });
    const panel = new ChatPanel(container, { request, onError, agent: boot.settings.agent, onAgentChanged: agentChanged,
      onSettings: settings, onClose: () => setChat(false), onStart: text => startPrompt(text, ['global', 'starting'].includes(id) ? { container, panel } : null) });
    if (id === 'global') panel.scope.textContent = '全局对话';
    chats.set(id, { container, panel });
  }
  return chats.get(id);
}
function showWorkspace(value) {
  if (!value) return;
  if (page === 'workspace' && renderedId !== value.id) chatOpen.set(renderedId, chatVisible);
  if (page !== 'workspace' || renderedId !== value.id) chatVisible = chatOpen.get(value.id) ?? false;
  workspace = value; renderedId = value.id; page = 'workspace';
  startFailure.hidden = true; tools.hidden = false; canvasContext.hidden = false;
  canvasLoading.querySelector('p').textContent = '正在更新作品';
  renderLayout(); updateWorkspace();
}
async function openPrintSample() {
  const source = await request('studio.new');
  showWorkspace(source);
  await request('fdm.sample', stamp(source));
}
function updateWorkspace() {
  if (!workspace || page !== 'workspace') return;
  const editing = viewport.querySelector('.inline-text-editor');
  if (editing && (editing.dataset.workspace !== workspace.id || editing.dataset.revision !== String(workspace.revision) || workspace.readOnly)) editing.remove();
  assets.activate({ id: workspace.id, proposalId: workspace.proposalId });
  canvas2d.update(workspace);
  camView?.invalidate(workspace);
  const three = uses3d();
  if (three) {
    try { ensureGpuViewport(); } catch (error) { onError(error); }
    viewport3d?.update(workspace);
  } else viewport3d?.update(workspace);
  if (inspector.fdmState.previewJob && !viewport3d?.fdm.previewing) inspector.fdmState.previewJob = null;
  activateCanvas();
  inspectorHost.hidden = Boolean(workspace.proposalId);
  inspector.update(workspace); creation.update(); constrainChat();
  const chat = chatFor(workspace.id); if (!chatHost.contains(chat.container)) chatHost.replaceChildren(splitter, chat.container);
  chat.panel.updateWorkspace(workspace);
  canvasLoading.hidden = !workspace.busy || Boolean(workspace.proposalId);
  banner.hidden = !workspace.proposalId;
  renderViewControls(three);
  if (workspace.proposalId) banner.replaceChildren(el('strong', {}, '生成预览 · 尚未应用'), button('拒绝', () => act('proposal.reject', { id: workspace.proposalId })),
    button(workspace.proposal?.kind === 'model' ? '应用到工程' : '应用到画布', () => act('proposal.apply', { id: workspace.proposalId }), 'primary', { disabled: workspace.busy || chat.panel.busy }));
  if (workspace.proposalId) {
    tools.replaceChildren(toolButton('fit', '适合画布 · F', () => viewport3d?.fit()));
    canvasContext.replaceChildren();
    return;
  }
  const views = workspace.view.assemblySteps?.length ? ['whole', 'layout', 'explode', 'assembly'] : [];
  tools.replaceChildren(...['select', 'pan'].map((tool, index) => {
    const control = toolButton(tool, index === 0 ? '选择 · V' : '平移 · H', () => setCanvasTool(tool));
    control.dataset.canvasTool = tool;
    return control;
  }),
    toolButton('fit', '适合画布 · F', fitCanvas),
    button(icon('undo'), () => act('studio.undo'), 'icon-button', { 'aria-label': '撤销', title: '撤销 · ⌘Z', disabled: !workspace.canUndo || workspace.readOnly }),
    button(icon('redo'), () => act('studio.redo'), 'icon-button', { 'aria-label': '重做', title: '重做 · ⇧⌘Z', disabled: !workspace.canRedo || workspace.readOnly }),
    ...views.map(mode => button(({ whole: '整体', layout: '排版', explode: '爆炸', assembly: '装配' })[mode], () => act('studio.view', { mode }), workspace.view.mode === mode ? 'active' : '')));
  const primary = [...tools.children]; tools.replaceChildren(el('div', { className: 'toolbar-group' }, primary.slice(0, 3)), el('div', { className: 'toolbar-group' }, primary.slice(3, 5)), el('div', { className: 'toolbar-group' }, primary.slice(5)));
  syncCanvasTools();
  const object = workspace.scene.objects.find(o => o.id === workspace.selection?.objectId);
  if (object && !three) {
    const bounds = artworkBounds(object), angle = Math.atan2(object.transform[1], object.transform[0]) * 180 / Math.PI;
    const properties = el('details', { className: 'canvas-dimensions' }, el('summary', {}, '尺寸'),
      el('div', { className: 'canvas-dimension-popover' }, el('span', {}, `W ${bounds.width.toFixed(1)} mm`), el('span', {}, `H ${bounds.height.toFixed(1)} mm`),
        el('span', {}, `旋转 ${angle.toFixed(1)}°`), button('编辑属性', () => { inspector.setMode('edit'); properties.open = false; inspectorHost.querySelector('input,textarea')?.focus(); })));
    tools.append(properties);
  }
  canvasContext.replaceChildren();
  if (!three) {
    canvasContext.append(button(workspace.layout?.locked ? '材料已固定' : '材料定位', () => { inspector.setMode('process'); const photo = inspector.content.querySelector('.photo-controls'); if (photo) { photo.open = true; photo.scrollIntoView({ block: 'start' }); } }, 'text-button'));
    if (workspace.layout?.photo) canvasContext.append(button(icon('image'), () => { canvas2d.photoVisible = canvas2d.photoVisible === false; canvas2d.draw(); updateWorkspace(); }, 'icon-button', { 'aria-label': '显示定位照片', 'aria-pressed': String(canvas2d.photoVisible !== false) }));
  }
}
function renderViewControls(three) {
  const view = workspace.view, steps = view.assemblySteps || [];
  viewControls.hidden = Boolean(workspace.proposalId || !three || !layerBar.node.hidden || !['explode', 'assembly'].includes(view.mode));
  viewControls.replaceChildren(); if (viewControls.hidden) return;
  const frozen = stamp(workspace), commit = patch => request('studio.view', { ...frozen, mode: view.mode, ...patch }).catch(error => {
    if (workspace.id === frozen.workspaceId) viewport3d?.previewView(); onError(error);
  });
  if (view.mode === 'explode') {
    const range = el('input', { type: 'range', min: 0, max: 1, step: .01, value: view.explosion, 'aria-label': '爆炸程度', 'aria-valuetext': `${Math.round(view.explosion * 100)}%`, disabled: workspace.readOnly });
    const value = el('output', {}, `${Math.round(view.explosion * 100)}%`);
    const preview = () => { value.textContent = `${Math.round(Number(range.value) * 100)}%`; range.setAttribute('aria-valuetext', value.textContent); viewport3d?.previewView({ explosion: Number(range.value) }); };
    const cancel = () => { range.value = view.explosion; preview(); };
    range.addEventListener('input', preview); range.addEventListener('change', () => commit({ explosion: Number(range.value) }));
    range.addEventListener('pointercancel', cancel);
    range.addEventListener('keydown', event => { if (event.key === 'Escape') { event.preventDefault(); cancel(); } });
    viewControls.append(el('span', {}, '拆解'), range, value);
  } else {
    const step = Math.min(view.assemblyStep, Math.max(0, steps.length - 1));
    viewControls.append(button(icon('back'), () => commit({ assemblyStep: step - 1 }), 'icon-button', { 'aria-label': '上一步装配', title: '上一步装配', disabled: workspace.readOnly || step === 0 }),
      el('output', { 'aria-label': '装配步骤' }, `${step + 1} / ${steps.length} · ${steps[step]?.label || '没有装配步骤'}`),
      button(el('span', { className: 'next-step' }, icon('back')), () => commit({ assemblyStep: step + 1 }), 'icon-button', { 'aria-label': '下一步装配', title: '下一步装配', disabled: workspace.readOnly || step >= steps.length - 1 }));
  }
}
function renderTabs(items = boot?.tabs || []) {
  if (boot) boot.tabs = items;
  tabs.replaceChildren(...items.map(item => el('div', { 'data-project-id': item.id, className: `project-tab${workspace?.id === item.id && page === 'workspace' ? ' active' : ''}` },
    button([...(item.dirty ? [el('span', { className: 'project-dot', 'aria-label': '未保存' })] : []), el('span', {}, item.title || '未命名作品')], () => request('studio.switch', { id: item.id }).then(showWorkspace).catch(onError)),
    button(icon('close'), () => closeProject(item), 'tab-close', { 'aria-label': `关闭 ${item.title}` }))));
}
async function closeProject(item) {
  if (workspace?.id !== item.id) { try { showWorkspace(await request('studio.switch', { id: item.id })); } catch (error) { onError(error); return; } }
  const frozen = stamp(workspace);
  showDialog('关闭工程', notice(item.dirty ? `“${item.title}”有未保存修改，关闭后会丢失这些修改。` : `关闭“${item.title}”的当前视图，工程文件仍会保留。`), [
    { label: '取消', cancel: true, run: close => close() },
    ...(item.dirty ? [{ label: '保存并关闭', primary: true, run: async close => { try { await request('studio.save', frozen); const value = await request('studio.close', { ...frozen, confirmed: true }); close(); workspace = value; value ? showWorkspace(value) : showHome(); } catch (error) { onError(error); } } }] : []),
    { label: '关闭', run: async close => { try { const value = await request('studio.close', { ...frozen, confirmed: true }); close(); workspace = value; value ? showWorkspace(value) : showHome(); } catch (error) { onError(error); } } }
  ]);
}
async function showHome() {
  if (promptStarting) return;
  if (document.querySelector('.community-view')?.dataset.busy === 'true') { onError(new Error('社区操作正在处理，请先取消并等待结束。')); return; }
  try {
    const current = await request('app.bootstrap');
    boot.recent = current.recent; boot.tabs = current.tabs;
    if (page === 'workspace' && workspace) chatOpen.set(workspace.id, chatVisible);
    viewport.querySelector('.inline-text-editor')?.remove();
    page = 'home'; chatVisible = chatOpen.get('global') ?? false; renderLayout();
  } catch (error) { onError(error); }
}
const creation = new CreationPanel({ rail, host: creationHost, workspace: () => workspace, catalog: () => boot.artwork,
  request, onError, draw: setCanvasTool, text: () => textDialog(), image: () => act('artwork.image'),
  ink: editing => { const object = workspace?.scene.objects.find(o => o.id === workspace.selection?.objectId);
    inkEditor({ workspace, ...(editing ? { objectId: object?.id } : {}), request, onError, drafts: inkDrafts }).catch(onError); },
  model: () => modelImportDialog({ workspace, capabilities: boot.capabilities, request, onError }), changed: () => { constrainChat(); canvas2d?.resize(); } });
async function startPrompt(text, globalChat) {
  if (promptStarting) return;
  if (!globalChat && page !== 'starting') { startingChat = null; chats.delete('starting'); }
  promptStarting = true;
  startingChat = globalChat || startingChat || chatFor('starting');
  const chat = startingChat;
  // Render the empty creation space synchronously, before any host/model await.
  // This is UI state only: no fabricated SDK project, scene or revision.
  chat.panel.workspace = null; chat.panel.scope.textContent = '正在创建工程';
  chat.panel.initialPrompt(text);
  page = 'starting'; updateLayerBar(); chatVisible = true; renderedId = undefined;
  canvas.hidden = true; glCanvas.hidden = true; tools.hidden = true; canvasContext.hidden = true; viewControls.hidden = true;
  inspectorHost.hidden = true; banner.hidden = true; startFailure.hidden = true; canvasLoading.hidden = false;
  canvasLoading.querySelector('p').textContent = '正在创建创作空间';
  renderLayout(); topbar.querySelectorAll('button').forEach(b => { if (b !== chatToggle) b.disabled = true; });
  try {
    const result = await request('studio.startFromPrompt', { text });
    chats.set(result.workspace.id, chat); chats.delete('starting');
    if (chats.get('global')?.panel === chat.panel) chats.delete('global');
    startingChat = null;
    promptStarting = false; topbar.querySelectorAll('button').forEach(b => { b.disabled = false; });
    chatOpen.set(result.workspace.id, true); showWorkspace(result.workspace); setChat(true);
    chat.panel.setBusy(false);
    await chat.panel.send(text, { recorded: true });
  } catch (error) {
    chat.panel.failedInitial(text, error);
    canvasLoading.hidden = true;
    startFailure.replaceChildren(el('strong', {}, '创作空间未能创建'), el('p', {}, error.message), notice('原需求已保留在右侧，可修改后重试。'));
    startFailure.hidden = false; onError(error);
  } finally {
    promptStarting = false; topbar.querySelectorAll('button').forEach(b => { b.disabled = false; });
  }
}
function setChat(value) {
  chatVisible = value; chatOpen.set(page === 'workspace' ? workspace.id : page === 'starting' ? 'starting' : 'global', value);
  chatHost.hidden = !value; chatToggle?.setAttribute('aria-expanded', String(value)); chatToggle?.classList.toggle('active', value);
  constrainChat();
}
function renderLayout() {
  if (page !== 'workspace') viewport3d?.setActive(false);
  communityPage?.dispose();
  communityPage = undefined;
  home?.dispose(); home = null;
  creation.closeMenu(); body.replaceChildren(rail); rail.replaceChildren();
  if (page === 'workspace' || page === 'starting') {
    if (page === 'workspace') rail.append(...creation.buttons(toolButton));
    body.append(creationHost, studio); creationHost.hidden = page === 'starting' || !creation.open;
    if (page === 'starting') chatHost.replaceChildren(splitter, startingChat.container);
  } else {
    rail.append(toolButton('home', '首页', showHome), toolButton('community', '社区', community), toolButton('device', '账户与设备', () => account('devices')));
    const active = rail.querySelector(`[aria-label="${page === 'community' ? '社区' : '首页'}"]`);
    active.classList.add('active'); active.setAttribute('aria-current', 'page');
    if (page === 'community') {
      const host = el('section'); body.append(host);
      communityPage = communityDialog({ request, onError, workspace, onWorkspace: showWorkspace, account: () => account('services'),
        communityMcp: connections?.account?.config?.communityMcp, coversAvailable: true, modelModes: boot.capabilities?.scene3d?.gltfImportModes, host, onBack: showHome });
    } else if (page === 'recents') body.append(recentView({ recent: boot.recent, request, onError, onWorkspace: showWorkspace, onRecentChanged: recentChanged, onBack: showHome }));
    else { home = homeView({ examples: boot.examples, recent: boot.recent, request, onError, onWorkspace: showWorkspace, onCommunity: community, onPrompt: startPrompt, onRecents: showRecents, onRecentChanged: recentChanged,
      onPrintSample: boot.capabilities?.scene3d?.gltfImportModes?.includes('strict') ? openPrintSample : undefined }); body.append(home); }
    creationHost.hidden = true;
    const global = chatFor('global'); chatHost.replaceChildren(splitter, global.container);
  }
  rail.append(el('div', { className: 'rail-spacer' }), toolButton('user', '我的', () => account('account')), toolButton('settings', '设置', settings));
  body.append(chatHost); setChat(chatVisible); renderTabs();
}
function textDialog(object) {
  if (!workspace || workspace.readOnly) return;
  inlineTextEditor({ viewport, canvas2d, object, workspace, request, onError });
}
function constrainChat(preferred) {
  let stored = 320; try { stored = Number(localStorage.getItem('cavo-assistant-width')) || 320; } catch {}
  const available = body.clientWidth - 64 - (creation.open ? 244 : 0) - 320 - (chatVisible ? 280 : 0);
  const inspectorWidth = Math.max(236, Math.min(320, available));
  inspectorHost.style.setProperty('--inspector-width', `${inspectorWidth}px`);
  const reserved = 64 + (page === 'workspace' ? (inspectorHost.hidden ? 0 : inspectorWidth) + (creation.open ? 244 : 0) + 320 : 420);
  const max = Math.max(280, Math.min(560, body.clientWidth - reserved));
  const value = Math.max(280, Math.min(max, preferred ?? stored));
  document.documentElement.style.setProperty('--chat-width', `${value}px`);
  splitter.setAttribute('aria-valuemin', '280'); splitter.setAttribute('aria-valuemax', String(max)); splitter.setAttribute('aria-valuenow', String(value));
  splitter.setAttribute('aria-valuetext', `AI 助手宽度 ${value} 像素`);
  return value;
}
function bindSplitter() {
  const commit = value => { constrainChat(value); try { localStorage.setItem('cavo-assistant-width', String(value)); } catch {} };
  let drag;
  const end = cancelled => { if (!drag) return; cancelled ? constrainChat(drag.width) : commit(chatHost.getBoundingClientRect().width); drag = null; document.body.classList.remove('splitter-active'); };
  splitter.addEventListener('pointerdown', event => { drag = { x: event.clientX, width: chatHost.getBoundingClientRect().width }; splitter.focus({ preventScroll: true }); splitter.setPointerCapture(event.pointerId); document.body.classList.add('splitter-active'); });
  splitter.addEventListener('pointermove', event => { if (drag) constrainChat(drag.width + drag.x - event.clientX); });
  splitter.addEventListener('lostpointercapture', () => end(true));
  splitter.addEventListener('pointerup', () => end(false)); splitter.addEventListener('pointercancel', () => end(true));
  splitter.addEventListener('dblclick', () => commit(320)); splitter.addEventListener('keydown', event => {
    if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') { event.preventDefault(); commit(chatHost.getBoundingClientRect().width + (event.key === 'ArrowLeft' ? 10 : -10)); }
    if (event.key === 'Escape') { event.preventDefault(); end(true); }
    if (event.key === 'Home') { event.preventDefault(); commit(280); }
    if (event.key === 'End') { event.preventDefault(); commit(Number(splitter.getAttribute('aria-valuemax'))); }
  });
  window.addEventListener('resize', () => constrainChat());
}
window.cavo.onEvent(event => {
  if (event.type === 'workspace') { if (page === 'workspace' && event.payload && renderedId !== event.payload.id) showWorkspace(event.payload); else { workspace = event.payload; if (page === 'workspace' && workspace) updateWorkspace(); } }
  else if (event.type === 'tabs') renderTabs(event.payload);
  else if (event.type === 'agent') { const chat = chats.get(event.payload.projectId); chat?.panel.event(event.payload); }
  else if (event.type === 'conversation_adopted') { chatOpen.set(event.payload.targetId, chatOpen.get(event.payload.sourceId) ?? chatVisible); const source = chats.get(event.payload.sourceId); if (source) chatFor(event.payload.targetId).panel.restore(source.panel.exportState()); }
  else if (event.type === 'account' && connections) {
    connections.account = event.payload;
    accountModal?.update(connections);
    communityPage?.updateCommunity(event.payload.config?.communityMcp);
  }
  else if (event.type === 'device') {
    const cameraChanged = JSON.stringify(inspector.deviceState?.camera) !== JSON.stringify(event.payload.camera);
    if (connections) connections.device = event.payload; inspector.deviceState = event.payload;
    if (workspace && (inspector.mode === 'process' || cameraChanged)) inspector.update(workspace);
  }
  else if (event.type === 'host_error') { onError(event.payload); for (const { panel } of chats.values()) panel.setBusy(false); }
});
document.addEventListener('keydown', event => {
  const typing = event.target.closest('input,textarea,select,[contenteditable=true],.fdm-layer-bar');
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 's') { event.preventDefault(); if (workspace && page !== 'starting') act('studio.save'); }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'j') { event.preventDefault(); setChat(!chatVisible); return; }
  if (typing || page !== 'workspace') return;
  if (event.key === 'Escape' && viewport3d?.cancelPlacement()) return;
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'a' && glCanvas.hidden && !camView?.enabled && !workspace.readOnly) {
    event.preventDefault(); act('studio.select', { objectIds: canvas2d.objects.slice(0, 256).map(o => o.id) });
  }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'd' && !workspace.readOnly) {
    event.preventDefault(); const ids = selectedIds(workspace); if (ids.length) act('artwork.batch', { action: 'duplicate', ids });
  }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'z') { event.preventDefault(); act(event.shiftKey ? 'studio.redo' : 'studio.undo'); }
  else if (!event.metaKey && !event.ctrlKey) {
    if (event.key.toLowerCase() === 't') textDialog(); if (event.key.toLowerCase() === 'v') setCanvasTool('select');
    if (event.key.toLowerCase() === 'h') setCanvasTool('pan'); if (event.key.toLowerCase() === 'f') fitCanvas();
    if (event.code === 'Space') { event.preventDefault(); canvas2d.space = true; }
  }
});
document.addEventListener('keyup', event => { if (event.code === 'Space') canvas2d.space = false; });
async function initialize() {
  root.replaceChildren(el('div', { className: 'canvas-loading' }, el('div', { className: 'brand-status', role: 'status' }, el('span', { className: 'brand-v', 'aria-hidden': 'true' }), el('p', {}, '正在打开创作空间'))));
  boot = await request('app.bootstrap'); workspace = boot.workspace;
  if (boot.settings.agent?.connectionError) onError(new Error(boot.settings.agent.connectionError));
  agentChanged(boot.settings.agent);
  connections = boot.connections; inspector.deviceState = connections.device;
  inspector.catalog = boot.artwork;
  theme(boot.settings);
  topbar.append(button(['ca', el('span', {}, 'v'), 'o'], showHome, 'brand', { 'aria-label': '首页' }), tabs,
    toolButton('open', '工程菜单', () => projectDialog({ workspace, request, onWorkspace: showWorkspace, onError, onModel: creation.model })),
    toolButton('add', '新建作品', () => request('studio.new').then(showWorkspace).catch(onError)),
    chatToggle = toolButton('chat', 'AI 助手', () => setChat(!chatVisible)));
  viewport.append(canvas, glCanvas, placementHandle, tools, canvasContext, viewControls, layerBar.node, banner, canvasLoading, startFailure); studio = el('section', { className: 'workspace' }, viewport, inspectorHost); chatHost.append(splitter);
  root.replaceChildren(topbar, body);
  canvas2d = new Canvas2d(canvas, { request, assets, onError, onSelection: (object, editing) => { if (editing) textDialog(object); } });
  bindSplitter(); renderLayout(); if (workspace) showWorkspace(workspace);
  if (boot.settings.agent?.configured) void request('agent.models').then(agentChanged).catch(onError);
}
initialize().catch(error => { root.replaceChildren(el('section', { className: 'home' }, el('h1', {}, 'Cavo 暂时无法启动'), el('pre', { className: 'error-message' }, error.message))); });
