import { spawn } from 'node:child_process';
import { existsSync } from 'node:fs';
import path from 'node:path';

const isWindows = process.platform === 'win32';
const localBin = (name) => path.join(process.cwd(), 'node_modules', '.bin', isWindows ? `${name}.cmd` : name);
const viteBin = localBin('vite');
const electronBin = localBin('electron');

for (const [name, bin] of [['vite', viteBin], ['electron', electronBin]]) {
  if (!existsSync(bin)) {
    console.error(`Missing ${name}. Run "npm install" in ${process.cwd()} first.`);
    process.exit(1);
  }
}

const vite = spawn(viteBin, ['--host', '127.0.0.1', '--port', '5173', '--strictPort'], {
  stdio: 'inherit',
  shell: isWindows,
});

const serverUrl = 'http://127.0.0.1:5173';
let electron;

async function waitForServer() {
  for (let i = 0; i < 80; i += 1) {
    try {
      const response = await fetch(serverUrl);
      if (response.ok) return;
    } catch {
      // vite not ready yet
    }
    await new Promise((resolve) => setTimeout(resolve, 250));
  }
  throw new Error('Vite dev server did not start');
}

try {
  await waitForServer();
  electron = spawn(electronBin, ['.'], {
    stdio: 'inherit',
    shell: isWindows,
    env: { ...process.env, VITE_DEV_SERVER_URL: serverUrl },
  });
  electron.on('exit', (code) => {
    vite.kill('SIGTERM');
    process.exit(code ?? 0);
  });
} catch (error) {
  console.error(error);
  vite.kill('SIGTERM');
  process.exit(1);
}

for (const signal of ['SIGINT', 'SIGTERM']) {
  process.on(signal, () => {
    electron?.kill('SIGTERM');
    vite.kill('SIGTERM');
    process.exit(0);
  });
}
