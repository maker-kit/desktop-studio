#!/usr/bin/env node
// 手动对照的三个入口共用同一个确定性资产和打包器。
import { spawnSync } from 'node:child_process';
import { existsSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('.', import.meta.url));
const [backend, flag, ...rest] = process.argv.slice(2);
if (!['webgpu', 'webgl2', 'qt'].includes(backend) || (flag && flag !== '--smoke') || rest.length) {
  console.error('Usage: node preview.mjs webgpu|webgl2|qt [--smoke]');
  process.exit(2);
}

const smoke = flag === '--smoke';
const producer = join(root, 'producer/target/release/slicer-sim');
const renderer = backend === 'qt'
  ? join(root, 'qt/build/toolpath_preview_qt')
  : join(root, '../../electron/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron');
for (const path of [producer, renderer]) {
  if (!existsSync(path)) {
    console.error(`Missing ${path}. See the build steps in Qt 与 Electron 刀路预览选型实验.md.`);
    process.exit(1);
  }
}

function run(command, args, timeout) {
  const result = spawnSync(command, args, { stdio: 'inherit', timeout });
  if (result.error) throw result.error;
  if (result.status !== 0) throw new Error(`${command} exited with ${result.status ?? result.signal}`);
}

const session = mkdtempSync(join(tmpdir(), 'xt-toolpath-preview-'));
try {
  const source = join(session, 'main.xtsrc');
  const fixture = join(session, 'main.xtpv');
  run(process.execPath, [join(root, 'assets/gen-assets.mjs'), '--only', 'main', '--main-layers', '400', '--out', session]);
  run(producer, ['toolpath', source, fixture]);
  rmSync(source);
  const args = backend === 'qt'
    ? [fixture, ...(smoke ? ['--smoke'] : [])]
    : [join(root, 'electron/main.cjs'), '--backend', backend, '--preview-dir', session, ...(smoke ? ['--preview-smoke'] : [])];
  run(renderer, args, smoke ? 45000 : undefined);
} catch (error) {
  console.error(error.message);
  process.exitCode = 1;
} finally {
  rmSync(session, { recursive: true, force: true });
}
