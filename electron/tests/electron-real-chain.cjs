'use strict';
// Real chain: production renderer, real model gateway, real Cloud/OSS/MQTT and the
// separately started formal C simulated runtime. No fetch/transport substitutes.
const prompts = {
  generate: '从零生成活动盖榫卯收纳盒独立方案：fingerJointBox，宽300、深200、高120毫米，板厚3毫米，榫宽15毫米，配合间隙0.2毫米；removable活动盖，盖间隙0.2毫米，无孔。单张板1000×700毫米，间距10毫米。virtualLaserCut：材料demo-plywood-3mm，功率60%，速度900毫米/分钟，重复1次，气辅开启。供我预览并应用到画布，保持来源不变。',
  regenerate: '再生成一次同样规格的活动盖榫卯收纳盒独立方案，供我预览并应用到画布。',
  width: '把当前同一个盒子的宽度从300改为320毫米，保留其他设计参数和虚拟激光切割工艺，直接修改当前工程并保存，不生成新方案。',
  text: '在选中的板面添加文字 MAKE ROOM，字高10毫米。',
  edit: '把选中的同一个文字从MAKE ROOM改成MY MAKER BOX，保留原对象，不新增文字。'
};
module.exports = async function realChain(window, request, prepared) {
  const timeouts = { model: Number(process.env.CAVO_REAL_MODEL_TIMEOUT_MS) || 300000 };
  const flow = await window.webContents.executeJavaScript(`(${rendererFlow})(${JSON.stringify(prompts)}, ${JSON.stringify(timeouts)})`);
  const deviceUrl = process.env.CAVO_DEMO_DEVICE_URL || 'http://127.0.0.1:8793';
  const state = await (await fetch(new URL('/api/state', deviceUrl))).json();
  const device = { runtimeId: state.runtime?.runtime_id, runtimeSeq: state.runtime?.seq, jobPhase: state.runtime?.state?.job?.phase, jobId: state.runtime?.state?.job?.job_id, progress: state.runtime?.state?.job?.progress?.percent, deviceId: state.device_id, claimState: state.claim_state };
  if (device.runtimeId !== flow.runtimeId || device.runtimeId !== prepared.runtimeId) throw new Error('设备 runtime 与应用显示不一致');
  const status = (await request('connections.status')).value.device;
  if (status.preparation?.jobId !== flow.jobId || status.preparation.stage !== 'finished' || status.runtimeId !== device.runtimeId) throw new Error('应用权威作业与产品面板不一致');
  const facts = { ...flow, device, sha256Verified: /^[a-f0-9]{64}$/.test(flow.jobSha256), at: new Date().toISOString() };
  return { ...facts, realCloudMqttVerified: true, physicalDeviceVerified: false };
};
async function rendererFlow(prompts, timeouts) {
  const { nativeRequest: call } = await import('cavo://desktop/bridge.mjs');
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  const check = (value, message) => { if (!value) throw new Error(message + ' · ' + document.querySelector('#notifications').textContent); return value; };
  const wait = async (predicate, message, timeout = 20000) => {
    const until = Date.now() + timeout;
    while (Date.now() < until) { const value = await predicate(); if (value) return value; await sleep(50); }
    throw new Error(message + ' · ' + document.body.textContent.slice(-3000));
  };
  const click = (text, root = document) => { const b = check([...root.querySelectorAll('button')].find(b => b.textContent.trim() === text), `missing button ${text}`); check(!b.disabled, `disabled button ${text}`); b.click(); };
  const aria = label => check(document.querySelector(`[aria-label="${label}"]`), `missing control ${label}`);
  const field = (label, root = document) => check([...root.querySelectorAll('label.field')].find(n => n.firstChild.textContent === label)?.querySelector('input,textarea,select'), `missing field ${label}`);
  const input = (element, value) => { element.value = value; element.dispatchEvent(new Event('input', { bubbles: true })); };
  const state = async () => (await call('app.bootstrap')).workspace;
  const idle = async () => { const s = await state(); return s && !s.busy && !document.querySelector('.chat-pending:not([hidden])') && s; };
  const send = text => { input(aria('AI 对话输入'), text); aria('发送').click(); };
  const params = s => s.scene.space3d.definitions.map(d => d.extensions?.generator?.params).find(Boolean);
  const log = [];
  const step = name => { log.push({ name, at: Date.now() }); };
  await wait(() => document.querySelector('h1'), 'home did not mount');

  // 1. Candidate from the real model, reject, regenerate, Apply.
  const homeInput = aria('今天想做点儿什么？');
  input(homeInput, prompts.generate); aria('开始创作').click();
  check(!document.querySelector('.home-prompt') && document.querySelector('.workspace'), 'home submit did not enter canvas');
  const first = await wait(async () => { const s = await state(); return s?.proposal?.state === 'ready' && !s.busy && s; }, 'real model produced no candidate', timeouts.model);
  const roles = first.scene.space3d.nodes.map(n => n.extensions?.furnitureRole || n.name || n.id);
  check(first.readOnly && first.scene.space3d.nodes.filter(n => n.extensions?.furnitureRole).length === 6, `candidate parts ${JSON.stringify(roles)}`);
  const candidateParams = params(first);
  check(candidateParams?.widthMm === 300 && candidateParams.depthMm === 200 && candidateParams.heightMm === 120, 'candidate dimensions');
  step('candidate');
  const sourceId = first.id, sourceRevision = first.revision;
  click('拒绝', document.querySelector('.preview-banner'));
  await wait(async () => { const s = await state(); return !s.proposalId && !s.readOnly; }, 'reject did not settle');
  const source = await state();
  check(source.id === sourceId && source.revision === sourceRevision && !source.scene.space3d?.nodes.length, 'candidate changed the source project');
  step('rejected');
  send(prompts.regenerate);
  await wait(() => !document.querySelector('.preview-banner').hidden && ![...document.querySelectorAll('.preview-banner button')].find(b => b.textContent === '应用到画布')?.disabled, 'regenerated candidate missing', timeouts.model);
  click('应用到画布', document.querySelector('.preview-banner'));
  const applied = await wait(async () => { const s = await state(); return s.id !== sourceId && !s.readOnly && s; }, 'Apply did not open an independent project');
  check(document.querySelectorAll('.chat-host .chat-message.user').length === 2, 'Chat lost during Apply');
  step('applied');

  // 2. Same project, same Chat: width 300 -> 320.
  send(prompts.width);
  let current = await wait(async () => { const s = await state(); return !s.readOnly && s.revision > applied.revision && params(s)?.widthMm === 320 && s; }, 'width edit did not reach SDK', timeouts.model);
  check(current.id === applied.id && current.scene.space3d.nodes.filter(n => n.extensions?.furnitureRole).length === 6, 'width edit replaced project');
  await wait(idle, 'width run did not finish', timeouts.model);
  step('width320');

  // 3. Original front board surface, add then change the same text.
  const frontOf = s => s.scene.space3d.nodes.find(n => n.extensions?.furnitureRole === 'front');
  const front = frontOf(current), frontId = front.id;
  const enterSurface = async () => {
    const parts = aria('选中板件'); parts.value = frontId; parts.dispatchEvent(new Event('change', { bubbles: true }));
    await wait(() => [...document.querySelectorAll('button')].find(b => b.textContent === '编辑板面'), 'front selection failed');
    click('编辑板面'); await wait(async () => (await state()).view.mode === 'surface', 'surface did not open');
  };
  click('编辑'); await enterSurface();
  send(prompts.text);
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.scene.objects.some(o => o.content === 'MAKE ROOM') && s; }, 'text was not added to the front board', timeouts.model);
  await wait(idle, 'text run did not finish', timeouts.model);
  const text = current.scene.objects.find(o => o.content === 'MAKE ROOM');
  const binding = current.scene.space3d.surfaceBindings.find(b => b.nodeId === frontId);
  check(binding?.objectIds.includes(text.id) && text.outlineD?.length > 0, 'text not bound to the front board');
  step('text');
  send(prompts.edit);
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.scene.objects.find(o => o.id === text.id)?.content === 'MY MAKER BOX' && s; }, 'same object edit failed', timeouts.model);
  await wait(idle, 'edit run did not finish', timeouts.model);
  check(current.scene.objects.filter(o => o.content).length === 1, 'text duplicated');
  step('myMakerBox');
  const w = Number(field('W · mm').value) * 1.1, h = Number(field('H · mm').value) * 1.1;
  input(field('X · mm'), 18); input(field('Y · mm'), 20); input(field('W · mm'), w); input(field('H · mm'), h);
  const before = current.revision; click('应用位置与尺寸');
  current = await wait(async () => { const s = await state(); return !s.readOnly && s.revision > before && s; }, 'manual layout did not reach SDK');
  const placed = current.scene.objects.find(o => o.id === text.id);
  check(placed.content === 'MY MAKER BOX' && placed.transform[4] === 18 && placed.transform[5] === 20, 'manual layout lost');
  step('manualLayout');

  // 4. 3D, explode, assemble, whole-box layout (display only).
  const pinned = JSON.stringify((await state()).scene);
  click('整体'); await wait(() => !aria('三维画布').hidden, '3D canvas missing');
  check(['webgpu', 'webgl2'].includes(aria('三维画布').dataset.renderBackend) && aria('三维画布').dataset.renderState === 'ready', 'three backend not ready');
  click('爆炸'); await wait(() => document.querySelector('[aria-label="爆炸程度"]'), 'explode missing');
  const explosion = aria('爆炸程度'); input(explosion, '1'); explosion.dispatchEvent(new Event('change', { bubbles: true }));
  await wait(async () => (await state()).view.explosion === 1, 'explosion not confirmed');
  click('装配'); await wait(() => document.querySelector('[aria-label="装配步骤"]'), 'assembly missing');
  const steps = (await state()).view.assemblySteps;
  for (let i = 0; i < steps.length; i++) { if (i) aria('下一步装配').click(); await wait(async () => (await state()).view.assemblyStep === i, `assembly ${i}`); }
  click('排版'); await wait(() => !aria('二维画布').hidden, 'layout view missing');
  const afterViews = await state();
  check(JSON.stringify(afterViews.scene) === pinned && afterViews.revision === current.revision, 'view playback changed the project');
  step('views');

  // 5. Back to the original front board; current-revision surface CAM.
  click('编辑'); await enterSurface();
  click('加工'); click('生成加工预览');
  current = await wait(async () => { const s = await state(); return s.cam?.target === 'surface' && s.cam.state === 'ready' && !s.readOnly && s; }, 'surface CAM failed', 60000).catch(async error => {
    const s = await state(); throw new Error(`surface CAM failed cam=${JSON.stringify({ target: s.cam?.target, state: s.cam?.state, message: s.cam?.message, error: s.cam?.error })} notices=${document.querySelector('#notifications').textContent.slice(0, 600)} selection=${JSON.stringify(s.selection)} mode=${s.view.mode}`);
  });
  const cam = current.cam;
  check(cam.plan.operations.length > 0 && cam.plan.operations.every(op => cam.plan.surfaceBinding.objectIds.includes(op.sourceObjectId)) && cam.jobAvailable
    && cam.job.coordinateSpace === 'surface-local' && cam.job.unit === 'mm' && cam.job.sizeBytes > 0 && cam.job.surfaceBindingId === binding.id && !cam.plan.panelLayoutId, 'board JobArtifact missing or substituted');
  step('cam');

  // 6/7. Prepare, explicit Start, real progress to authoritative finished.
  const before6 = (await call('connections.status')).device;
  check(before6.connection === 'connected' && before6.runtimeId, 'device is not connected');
  click('准备加工'); click('确认准备');
  await wait(() => document.querySelector('[data-device-start]'), 'preparation did not reach start confirmation', 180000).catch(async error => {
    const d = (await call('connections.status')).device; throw new Error(`preparation stuck stage=${d.preparation?.stage} message=${d.preparation?.message} connection=${d.connection} job=${JSON.stringify(d.job)?.slice(0, 300)} panel=${document.querySelector('.device-panel')?.textContent.slice(0, 400)}`);
  });
  const prepared = (await call('connections.status')).device;
  const p = prepared.preparation;
  check(p.scope.target === 'surface' && p.scope.surfaceBindingId === cam.job.surfaceBindingId && p.artifactHash === cam.job.sha256 && p.sizeBytes === cam.job.sizeBytes && !p.startSent, 'prepared identity differs or started early');
  check(document.querySelector('[data-device-runtime]')?.dataset.deviceRuntime === prepared.runtimeId && document.querySelector('[data-device-job]')?.dataset.deviceJob === p.jobId, 'runtime/job not shown');
  const shown = document.querySelector('[aria-label="权威设备作业进度"]')?.value ?? null, reported = prepared.job?.progress?.percent ?? null;
  check(shown === reported && prepared.job?.phase !== 'running', `pre-start progress ${shown} differs from device report ${reported}`);
  const preStart = { phase: prepared.job?.phase, deviceProgress: reported };
  step('prepared');
  click('确认启动…'); await wait(() => document.querySelector('dialog h2')?.textContent === '启动加工', 'start confirmation missing');
  check(document.querySelector('dialog').textContent.includes('板面雕刻') && !(await call('connections.status')).device.preparation.startSent, 'confirmation lost board scope');
  const phases = [], seen = new Set();
  click('确认启动', document.querySelector('dialog footer'));
  const end = Date.now() + 240000; let finished = false;
  while (Date.now() < end && !finished) {
    const progress = document.querySelector('[aria-label="权威设备作业进度"]')?.value, d = (await call('connections.status')).device;
    const key = `${d.preparation.stage}:${d.job?.phase}:${progress}`; if (!seen.has(key)) { seen.add(key); phases.push({ stage: d.preparation.stage, phase: d.job?.phase, domProgress: progress ?? null, jobProgress: d.job?.progress?.percent ?? null }); }
    finished = d.preparation.stage === 'finished'; if (['failed', 'cancelled', 'unknown'].includes(d.preparation.stage)) throw new Error('job ended with ' + d.preparation.stage + ' ' + d.preparation.message);
    if (!finished) await sleep(100);
  }
  check(finished, 'authoritative finished not received');
  const nonzero = phases.some(x => typeof x.domProgress === 'number' && x.phase === 'running' && x.domProgress > 0 && x.domProgress < 100);
  await wait(() => document.querySelector('[aria-label="权威设备作业进度"]')?.value === 100 && document.querySelector('.device-panel')?.textContent.includes('已完成')
    && document.querySelector('[data-device-job]')?.dataset.deviceJob === p.jobId && document.querySelector('[data-device-runtime]')?.dataset.deviceRuntime === prepared.runtimeId, 'finished UI lost identity or 100%');
  check(!(await state()).readOnly, 'finished job left the project locked');
  step('finished');
  const routed = [...new Set([...document.querySelectorAll('.chat-host')].map(n => n.textContent).join(' ').match(/Auto → [^\s]+?(?=mako__|复制|$)/g) || [])];
  return { routedModels: routed, projectId: current.id, revision: current.revision, widthMm: params(current)?.widthMm, jobSha256: cam.job.sha256, jobSizeBytes: cam.job.sizeBytes,
    runtimeId: prepared.runtimeId, jobId: p.jobId, preStart, phaseSamples: phases.length, runningMaxProgress: Math.max(...phases.filter(x => x.phase === 'running').map(x => x.domProgress ?? 0)), phases: phases.filter((x, i) => i < 3 || i >= phases.length - 3 || i % 20 === 0), nonzeroProgressObserved: nonzero, finalDomProgress: 100, projectUnlocked: true,
    chatUserMessages: document.querySelectorAll('.chat-host .chat-message.user').length, timeline: log.map((x, i) => ({ name: x.name, seconds: Math.round((x.at - (log[0]?.at || x.at)) / 1000) })) };
}
