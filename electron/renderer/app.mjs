import { el, button, icon, notice, showDialog } from './dom.mjs';
import { applyTheme } from './themes.mjs';
import { AssetCache } from './artwork.mjs';
import { Canvas2d } from './canvas2d.mjs';
import { Viewport3d } from './viewport3d.mjs';
import { ChatPanel } from './chat.mjs';
import { Inspector, stamp } from './inspector.mjs';
import { homeView } from './home.mjs';
import { settingsDialog } from './settings.mjs';
import { nativeRequest } from './bridge.mjs';
import { inkEditor } from './ink.mjs';
import { accountDialog, communityDialog } from './connections.mjs';
import { selectedIds } from './selection.mjs';
import { projectDialog } from './projects.mjs';
import { modelImportDialog } from './models.mjs';

let boot, workspace, connections, canvas2d, viewport3d, page = 'home', chatVisible = true, studio;
const chats = new Map();
const inkDrafts = new Map();
const root = document.querySelector('#app'), body = el('div', { className: 'body' }), tabs = el('nav', { className: 'tabs', 'aria-label': '工程' });
const topbar = el('header', { className: 'topbar' }), rail = el('nav', { className: 'rail', 'aria-label': '工具' });
const viewport = el('div', { className: 'viewport-wrap' }), canvas = el('canvas', { 'aria-label': '二维画布' }), glCanvas = el('canvas', { 'aria-label': '三维画布', hidden: true });
const tools = el('div', { className: 'canvas-tools', role: 'toolbar', 'aria-label': '画布工具' });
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
const settings = () => settingsDialog({ settings: boot.settings, request, changed: theme, onError });
const assets = new AssetCache(request, () => { canvas2d?.draw(); viewport3d?.rebuildArtworks(); viewport3d?.draw(); }, onError);
const inspector = new Inspector(inspectorHost, { request, onError, pointView: value => viewport3d?.pointView(value) });
const account = () => accountDialog({ request, onError, state: connections });
inspector.onAccount = account;
inspector.camView = async (enabled, fraction = 1) => {
  try {
    await canvas2d.showCam(enabled, fraction);
    const three = uses3d(); canvas.hidden = three; glCanvas.hidden = !three;
    if (three) viewport3d?.update(workspace);
    else { canvas2d.resize(); if (canvas2d.needsCamFit) { canvas2d.fit(); canvas2d.needsCamFit = false; } }
  } catch (error) { onError(error); }
};
const uses3d = () => !canvas2d.camPreview && workspace.view.mode !== 'surface' && workspace.view.mode !== 'layout' && Boolean(workspace.scene.space3d?.nodes?.length);
const toolButton = (name, label, action) => button(icon(name), action, 'icon-button', { title: label, 'aria-label': label });
function chatFor(id) {
  if (!chats.has(id)) {
    const container = el('section', { className: 'chat-container' });
    const panel = new ChatPanel(container, { request, onError, onSettings: settings });
    chats.set(id, { container, panel });
  }
  return chats.get(id);
}
function showWorkspace(value) {
  if (!value) return;
  workspace = value; page = 'workspace'; renderLayout(); updateWorkspace();
}
function updateWorkspace() {
  if (!workspace || page !== 'workspace') return;
  canvas2d.update(workspace);
  const three = uses3d();
  canvas.hidden = three; glCanvas.hidden = !three;
  if (three) {
    if (!viewport3d) { try { viewport3d = new Viewport3d(glCanvas, { request, assets, onError }); } catch (error) { onError(error); } }
    viewport3d?.update(workspace);
  }
  inspector.update(workspace);
  const chat = chatFor(workspace.id); if (chatHost.firstChild !== chat.container) chatHost.replaceChildren(chat.container);
  chat.panel.updateWorkspace(workspace);
  banner.hidden = !workspace.proposalId;
  if (workspace.proposalId) banner.replaceChildren(el('strong', {}, '生成预览 · 尚未应用'), button('拒绝', () => act('proposal.reject', { id: workspace.proposalId })),
    button('应用到画布', () => act('proposal.apply', { id: workspace.proposalId }), 'primary', { disabled: workspace.busy || chat.panel.busy }));
  const views = workspace.scene.space3d?.nodes?.length ? ['whole', 'layout', 'explode', 'assembly'] : [];
  tools.replaceChildren(toolButton('select', '选择 · V', () => { canvas2d.tool = 'select'; }), toolButton('pan', '平移 · H', () => { canvas2d.tool = 'pan'; }),
    toolButton('fit', '适合画布 · F', () => three ? viewport3d?.fit() : canvas2d.fit()),
    button(icon('undo'), () => act('studio.undo'), 'icon-button', { 'aria-label': '撤销', title: '撤销 · ⌘Z', disabled: !workspace.canUndo || workspace.readOnly }),
    button(icon('redo'), () => act('studio.redo'), 'icon-button', { 'aria-label': '重做', title: '重做 · ⇧⌘Z', disabled: !workspace.canRedo || workspace.readOnly }),
    ...views.map(mode => button(({ whole: '整体', layout: '排版', explode: '爆炸', assembly: '装配' })[mode], () => act('studio.view', { mode }), workspace.view.mode === mode ? 'active' : '')));
  if (workspace.view.mode === 'explode' || workspace.view.mode === 'assembly') {
    const explode = workspace.view.mode === 'explode';
    const range = el('input', { type: 'range', min: 0, max: explode ? 1 : 5, step: explode ? .05 : 1, value: explode ? workspace.view.explosion : workspace.view.assemblyStep, 'aria-label': explode ? '爆炸程度' : '装配步骤', style: 'width:75px' });
    range.addEventListener('input', () => act('studio.view', { mode: workspace.view.mode, [explode ? 'explosion' : 'assemblyStep']: Number(range.value) })); tools.append(range);
  }
}
function renderTabs(items = boot?.tabs || []) {
  if (boot) boot.tabs = items;
  tabs.replaceChildren(...items.map(item => el('div', { className: `project-tab${workspace?.id === item.id && page === 'workspace' ? ' active' : ''}` },
    button(`${item.dirty ? '• ' : ''}${item.title || '未命名作品'}`, () => request('studio.switch', { id: item.id }).then(showWorkspace).catch(onError)),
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
  try {
    const current = await request('app.bootstrap');
    boot.recent = current.recent; boot.tabs = current.tabs;
    page = 'home'; renderLayout();
  } catch (error) { onError(error); }
}
function renderLayout() {
  body.replaceChildren(rail); rail.replaceChildren();
  rail.append(toolButton('home', '首页', showHome));
  if (page === 'workspace') {
    rail.append(toolButton('text', '添加文字 · T', () => textDialog()), toolButton('image', '图片与手绘', imageMenu),
      toolButton('shape', '图形', shapeDialog), toolButton('model', '导入 GLB 模型', () => modelImportDialog({ workspace, capabilities: boot.capabilities, request, onError })));
    body.append(studio);
    chatHost.hidden = !chatVisible; splitter.hidden = !chatVisible;
  } else body.append(homeView({ examples: boot.examples, recent: boot.recent, request, onError, onWorkspace: showWorkspace,
    onPrompt: async text => { const result = await request('studio.startFromPrompt', { text }); showWorkspace(result.workspace); chatVisible = true; renderLayout(); await chatFor(workspace.id).panel.send(text); } }));
  rail.append(el('div', { className: 'rail-spacer' }), toolButton('open', '打开工程', () => request('studio.open').then(showWorkspace).catch(onError)),
    toolButton('save', '保存 · ⌘S', () => act('studio.save')), toolButton('community', '社区', () => communityDialog({ request, onError, workspace, onWorkspace: showWorkspace, account })),
    toolButton('device', '账户与设备', account), toolButton('settings', '设置', settings));
  renderTabs();
}
function imageMenu() {
  const object = workspace?.scene.objects.find(o => o.id === workspace.selection?.objectId);
  showDialog('图片', close => el('div', { className: 'stack' }, button('导入图片', () => { close(); act('artwork.image'); }),
    button('新建手绘', () => { close(); inkEditor({ workspace, request, onError, drafts: inkDrafts }).catch(onError); }),
    ...(object?.extensions?.cavoInkDrawing ? [button('继续编辑手绘', () => { close(); inkEditor({ workspace, objectId: object.id, request, onError, drafts: inkDrafts }).catch(onError); })] : [])));
}
function textDialog(object) {
  if (!workspace || workspace.readOnly) return;
  const frozen = stamp(workspace), text = el('textarea', { rows: 3, value: object?.content || '', placeholder: '输入文字', autofocus: true });
  showDialog(object ? '编辑文字' : '添加文字', text, [
    { label: '取消', cancel: true, run: close => close() },
    { label: object ? '更新' : '添加', primary: true, run: async close => { try { await request('artwork.text', { ...frozen, objectId: object?.id, text: text.value }); close(); } catch (error) { onError(error); } } }
  ]);
}
function shapeDialog() {
  if (!workspace || workspace.readOnly) return;
  const frozen = stamp(workspace);
  showDialog('图形', close => el('div', { className: 'stack' }, el('div', { className: 'row' }, button('绘制矩形', () => { canvas2d.tool = 'rectangle'; close(); }),
    button('绘制椭圆', () => { canvas2d.tool = 'ellipse'; close(); })),
    ...(boot.artwork?.patterns || []).map(pattern => button(pattern.label, () => { close(); act('artwork.pattern', { ...frozen, key: pattern.key }); }))), []);
}
function bindSplitter() {
  const width = value => { const clamped = Math.max(275, Math.min(450, value, innerWidth - 850)); document.documentElement.style.setProperty('--chat-width', `${clamped}px`); };
  let drag;
  splitter.addEventListener('pointerdown', event => { drag = { x: event.clientX, width: chatHost.getBoundingClientRect().width }; splitter.setPointerCapture(event.pointerId); });
  splitter.addEventListener('pointermove', event => { if (drag) width(drag.width + drag.x - event.clientX); });
  splitter.addEventListener('pointerup', () => { drag = null; }); splitter.addEventListener('pointercancel', () => { if (drag) width(drag.width); drag = null; });
  splitter.addEventListener('dblclick', () => width(320)); splitter.addEventListener('keydown', event => { if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') { event.preventDefault(); width(chatHost.getBoundingClientRect().width + (event.key === 'ArrowLeft' ? 10 : -10)); } if (event.key === 'Escape' && drag) { width(drag.width); drag = null; } });
}
window.cavo.onEvent(event => {
  if (event.type === 'workspace') { workspace = event.payload; if (page === 'workspace' && workspace) updateWorkspace(); }
  else if (event.type === 'tabs') renderTabs(event.payload);
  else if (event.type === 'agent') { const chat = chats.get(event.payload.projectId); chat?.panel.event(event.payload); }
  else if (event.type === 'conversation_adopted') { const source = chats.get(event.payload.sourceId); if (source) chatFor(event.payload.targetId).panel.restore(source.panel.exportState()); }
  else if (event.type === 'account') { if (connections) connections.account = event.payload; }
  else if (event.type === 'device') {
    const cameraChanged = JSON.stringify(inspector.deviceState?.camera) !== JSON.stringify(event.payload.camera);
    if (connections) connections.device = event.payload; inspector.deviceState = event.payload;
    if (workspace && (inspector.mode === 'process' || cameraChanged)) inspector.update(workspace);
  }
  else if (event.type === 'host_error') { onError(event.payload); for (const { panel } of chats.values()) panel.setBusy(false); }
});
document.addEventListener('keydown', event => {
  const typing = event.target.closest('input,textarea,select,[contenteditable=true]');
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 's') { event.preventDefault(); if (workspace) act('studio.save'); }
  if (typing || page !== 'workspace') return;
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'a' && glCanvas.hidden && !canvas2d.camPreview && !workspace.readOnly) {
    event.preventDefault(); act('studio.select', { objectIds: canvas2d.objects.slice(0, 256).map(o => o.id) });
  }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'd' && !workspace.readOnly) {
    event.preventDefault(); const ids = selectedIds(workspace); if (ids.length) act('artwork.batch', { action: 'duplicate', ids });
  }
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'z') { event.preventDefault(); act(event.shiftKey ? 'studio.redo' : 'studio.undo'); }
  else if (!event.metaKey && !event.ctrlKey) {
    if (event.key.toLowerCase() === 't') textDialog(); if (event.key.toLowerCase() === 'v') canvas2d.tool = 'select';
    if (event.key.toLowerCase() === 'h') canvas2d.tool = 'pan'; if (event.key.toLowerCase() === 'f') glCanvas.hidden ? canvas2d.fit() : viewport3d?.fit();
    if (event.code === 'Space') { event.preventDefault(); canvas2d.space = true; }
  }
});
document.addEventListener('keyup', event => { if (event.code === 'Space') canvas2d.space = false; });
async function initialize() {
  boot = await request('app.bootstrap'); workspace = boot.workspace;
  connections = boot.connections; inspector.deviceState = connections.device;
  inspector.catalog = boot.artwork;
  theme(boot.settings);
  topbar.append(button('cavo', showHome, 'brand', { 'aria-label': 'Cavo 首页' }), tabs,
    button('工程', () => projectDialog({ workspace, request, onWorkspace: showWorkspace, onError }), '', { 'aria-label': '工程菜单' }),
    toolButton('add', '新建作品', () => request('studio.new').then(showWorkspace).catch(onError)),
    toolButton('chat', 'AI 助手', () => { chatVisible = !chatVisible; chatHost.hidden = !chatVisible; splitter.hidden = !chatVisible; }));
  viewport.append(canvas, glCanvas, tools, banner); studio = el('section', { className: 'workspace' }, viewport, inspectorHost, splitter, chatHost);
  root.replaceChildren(topbar, body);
  canvas2d = new Canvas2d(canvas, { request, assets, onError, onSelection: (object, editing) => { if (editing) textDialog(object); } });
  bindSplitter(); renderLayout(); if (workspace) showWorkspace(workspace);
}
initialize().catch(error => { root.replaceChildren(el('section', { className: 'home' }, el('h1', {}, 'Cavo 暂时无法启动'), el('pre', { className: 'error-message' }, error.message))); });
