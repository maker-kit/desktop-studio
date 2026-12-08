import { execFile, spawn } from 'node:child_process';
import { copyFile, mkdir, realpath, stat, writeFile } from 'node:fs/promises';
import { homedir } from 'node:os';
import { dirname, join, resolve, sep } from 'node:path';
import { promisify } from 'node:util';
import { failure } from '../workspace/tasks.mjs';

// Runs the pinned PrusaSlicer release as a separate process; nothing is linked.
export class PrusaSlicer {
  constructor(config, storageRoot, resourcesPath) {
    Object.assign(this, { config, storageRoot, resourcesPath });
  }
  async locate() {
    if (this.executable) return this.executable;
    const { engine } = this.config;
    const bundled = this.resourcesPath && join(this.resourcesPath, 'slicers/PrusaSlicer.app/Contents/MacOS/PrusaSlicer');
    const candidates = bundled ? [bundled]
      : [process.env.CAVO_PRUSASLICER, ...engine.executables].filter(Boolean).map(path => path.replace(/^~(?=\/)/, homedir()));
    for (const path of candidates) {
      if (!(await stat(path).catch(() => null))?.isFile()) continue;
      if (bundled && !(await realpath(path)).startsWith(await realpath(this.resourcesPath) + sep)) break;
      const { stdout } = await promisify(execFile)(path, ['--help'], { timeout: 30000, maxBuffer: 4 << 20 })
        .catch(error => { throw failure('unavailable', `无法启动 ${engine.id} ${engine.version}：${error.code || error.message}`); });
      const version = /^PrusaSlicer-(\S+)/.exec(stdout)?.[1];
      if (version !== engine.version) throw failure('unavailable', `切片引擎版本为 ${version || '未知'}，需要 ${engine.id} ${engine.version}`);
      return this.executable = path;
    }
    if (bundled) throw failure('unavailable', `安装包缺少 ${engine.id} ${engine.version}，请重新安装 Maker`);
    throw failure('unavailable', `未找到 ${engine.id} ${engine.version}，请安装后重试或设置 CAVO_PRUSASLICER`);
  }
  async datadir() {
    if (this.data) return this.data;
    const { engine } = this.config, data = join(this.storageRoot, 'fdm', `prusaslicer-${engine.version}`);
    await mkdir(join(data, 'vendor'), { recursive: true });
    await copyFile(resolve(dirname(await this.locate()), '../Resources/profiles', `${engine.vendorBundle}.ini`), join(data, 'vendor', `${engine.vendorBundle}.ini`));
    await writeFile(join(data, 'PrusaSlicer.ini'), `[vendor:${engine.vendorBundle}]\nmodel:${engine.vendorModel} = ${engine.vendorVariant}\n`);
    return this.data = data;
  }
  async slice({ input, output, materials, colors, vase, signal, onProgress = () => {} }) {
    const args = ['--datadir', await this.datadir(), '--printer-profile', this.config.printer.profile, '--print-profile', this.config.process.profile,
      ...materials.flatMap(profile => ['--material-profile', profile]), '--filament-colour', colors.join(';'),
      ...(vase ? ['--spiral-vase', '--perimeters', '1', '--fill-density', '0%',
        '--top-solid-layers', '0', '--top-solid-min-thickness', '0',
        '--no-support-material', '--no-wipe-tower', '--no-thin-walls'] : []),
      '--binary-gcode=0', '--dont-arrange', '--export-gcode', '--output', output, input];
    signal?.throwIfAborted();
    const child = spawn(await this.locate(), args, { stdio: ['ignore', 'pipe', 'pipe'] });
    const abort = () => child.kill('SIGTERM');
    signal?.addEventListener('abort', abort, { once: true });
    let tail = '';
    const read = chunk => {
      const lines = (tail + chunk).split(/\r?\n/); tail = lines.pop();
      for (const line of lines) {
        const step = /^(\d+) => (.+)$/.exec(line.trim());
        if (step) onProgress({ percent: Number(step[1]), message: step[2] }); else if (line.trim()) this.lastMessage = line.trim();
      }
    };
    this.lastMessage = '';
    child.stdout.setEncoding('utf8').on('data', read); child.stderr.setEncoding('utf8').on('data', read);
    try {
      const code = await new Promise((done, fail) => { child.once('error', fail); child.once('close', done); });
      signal?.throwIfAborted();
      if (code !== 0 || !(await stat(output).catch(() => null))?.isFile())
        throw failure('failed', `切片失败：${this.lastMessage.replace(/^\[[^\]]+\]\s*(\[[^\]]+\]\s*)*/, '') || `引擎退出码 ${code}`}`);
    } finally { signal?.removeEventListener('abort', abort); }
  }
}
