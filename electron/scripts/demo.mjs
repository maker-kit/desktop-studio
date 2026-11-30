#!/usr/bin/env node
// Repeatable Electron demo: own simulated C runtime + prepared demo profile + visible app.
//   node scripts/demo.mjs [up] | runtime | prepare [--relogin] | verify | stop | status
import { spawn, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { createRequire } from 'node:module';
import { closeSync, existsSync, mkdirSync, openSync, readFileSync, rmSync, writeFileSync, chmodSync } from 'node:fs';
import { homedir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
const require = createRequire(import.meta.url), root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const profile = process.env.CAVO_ELECTRON_PROFILE_DIR || join(homedir(), 'Library/Application Support/CavoElectronDemo');
const device = join(profile, 'virtual-device'), pidFile = join(device, 'runtime.pid');
const runtimePath = process.env.CAVO_DEMO_RUNTIME || '/private/tmp/cavo-iot-qt-candidate-f294a25.AKgKZn/aarch64-apple-darwin/debug/examples/iot-panel';
const runtimeSha = process.env.CAVO_DEMO_RUNTIME_SHA256 || '679d86f1343f951826001a76828a0164781467175476809bb6f8330c9da2ad81';
const address = '127.0.0.1:8793', url = `http://${address}`;
const alive = pid => { try { process.kill(pid, 0); return true; } catch { return false; } };
const ownPid = () => { try { const pid = Number(readFileSync(pidFile, 'utf8')); return pid > 1 && alive(pid) && spawnSync('ps', ['-p', String(pid), '-o', 'command=']).stdout.toString().includes('iot-panel') ? pid : 0; } catch { return 0; } };
const portBusy = () => spawnSync('lsof', ['-nP', '-iTCP:8793', '-sTCP:LISTEN']).status === 0;
const sleep = ms => new Promise(r => setTimeout(r, ms));
async function runtime() {
  if (ownPid()) { console.log(`runtime already running pid=${ownPid()} ${url}`); return; }
  if (portBusy()) throw new Error('8793 已被非本演示的进程占用，不接管');
  if (!existsSync(runtimePath)) throw new Error(`正式 C runtime 不存在：${runtimePath}；请回报总架构，不要换成旧诊断 binary`);
  const hash = createHash('sha256').update(readFileSync(runtimePath)).digest('hex');
  if (hash !== runtimeSha) throw new Error(`runtime SHA256 不符：${hash}`);
  mkdirSync(device, { recursive: true, mode: 0o700 }); chmodSync(device, 0o700);
  const log = openSync(join(device, 'runtime.log'), 'a', 0o600);
  const child = spawn(runtimePath, [], { detached: true, stdio: ['ignore', log, log], env: { ...process.env, IOT_PANEL_CLOUD_URL: 'http://127.0.0.1:8080', IOT_PANEL_ADDRESS: address,
    IOT_PANEL_TIME_SCALE: '20', IOT_PANEL_IDENTITY_PATH: join(device, 'device-identity.json'), IOT_PANEL_DEVICE_NAME: 'Cavo Electron Demo Device' } });
  child.unref(); closeSync(log); writeFileSync(pidFile, String(child.pid), { mode: 0o600 });
  for (let i = 0; i < 40; i++) { if (portBusy()) { console.log(`runtime started pid=${child.pid} ${url}`); return; } await sleep(250); }
  throw new Error('runtime 未在预期时间内监听 8793');
}
function stop() {
  const pid = ownPid(); if (!pid) { console.log('no demo runtime of this profile'); return; }
  process.kill(pid, 'SIGTERM'); rmSync(pidFile, { force: true }); console.log(`runtime stopped pid=${pid}`);
}
function electron(args, { inherit = true } = {}) {
  let binary = process.env.CAVO_ELECTRON_BINARY; if (!binary) binary = require('electron');
  const env = { ...process.env, CAVO_ELECTRON_PROFILE_DIR: profile }; delete env.ELECTRON_RUN_AS_NODE;
  return new Promise(resolveExit => spawn(binary, [root, ...args], { stdio: inherit ? 'inherit' : 'pipe', env }).on('exit', code => resolveExit(code ?? 1)));
}
const [command = 'up', ...rest] = process.argv.slice(2);
try {
  if (command === 'stop') stop();
  else if (command === 'status') console.log(JSON.stringify({ profile, runtimePid: ownPid() || null, port8793: portBusy() }));
  else if (command === 'runtime') await runtime();
  else {
    await runtime();
    if (command === 'prepare') process.exitCode = await electron(['--cavo-demo-prepare', ...rest]);
    else if (command === 'verify') process.exitCode = await electron(['--cavo-real-chain', ...rest]);
    else if (command === 'up') { process.exitCode = await electron(['--cavo-demo-prepare', ...rest]); if (!process.exitCode) process.exitCode = await electron([]); }
    else throw new Error(`未知命令 ${command}`);
  }
} catch (error) { console.error(error.message); process.exitCode = 1; }
