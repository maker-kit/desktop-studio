'use strict';
// FDM print chain through the production renderer: real SDK project, real
// PrusaSlicer job, and the virtual printer's receipt. With realModel the
// candidate comes from the configured assistant; otherwise from the labelled sample.
const prompt = '生成一个适合 FDM 打印的双颜色桌面小火箭，主体蓝色，底座橙色，高约 80 mm。主体和底座分成可独立指派耗材的部件，底面平整。';
module.exports = async function fdmFlow(window, { realModel }) {
  // Renderer stacks do not cross executeJavaScript; carry them in the message.
  return window.webContents.executeJavaScript(`(${rendererFdm})(${JSON.stringify({ realModel, prompt })}).catch(error => { throw new Error(error.stack || error.message); })`);
};
async function rendererFdm({ realModel, prompt }) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  const wait = async (predicate, message, timeout = 30000) => {
    const until = Date.now() + timeout;
    while (Date.now() < until) { const value = await predicate(); if (value) return value; await sleep(50); }
    throw new Error(message + ' · ' + document.querySelector('#notifications').textContent + ' · ' + document.body.textContent.slice(-1500));
  };
  const button = (text, root = document) => [...root.querySelectorAll('button')].find(b => b.textContent.trim() === text);
  const click = (text, root = document) => { const b = button(text, root); if (!b || b.disabled) throw new Error('missing enabled button ' + text); b.click(); };
  // Panel buttons are disabled while the project is busy; press waits for them.
  const press = async text => { await wait(() => { const b = button(text); return b && !b.disabled; }, 'button never enabled: ' + text); click(text); };
  const aria = label => { const node = document.querySelector(`[aria-label="${label}"]`); if (!node) throw new Error('missing control ' + label); return node; };
  const choose = (element, value) => { element.value = value; element.dispatchEvent(new Event('change', { bubbles: true })); };
  const state = async () => (await call('app.bootstrap')).workspace;
  const idle = async () => { const s = await state(); return s && !s.busy && !s.readOnly ? s : null; };
  const canvas = () => document.querySelector('canvas[aria-label="三维画布"]');
  await wait(() => document.querySelector('h1'), 'renderer not mounted');

  // Candidate: independent preview, the source project stays untouched until Apply.
  let source;
  if (realModel) {
    const draft = aria('今天想做点儿什么？'); draft.value = prompt; draft.dispatchEvent(new Event('input', { bubbles: true })); aria('开始创作').click();
    source = await wait(async () => { const s = await state(); return s?.proposal?.kind === 'model' && s.proposal.state === 'ready' && s; }, 'assistant produced no printable model candidate', 300000);
  } else {
    aria('新建作品').click(); source = await wait(state, 'new project missing');
    await call('fdm.sample', { workspaceId: source.id, epoch: source.epoch, expectedRevision: source.revision });
    source = await wait(async () => { const s = await state(); return s?.proposal?.state === 'ready' && s; }, 'sample candidate missing');
  }
  const candidate = { id: source.proposal.id, title: source.proposal.title, parts: source.fdm.parts.map(part => ({ name: part.name, color: part.color })) };
  if (!source.readOnly || !document.querySelector('.preview-banner').textContent.includes('尚未应用')) throw new Error('candidate is not a read-only preview');
  // Apply stays disabled until the assistant's turn has ended.
  await wait(() => { const apply = button('应用到工程', document.querySelector('.preview-banner')); return apply && !apply.disabled; }, 'Apply did not become available', 180000);
  click('应用到工程', document.querySelector('.preview-banner'));
  let current = await wait(async () => { const s = await idle(); return s && s.id !== source.id && s.fdm && s; }, 'Apply did not open the printable project', 180000);
  await wait(() => document.querySelector('.inspector-tab.active')?.textContent === '打印', 'print panel did not open');
  if (current.fdm.parts.length < 2 || current.fdm.parts.some(part => !part.color)) throw new Error('parts or part colours missing after Apply');
  const height = Math.max(...current.fdm.parts.map(part => part.boundsMm.max[2]));

  // Preflight blocks slicing until every part has a loaded slot.
  if (!document.querySelector('[data-fdm-issue="slot_unassigned"]') || !document.querySelector('[data-fdm-slice]').disabled) throw new Error('unassigned parts did not block slicing');
  const blue = current.fdm.parts.find(part => /主体|箭体|机身/.test(part.name)) || current.fdm.parts[0], orange = current.fdm.parts.find(part => part !== blue);
  choose(document.querySelector(`[data-fdm-part="${blue.name}"]`), '0');
  await wait(async () => (await idle())?.fdm.parts.find(part => part.nodeId === blue.nodeId).slot === 0, 'slot 1 mapping not saved');
  choose(document.querySelector(`[data-fdm-part="${orange.name}"]`), '1');
  current = await wait(async () => { const s = await idle(); return s?.fdm.issues.length === 0 && s; }, 'slot 2 mapping not saved');
  for (const part of current.fdm.parts.filter(part => part.slot === null)) { choose(document.querySelector(`[data-fdm-part="${part.name}"]`), '1'); await wait(async () => (await idle())?.fdm.parts.find(p => p.nodeId === part.nodeId).slot === 1, 'extra part mapping'); }
  await press('居中'); current = await wait(async () => { const s = await idle(); return s?.fdm.issues.length === 0 && s.revision >= current.revision && s; }, 'placement failed');

  // Slice, then drag the layer slider over the job's own G-code.
  await wait(() => document.querySelector('[data-fdm-slice]:enabled'), 'slice button disabled'); document.querySelector('[data-fdm-slice]').click();
  current = await wait(async () => { const s = await idle(); return s?.fdm.job && !s.fdm.slicing && s; }, 'slice did not finish', 180000);
  const job = current.fdm.job;
  if (job.stats.tools.length !== 2 || job.stats.tools.some(tool => !(tool.modelExtrusionMm > 0))) throw new Error('both tools must extrude model material: ' + JSON.stringify(job.stats.tools));
  await wait(() => document.querySelector('[data-fdm-preflight="passed"]'), 'preflight did not pass');
  click('查看逐层预览'); await wait(() => canvas().dataset.fdmPreview === job.id && aria('打印层'), 'layer preview missing');
  const all = Number(canvas().dataset.fdmExtrusions), layer = aria('打印层');
  layer.value = Math.ceil(job.stats.layers / 4); layer.dispatchEvent(new Event('input', { bubbles: true }));
  const partial = Number(canvas().dataset.fdmExtrusions);
  if (!(partial > 0 && partial < all) || Number(canvas().dataset.fdmLayer) !== Number(layer.value)) throw new Error('layer slider did not change the preview');
  for (const label of ['显示挤出', '显示空移', '显示换料']) aria(label);
  aria('显示挤出').click(); if (Number(canvas().dataset.fdmExtrusions) !== 0) throw new Error('extrusion toggle ignored'); aria('显示挤出').click();
  click('返回模型视图'); await wait(() => !canvas().dataset.fdmPreview, 'preview did not close');

  // Gates: missing filament, off-bed placement and a stale job all block dispatch.
  const gates = {};
  choose(aria('槽 2 耗材'), '');
  await wait(async () => (await idle()) && document.querySelector('[data-fdm-issue="filament_missing"]') && document.querySelector('[data-fdm-issue="job_stale"]'), 'missing filament not reported');
  gates.filamentMissing = document.querySelector('[data-fdm-dispatch]').disabled && document.querySelector('[data-fdm-slice]').disabled;
  aria('撤销').click(); await wait(async () => (await idle())?.fdm.canDispatch, 'undo did not restore the filament');
  const centerX = [...document.querySelectorAll('label.field')].find(node => node.firstChild.textContent === '中心 X · mm').querySelector('input');
  centerX.value = current.fdm.printer.bedMm[0] - 2; await press('摆放到打印床');
  await wait(async () => (await idle()) && document.querySelector('[data-fdm-issue="out_of_bed"]'), 'off-bed placement not reported');
  gates.outOfBed = document.querySelector('[data-fdm-dispatch]').disabled && document.querySelector('[data-fdm-slice]').disabled;
  document.querySelector('[data-fdm-issue="out_of_bed"] button').click();
  await wait(async () => (await state()).selection.nodeId, 'issue did not locate its part');
  // Back on the bed but at another position: the old job stays stale.
  [...document.querySelectorAll('label.field')].find(node => node.firstChild.textContent === '中心 X · mm').querySelector('input').value = 150; await press('摆放到打印床');
  await wait(async () => { const s = await idle(); return s?.fdm.issues.length === 0 && s.fdm.job.stale; }, 'moved model should leave a stale job');
  gates.staleJob = document.querySelector('[data-fdm-dispatch]').disabled && Boolean(document.querySelector('[data-fdm-issue="job_stale"]'));
  const refused = await call('fdm.dispatch', { workspaceId: current.id, epoch: current.epoch, expectedRevision: (await state()).revision, jobId: job.id, deviceId: current.fdm.device.id }).then(() => false, error => error.code === 'conflict');
  if (!gates.filamentMissing || !gates.outOfBed || !gates.staleJob || !refused) throw new Error('dispatch gates failed: ' + JSON.stringify({ ...gates, refused }));
  document.querySelector('[data-fdm-slice]').click();
  current = await wait(async () => { const s = await idle(); return s?.fdm.canDispatch && s.fdm.job.id !== job.id && s; }, 're-slice did not finish', 180000);

  // Dispatch: the virtual printer answers with a receipt for the bytes it received.
  document.querySelector('[data-fdm-dispatch]').click();
  current = await wait(async () => { const s = await state(); return s?.fdm.receipt && s; }, 'no receipt from the virtual printer');
  const receipt = current.fdm.receipt, shown = await wait(() => document.querySelector('[data-device-job]'), 'receipt not shown');
  if (shown.dataset.deviceJob !== current.fdm.job.id || receipt.sha256 !== current.fdm.job.sha256 || receipt.receivedBytes !== current.fdm.job.size || receipt.state !== 'received')
    throw new Error('receipt does not match the previewed job');
  click('启动打印…'); await wait(() => document.querySelector('dialog'), 'start confirmation missing'); click('确认启动', document.querySelector('dialog footer'));
  await wait(() => document.querySelector('[data-fdm-progress="printing"]'), 'virtual print progress missing');
  const finished = await wait(async () => { const s = await state(); return s.fdm.receipt.state === 'finished' && document.querySelector('[data-fdm-progress="finished"]')?.value === 100 && s.fdm.receipt; }, 'virtual print did not finish', 60000);
  const stats = current.fdm.job.stats;
  return { realModel, candidate, heightMm: Math.round(height * 10) / 10, engine: current.fdm.engine, printer: current.fdm.printer.id, process: current.fdm.process,
    slots: current.fdm.slots, mapping: current.fdm.parts.map(part => ({ name: part.name, slot: part.slot + 1 })),
    job: { id: current.fdm.job.id, revision: current.fdm.job.revision, sha256: current.fdm.job.sha256, size: current.fdm.job.size, layers: stats.layers, toolChanges: stats.toolChanges,
      estimatedTime: stats.estimatedTime, filamentUsedG: stats.filamentUsedG, modelExtrusionMm: stats.tools.map(tool => Math.round(tool.modelExtrusionMm)) },
    preview: { extrusionsAll: all, extrusionsAtQuarter: partial }, gates,
    print: { state: finished.state, layers: finished.layers, simulatedProgress: true },
    receipt: { receiptId: receipt.receiptId, jobId: receipt.jobId, deviceId: receipt.deviceId, virtual: receipt.virtual, receivedBytes: receipt.receivedBytes, sha256: receipt.sha256 },
    renderBackend: canvas().dataset.renderBackend, physicalPrinterVerified: false };
}
