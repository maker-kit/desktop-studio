import { createRequire } from 'node:module';
import { spawn } from 'node:child_process';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const require = createRequire(import.meta.url), root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
let executable = process.env.CAVO_ELECTRON_BINARY;
if (!executable) {
  try { executable = require('electron'); }
  catch { throw new Error('Electron 37.10.3 尚未安装。安装固定开发依赖，或通过 CAVO_ELECTRON_BINARY 指定已核实的 37.10.3 二进制。'); }
}
const child = spawn(executable, [root, ...process.argv.slice(2)], { stdio: 'inherit' });
child.on('error', error => { console.error(error.message); process.exitCode = 1; });
child.on('exit', (code, signal) => { process.exitCode = code ?? (signal ? 1 : 0); });
