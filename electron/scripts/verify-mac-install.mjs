import assert from 'node:assert/strict';
import { execFileSync, spawn } from 'node:child_process';
import { createHash } from 'node:crypto';
import { closeSync, existsSync, mkdirSync, mkdtempSync, openSync, readFileSync, realpathSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { join, resolve } from 'node:path';
import { setTimeout as delay } from 'node:timers/promises';
import { parseGcode } from '../services/fdm/gcode.mjs';

const args = process.argv.slice(2);
const standard = args.includes('--standard');
const checkPrintPanel = args.includes('--print-panel');
const checkSingleLayer = args.includes('--single-layer');
const checkDragging = args.includes('--dragging');
const image = resolve(args.find(arg => !arg.startsWith('--')) || 'dist/Maker-0.1.0-mac-arm64.dmg');
const root = mkdtempSync('/private/tmp/maker-install-');
const app = join(root, 'Applications/Maker.app');
const volume = join(root, 'volume');
const profile = join(root, 'profile');
const engine = join(app, 'Contents/Resources/slicers/PrusaSlicer.app/Contents/MacOS/PrusaSlicer');
const sandbox = '/usr/bin/sandbox-exec';
const policy = join(root, 'offline.sb');
const log = join(root, 'maker.log');
const run = (file, args, options) => execFileSync(file, args, { encoding: 'utf8', ...options }).trim();
const env = { HOME: homedir(), PATH: '/usr/bin:/bin:/usr/sbin:/sbin', TMPDIR: root, LANG: 'en_US.UTF-8' };
const external = [
  '/Applications/PrusaSlicer.app', join(homedir(), 'Applications/PrusaSlicer.app'),
  join(homedir(), 'Library/Application Support/CavoTools'), '/opt/homebrew', '/usr/local', realpathSync(new URL('../../..', import.meta.url)),
];

async function wait(probe, message, timeout = 30000) {
  const end = Date.now() + timeout;
  while (Date.now() < end) {
    const value = await probe();
    if (value) return value;
    await delay(40);
  }
  throw new Error(message);
}

console.log('Acceptance evidence: ' + root);
mkdirSync(join(root, 'Applications'));
mkdirSync(profile);
mkdirSync(volume);
run('/usr/bin/hdiutil', ['attach', '-readonly', '-nobrowse', '-mountpoint', volume, image]);
try {
  run('/usr/bin/ditto', [join(volume, 'Maker.app'), app]);
  assert.ok(existsSync(join(volume, 'Source/PrusaSlicer-450d70dd.tar.gz')));
} finally {
  run('/usr/bin/hdiutil', ['detach', volume]);
}

writeFileSync(policy, [
  '(version 1)', '(allow default)', '(deny network*)', '(allow network-bind)',
  '(allow network-inbound (local ip "localhost:*"))',
  '(allow network-outbound (remote ip "localhost:*"))',
  ...external.map(path => `(deny file-read* (subpath ${JSON.stringify(path)}))`),
].join('\n') + '\n');
const command = (file, args) => standard ? [file, args] : [sandbox, ['-f', policy, file, ...args]];
const acceptanceRun = (file, args) => run(...command(file, args), { cwd: root, env });
assert.ok(!Object.hasOwn(env, 'CAVO_PRUSASLICER'));
let networkProbe;
if (!standard) {
  const cached = join(external[2], 'prusaslicer-2.9.7/PrusaSlicer.app/Contents/MacOS/PrusaSlicer');
  assert.equal(acceptanceRun('/bin/sh', ['-c', 'if [ -r "$1" ]; then exit 1; fi; echo inaccessible', '--', cached]), 'inaccessible');
  assert.equal(acceptanceRun('/bin/sh', ['-c', 'if [ -r "$1" ]; then exit 1; fi; echo inaccessible', '--', join(external.at(-1), 'desktop-studio/electron/package.json')]), 'inaccessible');
  networkProbe = acceptanceRun('/usr/bin/ruby', ['-rsocket', '-e',
  'begin; Socket.tcp("1.1.1.1", 80, connect_timeout: 3).close; rescue SystemCallError => e; puts e.class; end']);
  assert.match(networkProbe, /^Errno::(EPERM|EACCES)$/);
}
const version = acceptanceRun(engine, ['--help']).split('\n')[0];
assert.equal(version.split(' ')[0], 'PrusaSlicer-2.9.7');

const fd = openSync(log, 'w');
const child = spawn(...command(join(app, 'Contents/MacOS/Maker'), [
  // Seatbelt already contains this process tree. Chromium cannot stack another macOS sandbox.
  ...(standard ? [] : ['--no-sandbox']), '--user-data-dir=' + profile, '--remote-debugging-port=0', '--remote-debugging-address=127.0.0.1',
]), { cwd: root, env, stdio: ['ignore', fd, fd] });
closeSync(fd);
let websocket;
try {
  const portFile = join(profile, 'DevToolsActivePort');
  const port = await wait(() => {
    if (child.exitCode !== null) throw new Error('Maker exited. See ' + log);
    return existsSync(portFile) && Number(readFileSync(portFile, 'utf8').split('\n')[0]);
  }, 'No debug port. See ' + log);
  const target = await wait(async () => {
    const list = await fetch('http://127.0.0.1:' + port + '/json/list').then(response => response.json()).catch(() => []);
    return list.find(item => item.type === 'page' && item.url === 'cavo://desktop/index.html');
  }, 'No production window. See ' + log);
  websocket = new WebSocket(target.webSocketDebuggerUrl);
  await new Promise((done, fail) => {
    websocket.addEventListener('open', done, { once: true });
    websocket.addEventListener('error', fail, { once: true });
  });
  const pending = new Map();
  let sequence = 0;
  websocket.addEventListener('message', event => {
    const message = JSON.parse(event.data);
    const complete = pending.get(message.id);
    if (complete) { pending.delete(message.id); complete(message); }
  });
  async function cdp(method, params) {
    const id = ++sequence;
    let timer;
    const response = new Promise((done, fail) => {
      timer = setTimeout(() => { pending.delete(id); fail(new Error('DevTools timeout: ' + method + ' ' + JSON.stringify(params).slice(0, 160))); }, 10000);
      pending.set(id, message => { clearTimeout(timer); done(message); });
    });
    websocket.send(JSON.stringify({ id, method, params }));
    const message = await response;
    if (message.error) throw new Error(message.error.message);
    return message.result;
  }
  const ui = async expression => {
    const result = await cdp('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
    if (result.exceptionDetails) throw new Error(result.exceptionDetails.exception?.description || result.exceptionDetails.text);
    return result.result.value;
  };
  const find = selector => 'document.querySelector(' + JSON.stringify(selector) + ')';
  const button = label => '[...document.querySelectorAll("button")].find(b => b.textContent.trim() === ' + JSON.stringify(label) + ' && !b.disabled)';
  async function click(expression, description) {
    await wait(() => ui('(() => { const control = ' + expression + '; if (!control || control.disabled) return false; control.click(); return true; })()'), 'Missing ' + description);
  }
  await cdp('Runtime.enable', {});
  await cdp('Log.enable', {});
  websocket.addEventListener('message', event => {
    const entry = JSON.parse(event.data);
    if (['Log.entryAdded', 'Runtime.exceptionThrown'].includes(entry.method)) console.error(JSON.stringify(entry));
  });
  await cdp('Page.bringToFront', {});
  const mouse = (type, { x, y }, buttons = 0) => cdp('Input.dispatchMouseEvent', {
    type, x, y, buttons, button: type === 'mouseMoved' ? 'none' : 'left', clickCount: 1,
  });
  const mouseClick = async point => { await mouse('mousePressed', point, 1); await mouse('mouseReleased', point); };
  const key = async value => {
    await cdp('Input.dispatchKeyEvent', { type: 'keyDown', key: value });
    await cdp('Input.dispatchKeyEvent', { type: 'keyUp', key: value });
  };
  const snapshot = () => ui('import("cavo://desktop/bridge.mjs").then(m => m.nativeRequest("app.bootstrap")).then(s => s.workspace)');
  const orbit = () => ui('dragProbe.viewport.orbit');
  const pointOnCanvas = wantHit => ui(`(() => {
    const view = dragProbe.viewport, r = view.canvas.getBoundingClientRect();
    for (const dy of [.5, .45, .55, .4, .6, .7, .8]) for (const dx of [.5, .45, .55, .4, .6, .3, .7, .8, .2]) {
      const x = Math.round(r.left + r.width * dx), y = Math.round(r.top + r.height * dy);
      if (document.elementFromPoint(x, y) !== view.canvas) continue;
      const hit = view.hit({clientX: x, clientY: y});
      if (Boolean(hit) === ${wantHit}) return { x, y, node: hit?.object.userData.nodeId };
    }
  })()`);
  async function dragMouse(start, dx, dy, beforeRelease = async () => {}) {
    await mouse('mousePressed', start, 1);
    for (const step of [.25, .5, .75, 1]) await mouse('mouseMoved', { x: start.x + dx * step, y: start.y + dy * step }, 1);
    await beforeRelease();
    await mouse('mouseReleased', { x: start.x + dx, y: start.y + dy });
  }
  const controls = {};
  async function testCamera() {
    const original = await orbit(), revision = (await snapshot()).revision;
    await click(find('[data-canvas-tool=pan]'), 'hand tool');
    const empty = await pointOnCanvas(false);
    assert.ok(empty, 'No empty canvas location');
    await dragMouse(empty, 45, 0);
    const horizontal = await orbit();
    assert.notDeepEqual(horizontal.center, original.center);
    await click(find('[data-canvas-tool=select]'), 'arrow tool');
    await key('h');
    assert.equal(await ui(find('[data-canvas-tool=pan]') + '.getAttribute("aria-pressed")'), 'true');
    await dragMouse(empty, 0, 45);
    const vertical = await orbit();
    assert.notDeepEqual(vertical.center, horizontal.center);
    const angle = ({ yaw, pitch, distance }) => [yaw, pitch, distance];
    const delta = (after, before) => after.center.map((value, axis) => value - before.center[axis]);
    const dx = delta(horizontal, original), dy = delta(vertical, horizontal);
    assert.ok(Math.abs(dx.reduce((sum, value, axis) => sum + value * dy[axis], 0)) < 1e-6);
    assert.deepEqual(angle(vertical), angle(original));
    assert.equal((await snapshot()).revision, revision);
    await key('v');
    assert.equal(await ui(find('[data-canvas-tool=select]') + '.getAttribute("aria-pressed")'), 'true');
    const hit = await wait(() => pointOnCanvas(true), 'No selectable 3D mesh');
    await mouseClick(hit);
    await wait(async () => (await snapshot()).selection.nodeId === hit.node, 'Model click did not select');
    await dragMouse(await pointOnCanvas(false), 42, 24);
    const rotated = await orbit();
    assert.notDeepEqual(angle(rotated), angle(vertical));
    assert.deepEqual(rotated.center, vertical.center);
    assert.equal((await snapshot()).revision, revision);
    return { revision, dx, dy, angle: angle(original), rotated: angle(rotated), selected: hit.node };
  }
  if (checkDragging) {
    // Inspect camera and count placement requests without substituting for the rendered UI or SDK.
    await ui(`import("cavo://desktop/viewport3d.mjs").then(({ Viewport3d }) => {
      globalThis.dragProbe = { places: 0 };
      const original = Viewport3d.prototype.beforeRender;
      Viewport3d.prototype.beforeRender = function () {
        if (dragProbe.viewport !== this) {
          dragProbe.viewport = this;
          const request = this.request;
          this.request = (...args) => { if (args[0] === 'fdm.place') dragProbe.places++; return request(...args); };
        }
        return original.call(this);
      };
    })`);
    await click('[...document.querySelectorAll(".template-card")].find(b => b.textContent.includes("活动盖收纳盒"))', 'normal 3D example');
    await wait(() => ui('Boolean(globalThis.dragProbe?.viewport?.instances.size)'), 'Normal 3D meshes not loaded');
    console.log('Testing ordinary 3D camera');
    controls.ordinary = await testCamera();
    console.log('Ordinary 3D camera passed');
    await click(find('[aria-label="首页"]'), 'return home');
  }
  try { await click(find('[data-fdm-open-sample]'), 'home sample entry'); }
  catch (error) {
    console.error(await ui('document.body.innerText'));
    console.error(await ui('navigator.userAgent'));
    throw error;
  }
  await click(button('应用到工程'), 'apply sample');
  const parts = await wait(async () => {
    const values = await ui('[...document.querySelectorAll("[data-fdm-part]")].map(e => e.dataset.fdmPart)');
    return values.length === 2 && values;
  }, 'Sample is missing its two parts');
  const body = parts.find(part => /主体|箭体|机身/.test(part)) || parts[0];
  for (const [index, name] of [body, parts.find(part => part !== body)].entries()) {
    const selector = find('[data-fdm-part=' + JSON.stringify(name) + ']');
    await wait(() => ui(`(() => {
      const slot = ${selector};
      if (!slot || slot.disabled) return false;
      slot.value = "${index}"; slot.dispatchEvent(new Event("change", {bubbles:true}));
      return true;
    })()`), 'Slot selection unavailable');
    await wait(async () => {
      const current = await snapshot();
      return !current?.busy && !current?.readOnly && current?.fdm?.parts.find(part => part.name === name)?.slot === index;
    }, 'Slot assignment did not commit');
  }
  const beforeCenter = (await snapshot()).revision;
  await click(button('居中'), 'center model');
  await wait(async () => {
    const current = await snapshot();
    return !current?.busy && current?.revision > beforeCenter;
  }, 'Center placement did not commit');
  await click(find('[data-fdm-slice]:enabled'), 'slice');
  const slicerCommand = await wait(() => run('/bin/ps', ['-ww', '-axo', 'pid=,command=']).split('\n')
    .find(line => line.includes(engine + ' --datadir ') && line.includes('--export-gcode')), 'Did not observe a live bundled slicer');
  const job = await wait(() => ui(find('[data-fdm-preflight="passed"]') + ' && ' + find('[data-fdm-job]') + '.dataset.fdmJob'), 'Slice did not finish', 180000);
  const output = join(profile, 'fdm/jobs', job, 'job.gcode');
  const files = existsSync(output) ? [output] : run('/usr/bin/find', [profile, '-name', 'job.gcode']).split('\n').filter(Boolean);
  assert.equal(files.length, 1);
  const bytes = readFileSync(files[0]);
  const gcode = bytes.toString('utf8');
  assert.match(gcode, /generated by PrusaSlicer 2\.9\.7/);
  const { stats, preview: toolpaths } = parseGcode(gcode);
  assert.equal(stats.tools.length, 2);
  assert.ok(stats.tools.every(tool => tool.modelExtrusionMm > 0));
  assert.ok(stats.layers > 3);
  await click(button('查看逐层预览'), 'open layer preview');
  const canvas = find('canvas[aria-label="三维画布"]');
  const slider = find('[aria-label="打印层"]');
  await wait(() => ui(`${canvas}?.dataset.fdmPreview === "${job}" && Boolean(${slider})`), 'Missing G-code preview');
  const preview = [];
  for (const layer of [1, Math.floor(stats.layers / 2), stats.layers]) {
    await ui(`(() => { const slider = ${slider}; slider.value = "${layer}"; slider.dispatchEvent(new Event("input", {bubbles:true})); })()`);
    await wait(() => ui(`Number(${canvas}.dataset.fdmLayer) === ${layer}`), 'Layer did not update');
    const extrusions = await ui('Number(' + canvas + '.dataset.fdmExtrusions)');
    assert.ok(extrusions > (preview.at(-1)?.extrusions || 0));
    preview.push({ layer, extrusions });
    await delay(200);
    const capture = await cdp('Page.captureScreenshot', { format: 'png' });
    writeFileSync(join(root, 'layer-' + layer + '.png'), Buffer.from(capture.data, 'base64'));
  }
  const singleLayers = [];
  if (checkSingleLayer) {
    const mode = find('[aria-label="刀路显示模式"]');
    const middle = Math.floor(stats.layers / 2);
    const setLayer = layer => ui(`(() => {
      const input = ${slider}; input.value = "${layer}";
      input.dispatchEvent(new Event('input', { bubbles: true }));
    })()`);
    const setMode = value => ui(`(() => {
      const select = ${mode}; select.value = "${value}";
      select.dispatchEvent(new Event('change', { bubbles: true }));
    })()`);
    const arrowRight = async () => {
      await ui(slider + '.focus()');
      for (const type of ['keyDown', 'keyUp']) await cdp('Input.dispatchKeyEvent', {
        type, key: 'ArrowRight', code: 'ArrowRight', windowsVirtualKeyCode: 39,
      });
    };
    const count = (layer, single) => toolpaths.groups.filter(group => group.kind === 'extrude')
      .reduce((total, group) => total + group.layerEnds[layer - 1] - (single ? group.layerEnds[layer - 2] ?? 0 : 0), 0);
    const verifyLayer = async (layer, single, visible = true) => {
      const actual = await ui(`[Number(${canvas}.dataset.fdmLayer), Number(${canvas}.dataset.fdmExtrusions)]`);
      assert.deepEqual(actual, [layer, visible ? count(layer, single) : 0]);
      return actual[1];
    };
    assert.equal(await ui(mode + '.value'), 'cumulative');
    await setLayer(middle);
    await setMode('single');
    assert.equal(await ui(mode + '.value'), 'single');
    singleLayers.push({ layer: middle, extrusions: await verifyLayer(middle, true) });
    await arrowRight();
    singleLayers.push({ layer: middle + 1, extrusions: await verifyLayer(middle + 1, true) });
    await setLayer(1);
    singleLayers.push({ layer: 1, extrusions: await verifyLayer(1, true) });
    await setLayer(stats.layers);
    singleLayers.push({ layer: stats.layers, extrusions: await verifyLayer(stats.layers, true) });
    await click(find('[aria-label="刀路图例"]'), 'open toolpath controls');
    for (const label of ['挤出', '换料塔', '换料', '空移', '起止动作']) {
      const toggle = find('[aria-label="显示' + label + '"]');
      const before = await ui(toggle + '.checked');
      await click(toggle, 'toggle ' + label);
      assert.equal(await ui(toggle + '.checked'), !before);
      if (label === '挤出') await verifyLayer(stats.layers, true, false);
      await click(toggle, 'restore ' + label);
      assert.equal(await ui(toggle + '.checked'), before);
    }
    await click(find('dialog[open] [aria-label="关闭"]'), 'close toolpath controls');
    await verifyLayer(stats.layers, true);
    await setMode('cumulative');
    assert.equal(await ui(mode + '.value'), 'cumulative');
    await verifyLayer(stats.layers, false);
  }
  if (checkDragging) {
    assert.equal(await ui(find('.fdm-move-handle') + '.hidden'), true);
    await click(button('返回模型视图'), 'close layer preview');
    console.log('Testing print camera and placement');
    controls.printCamera = await testCamera();
    const handle = find('.fdm-move-handle');
    const handleCenter = () => ui(`(() => {
      const h = ${handle}; if (h.hidden) return;
      const r = h.getBoundingClientRect();
      const x = Math.round(r.x + r.width / 2), y = Math.round(r.y + r.height / 2);
      if (h.contains(document.elementFromPoint(x, y))) return { x, y };
    })()`);
    const start = await wait(handleCenter, 'No visible placement handle on selected print model');
    const initial = await snapshot(), camera = await orbit();
    const fittingBounds = current => current.fdm.parts.map(part => part.boundsMm);
    // Canceled drag leaves both model and job untouched.
    await dragMouse(start, 28, 14, async () => {
      await key('Escape');
      assert.equal(await ui('dragProbe.places'), 0);
    });
    assert.equal((await snapshot()).revision, initial.revision);
    assert.equal((await snapshot()).fdm.job.stale, false);
    await dragMouse(await wait(handleCenter, 'Handle missing after cancel'), 30, 15, async () => {
      assert.equal(await ui('dragProbe.places'), 0);
      assert.ok(await ui('dragProbe.viewport.placement.moved'));
      assert.equal((await snapshot()).revision, initial.revision);
    });
    const moved = await wait(async () => {
      const current = await snapshot();
      return !current.busy && current.fdm.job.stale && current;
    }, 'Placement did not invalidate the old job');
    assert.equal(await ui('dragProbe.places'), 1);
    assert.equal(moved.revision, initial.revision + 1);
    assert.deepEqual(await orbit(), camera);
    const before = fittingBounds(initial), after = fittingBounds(moved);
    const delta = [0, 1].map(axis => after[0].min[axis] - before[0].min[axis]);
    assert.ok(delta.every(value => Math.abs(value) > .1));
    for (const [index, bounds] of after.entries()) for (const edge of ['min', 'max']) {
      delta.forEach((value, axis) => assert.ok(Math.abs(bounds[edge][axis] - before[index][edge][axis] - value) < .001));
    }
    assert.ok(Math.abs(Math.min(...after.map(bounds => bounds.min[2]))) < .001);
    assert.equal(moved.fdm.issues.length, 0);
    assert.ok(await ui('Boolean(' + find('[data-fdm-issue="job_stale"]') + ') && ' + find('[data-fdm-dispatch]') + '.disabled'));
    assert.ok(await ui('Boolean(' + find('[data-fdm-place]:enabled') + ')'));
    controls.placement = { revisions: [initial.revision, moved.revision], delta, bottom: Math.min(...after.map(bounds => bounds.min[2])),
      jobStale: moved.fdm.job.stale, calls: await ui('dragProbe.places'), cameraPreserved: true, cancelledDragDidNotCommit: true };
    const capture = await cdp('Page.captureScreenshot', { format: 'png' });
    writeFileSync(join(root, 'placement.png'), Buffer.from(capture.data, 'base64'));
  }
  let printPanel;
  if (checkPrintPanel) {
    const assertStatus = async (selector, label, complete) => {
      const status = await wait(() => ui(find(selector) + '?.textContent'), 'Missing status ' + label);
      assert.equal(status, label);
      assert.equal(await ui('Boolean(' + find(selector) + '.querySelector(".icon-check"))'), complete);
    };
    async function detail(label, required) {
      await click(find('[aria-label=' + JSON.stringify(label) + ']'), label);
      const dialog = find('dialog[open]');
      assert.ok((await ui(dialog + '.textContent')).includes(required), label + ' is missing its detail');
      await click(find('dialog[open] [aria-label="关闭"]'), 'close ' + label);
    }
    const hash = createHash('sha256').update(bytes).digest('hex');
    await assertStatus('[data-fdm-preflight="passed"]', '切片完成', true);
    assert.equal(await ui('document.querySelector(".inspector").textContent.includes("SHA-256")'), false);
    await detail('切片作业明细', hash);
    await detail('刀路图例', '换料塔');
    await detail('摆放说明', '模型底面贴床');
    await click(button('返回模型视图'), 'close layer preview');
    await click(find('[data-fdm-dispatch]:enabled'), 'dispatch');
    await assertStatus('[data-fdm-receipt="received"]', '已接收 · 待启动', false);
    const received = (await snapshot()).fdm.receipt;
    assert.equal(received.jobId, job);
    assert.equal(received.sha256, hash);
    assert.equal(received.receivedBytes, bytes.length);
    await detail('虚拟打印说明与回执', received.receiptId);
    await click(button('启动打印…'), 'start virtual print');
    await click(button('确认启动'), 'confirm virtual print');
    await assertStatus('[data-fdm-receipt="printing"]', '打印中', false);
    await wait(() => ui('(' + find('[data-fdm-progress="printing"]') + '?.value || 0) > 0'), 'No intermediate progress');
    await assertStatus('[data-fdm-receipt="finished"]', '虚拟打印完成', true);
    assert.equal(await ui(find('[data-fdm-progress="finished"]') + '.value'), 100);
    const finished = (await snapshot()).fdm.receipt;
    await detail('虚拟打印说明与回执', finished.finishedAt);
    printPanel = { states: ['切片完成', '已接收 · 待启动', '打印中', '虚拟打印完成'], receipt: finished };
    await ui(find('[data-fdm-receipt="finished"]') + '.scrollIntoView({block:"center"})');
    const capture = await cdp('Page.captureScreenshot', { format: 'png' });
    writeFileSync(join(root, 'print-finished.png'), Buffer.from(capture.data, 'base64'));
  }
  const report = { image, installed: app, swVers: run('/usr/bin/sw_vers', []), arch: process.arch,
    sandbox: standard ? null : sandbox, chromiumSandboxDisabledForTest: !standard, networkProbe, externalReadsDenied: standard ? [] : external, CAVO_PRUSASLICER: 'unset', version, slicerCommand: slicerCommand.trim(),
    ...(checkDragging ? { controls } : {}), printPanel, normalEntry: target.url, parts, job, gcode: { path: files[0], bytes: bytes.length,
      sha256: createHash('sha256').update(bytes).digest('hex'), stats }, preview, singleLayers, canvasBackend: await ui(canvas + '.dataset.renderBackend') };
  writeFileSync(join(root, 'result.json'), JSON.stringify(report, null, 2) + '\n');
  console.log(JSON.stringify(report, null, 2));
} finally {
  if (websocket) websocket.close();
  child.kill();
}
