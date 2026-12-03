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
const image = resolve(args.find(arg => arg !== '--standard') || 'dist/Maker-0.1.0-mac-arm64.dmg');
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
    const response = new Promise(done => pending.set(id, done));
    websocket.send(JSON.stringify({ id, method, params }));
    const message = await response;
    if (message.error) throw new Error(message.error.message);
    return message.result;
  }
  const ui = async expression => {
    const result = await cdp('Runtime.evaluate', { expression, returnByValue: true });
    if (result.exceptionDetails) throw new Error(result.exceptionDetails.exception?.description || result.exceptionDetails.text);
    return result.result.value;
  };
  const find = selector => 'document.querySelector(' + JSON.stringify(selector) + ')';
  const button = label => '[...document.querySelectorAll("button")].find(b => b.textContent.trim() === ' + JSON.stringify(label) + ' && !b.disabled)';
  async function click(expression, description) {
    await wait(() => ui('Boolean(' + expression + ')'), 'Missing ' + description);
    await ui(expression + '.click()');
  }
  await cdp('Runtime.enable', {});
  await cdp('Log.enable', {});
  websocket.addEventListener('message', event => {
    const entry = JSON.parse(event.data);
    if (['Log.entryAdded', 'Runtime.exceptionThrown'].includes(entry.method)) console.error(JSON.stringify(entry));
  });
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
    await ui(`(() => { const slot = ${selector}; slot.value = "${index}"; slot.dispatchEvent(new Event("change", {bubbles:true})); })()`);
    await wait(() => ui(`${selector}?.value === "${index}" && !${selector}.disabled`), 'Slot selection unavailable');
  }
  await click(button('居中'), 'center model');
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
  const { stats } = parseGcode(gcode);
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
  const report = { image, installed: app, swVers: run('/usr/bin/sw_vers', []), arch: process.arch,
    sandbox: standard ? null : sandbox, chromiumSandboxDisabledForTest: !standard, networkProbe, externalReadsDenied: standard ? [] : external, CAVO_PRUSASLICER: 'unset', version, slicerCommand: slicerCommand.trim(),
    normalEntry: target.url, parts, job, gcode: { path: files[0], bytes: bytes.length,
      sha256: createHash('sha256').update(bytes).digest('hex'), stats }, preview, canvasBackend: await ui(canvas + '.dataset.renderBackend') };
  writeFileSync(join(root, 'result.json'), JSON.stringify(report, null, 2) + '\n');
  console.log(JSON.stringify(report, null, 2));
} finally {
  if (websocket) websocket.close();
  child.kill();
}
