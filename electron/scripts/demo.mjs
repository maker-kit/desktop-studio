#!/usr/bin/env node
// Service JWT lives ~1h with no refresh, so up/verify always log in again with the stored demo account.
// Repeatable Electron demo: own simulated C runtime + prepared demo profile + visible app.
//   node scripts/demo.mjs [up] | runtime | prepare [--relogin] | verify | stop | reset | status
import { spawn, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { createRequire } from 'node:module';
import { closeSync, mkdirSync, openSync, readFileSync, realpathSync, rmSync, writeFileSync, chmodSync } from 'node:fs';
import { homedir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
const require = createRequire(import.meta.url), root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const profile = resolve(process.env.CAVO_ELECTRON_PROFILE_DIR || join(homedir(), 'Library/Application Support/CavoElectronDemo'));
const device = join(profile, 'virtual-device'), pidFile = join(device, 'runtime.pid');
const runtimePath = process.env.CAVO_DEMO_RUNTIME || '/private/tmp/cavo-iot-qt-candidate-f294a25.AKgKZn/aarch64-apple-darwin/debug/examples/iot-panel';
const runtimeSha = process.env.CAVO_DEMO_RUNTIME_SHA256 || '679d86f1343f951826001a76828a0164781467175476809bb6f8330c9da2ad81';
const address = '127.0.0.1:8793', url = `http://${address}`;
const deviceName = 'Cavo Electron Demo Device';
const cloudScript = resolve(root, '../../maker-cloud/deploy/desktop-demo-cloud.py');
const lsof = args => {
  const result = spawnSync('lsof', ['-nP', ...args], { encoding: 'utf8' });
  if (result.error) throw result.error;
  if (result.signal || ![0, 1].includes(result.status) || result.stderr.trim()) {
    throw new Error('无法核验模拟设备监听进程');
  }
  return result.stdout.trim().split('\n');
};
const listeners = () => lsof(['-iTCP:8793', '-sTCP:LISTEN', '-Fpn']);
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
function recordedPid() {
  try {
    const pid = readFileSync(pidFile, 'utf8').trim();
    return /^[1-9][0-9]*$/.test(pid) && Number(pid) > 1 ? Number(pid) : 0;
  } catch (error) {
    if (error.code === 'ENOENT') return 0;
    throw error;
  }
}
function verifiedRuntimePath() {
  let path;
  try { path = realpathSync(runtimePath); }
  catch (error) {
    if (error.code !== 'ENOENT') throw error;
    throw new Error(`正式 C runtime 不存在：${runtimePath}`);
  }
  const hash = createHash('sha256').update(readFileSync(path)).digest('hex');
  if (hash !== runtimeSha) throw new Error(`runtime SHA256 不符：${hash}`);
  return path;
}
function ownsListener(pid, path, bound) {
  if (!pid || bound.filter(line => line.startsWith('p')).join() !== `p${pid}`
    || bound.filter(line => line.startsWith('n')).join() !== `n${address}`) return false;
  const processFiles = lsof(['-a', '-p', String(pid), '-d', 'txt,1,2', '-Ffn']);
  const log = `n${join(realpathSync(device), 'runtime.log')}`;
  return processFiles.includes(`n${path}`)
    && processFiles[processFiles.indexOf('f1') + 1] === log
    && processFiles[processFiles.indexOf('f2') + 1] === log
    && processFiles.includes('f1') && processFiles.includes('f2');
}
async function panelReady() {
  try {
    const response = await fetch(`${url}/api/state`, { signal: AbortSignal.timeout(1500), redirect: 'error' });
    if (!response.ok) return false;
    const state = await response.json();
    return state.simulated === true && state.device_name === deviceName && Boolean(state.runtime?.runtime_id);
  } catch {
    return false;
  }
}
async function runtime() {
  const bound = listeners();
  const path = verifiedRuntimePath();
  let pid = recordedPid();
  let child, launchError;
  if (bound[0]) {
    if (!ownsListener(pid, path, bound)) throw new Error('8793 已被非本演示的进程占用，不接管');
  } else {
    mkdirSync(device, { recursive: true, mode: 0o700 });
    chmodSync(device, 0o700);
    const env = Object.fromEntries(Object.entries(process.env).filter(([key]) => !key.startsWith('IOT_PANEL_')));
    Object.assign(env, {
      IOT_PANEL_CLOUD_URL: 'http://127.0.0.1:8080',
      IOT_PANEL_ADDRESS: address,
      IOT_PANEL_TIME_SCALE: '20',
      IOT_PANEL_IDENTITY_PATH: join(device, 'device-identity.json'),
      IOT_PANEL_DEVICE_NAME: deviceName,
    });
    const log = openSync(join(device, 'runtime.log'), 'a', 0o600);
    try { child = spawn(path, [], { detached: true, stdio: ['ignore', log, log], env }); }
    finally { closeSync(log); }
    child.on('error', error => { launchError = error; });
    pid = child.pid;
  }
  try {
    const deadline = Date.now() + 10000;
    while (Date.now() < deadline) {
      if (launchError) throw launchError;
      if (child?.exitCode != null || child?.signalCode) throw new Error('模拟设备启动进程已退出');
      const current = listeners();
      if (current[0]) {
        if (!ownsListener(pid, path, current)) throw new Error('8793 监听进程与本演示 profile 不符');
        if (await panelReady() && ownsListener(pid, path, listeners())) {
          if (child) writeFileSync(pidFile, String(pid), { mode: 0o600 });
          child?.unref();
          console.log(`runtime ${child ? 'started' : 'already running'} pid=${pid} ${url}`);
          return;
        }
      }
      await sleep(250);
    }
    throw new Error('模拟设备未在预期时间内就绪');
  } catch (error) {
    if (child?.pid && child.exitCode === null && child.signalCode === null) child.kill('SIGTERM');
    throw error;
  }
}
async function stop() {
  const bound = listeners();
  if (!bound[0]) { console.log('no demo runtime of this profile'); return; }
  const pid = recordedPid();
  const path = verifiedRuntimePath();
  if (!ownsListener(pid, path, bound)) throw new Error('8793 监听进程与本演示 profile 不符');
  process.kill(pid, 'SIGTERM');
  for (let i = 0; i < 40; i++) {
    if (!listeners().includes(`p${pid}`)) {
      if (recordedPid() === pid) rmSync(pidFile, { force: true });
      console.log(`runtime stopped pid=${pid}`);
      return;
    }
    await sleep(250);
  }
  throw new Error('演示设备未在预期时间内停止');
}
function run(binary, args, options) {
  return new Promise((resolveExit, reject) => {
    const child = spawn(binary, args, { stdio: 'inherit', ...options });
    child.once('error', reject);
    child.once('exit', (code, signal) => resolveExit(code ?? (signal === 'SIGINT' ? 130 : 1)));
  });
}
function electron(args) {
  const binary = process.env.CAVO_ELECTRON_BINARY || require('electron');
  const env = { ...process.env, CAVO_ELECTRON_PROFILE_DIR: profile, CAVO_DEMO_DEVICE_URL: url };
  delete env.ELECTRON_RUN_AS_NODE;
  return run(binary, [root, ...args], { env });
}
const [command = 'up', ...rest] = process.argv.slice(2);
try {
  if (command === 'stop') await stop();
  else if (command === 'status') {
    const bound = listeners();
    const pid = recordedPid();
    const own = bound[0] && pid && ownsListener(pid, verifiedRuntimePath(), bound);
    console.log(JSON.stringify({ profile, runtimePid: own ? pid : null, port8793: Boolean(bound[0]) }));
  }
  else if (command === 'reset') {
    // Only this profile's own simulated runtime and its job-ownership record; never a physical or other-user device.
    await stop(); rmSync(join(profile, 'device-job.json'), { force: true }); await runtime(); console.log('demo device job record cleared; run npm run demo');
  }
  else if (command === 'runtime') await runtime();
  else if (['up', 'prepare', 'verify'].includes(command)) {
    const cloudExit = await run('python3', [cloudScript]);
    if (cloudExit) {
      console.error(`Cloud 未就绪（退出码 ${cloudExit}），演示未启动`);
      process.exit(cloudExit);
    }
    await runtime();
    if (command === 'prepare') process.exitCode = await electron(['--cavo-demo-prepare', ...rest]);
    else if (command === 'verify') process.exitCode = await electron(['--cavo-real-chain', '--relogin', ...rest]);
    else if (command === 'up') process.exitCode = await electron(['--cavo-demo-launch', ...rest]);
  } else throw new Error(`未知命令 ${command}`);
} catch (error) { console.error(error.message); process.exitCode = 1; }
