'use strict';
module.exports = async function modelUiFlow(window) {
  return window.webContents.executeJavaScript(`(${rendererModels})()`);
};
async function rendererModels() {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const state = async () => (await call('app.bootstrap')).workspace;
  const wait = async (predicate, message) => { const until = Date.now() + 10000; while (Date.now() < until) { const value = await predicate(); if (value) return value; await new Promise(resolve => setTimeout(resolve, 20)); } throw new Error(message + ': ' + document.body.textContent.slice(-4000)); };
  const click = (text, root = document) => { const b = [...root.querySelectorAll('button')].find(b => b.textContent.trim() === text); if (!b || b.disabled) throw new Error('missing enabled ' + text); b.click(); };
  const aria = label => document.querySelector(`[aria-label="${label}"]`);
  const input = (element, value) => { if (!element) throw new Error('missing input'); element.value = value; element.dispatchEvent(new Event('input', { bubbles: true })); };
  const field = (label, root = document) => [...root.querySelectorAll('label.field')].find(n => n.firstChild.textContent === label)?.querySelector('input,select');
  const previous = (await state()).id; aria('新建作品').click(); await wait(async () => (await state()).id !== previous, 'new project failed');
  click('编辑');
  aria('工程菜单').click(); aria('导入 GLB 模型').click(); await wait(() => aria('模型导入方式'), 'model options missing');
  const revision = (await state()).revision; click('选择 GLB 文件并导入');
  await wait(async () => document.querySelector('#notifications').textContent.includes('glTF') && !(await state()).readOnly, 'strict mode did not reject unsupported appearance');
  if ((await state()).revision !== revision) throw new Error('strict import mutated project');
  aria('工程菜单').click(); aria('导入 GLB 模型').click(); await wait(() => aria('模型导入方式'), 'second model options missing');
  aria('模型导入方式').value = 'geometryOnly'; aria('模型导入方式').dispatchEvent(new Event('change')); click('选择 GLB 文件并导入');
  let current = await wait(async () => { const s = await state(); return !s.readOnly && s.scene.space3d?.nodes.length === 3 && s; }, 'geometry import missing');
  if (!document.querySelector('.inspector').textContent.includes('gltf-materials-omitted')) throw new Error('SDK warning did not reach UI');
  const assembly = current.selection.nodeId, child = current.scene.space3d.nodes.find(n => n.definitionId);
  aria('选中板件').value = child.id; aria('选中板件').dispatchEvent(new Event('change'));
  await wait(() => field('模型宽度 · mm（等比）'), 'mesh width controls missing');
  input(field('模型宽度 · mm（等比）'), 11); input(field('相对旋转 X · °'), 10); input(field('相对旋转 Y · °'), 20); input(field('相对旋转 Z · °'), 30);
  click('应用模型变换'); current = await wait(async () => { const s = await state(); return !s.readOnly && s.revision > current.revision && s; }, '3-axis transform not applied');
  if (!current.scene.space3d.nodes.find(n => n.id === child.id).localTransform.some((n, i) => Math.abs(n - child.localTransform[i]) > .001)) throw new Error('transform unchanged');
  aria('撤销').click(); current = await wait(async () => { const s = await state(); return !s.readOnly && s.revision > current.revision && s; }, 'model transform undo failed');
  aria('选中板件').value = assembly; aria('选中板件').dispatchEvent(new Event('change'));
  await wait(async () => (await state()).selection.nodeId === assembly, 'group selection missing');
  click('删除所选模型'); await wait(() => document.querySelector('dialog'), 'model delete confirmation missing'); click('删除模型', document.querySelector('dialog footer'));
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.scene.space3d.nodes.length === 0 && s; }, 'SDK subtree delete failed');
  aria('撤销').click(); await wait(async () => (await state()).scene.space3d.nodes.length === 3, 'SDK subtree undo failed');
  aria('首页').click(); await wait(() => document.querySelector('.home'), 'home entry'); aria('社区').click();
  await wait(() => document.querySelector('.community-card .community-cover img')?.naturalWidth > 0, 'community cover did not decode');
  const card = document.querySelector('.community-card');
  const main = card.querySelector('button.community-card-main');
  const clickable = [main, main?.querySelector('img'), main?.querySelector('strong')];
  if (clickable.some(node => !node || getComputedStyle(node).cursor !== 'pointer')
    || [...card.querySelectorAll('button')].some(button => button.textContent.trim() === '查看作品')) {
    throw new Error('community cover and title are not directly actionable');
  }
  const priorToasts = document.querySelector('#notifications').childElementCount;
  main.querySelector('img').click();
  await wait(() => document.querySelector('#notifications').childElementCount > priorToasts, 'direct strict import should reject unsupported appearance');
  click('仅导入几何…', card);
  click('仅导入几何', document.querySelector('dialog footer'));
  current = await wait(async () => { const s = await state(); return s.title === '社区模型素材验收' && !s.readOnly && s; }, 'community model import failed');
  await wait(() => !document.querySelector('dialog'), 'community dialogs did not close');
  if (current.dirty || current.scene.space3d.nodes.length !== 3 || !current.modelImportWarnings?.length) throw new Error('community model not independent saved SDK project');
  return { productionModelModes: true, productionThreeAxisTransform: true, productionSubtreeDeleteUndo: true, productionCommunityModel: true };
}
