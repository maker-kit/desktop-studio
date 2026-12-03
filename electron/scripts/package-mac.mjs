import { execFileSync, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { createReadStream, cpSync, existsSync, lstatSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, renameSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const json = path => JSON.parse(readFileSync(path, 'utf8'));
const lockPath = join(root, 'config/macos-release-lock.json');
const lock = json(lockPath);
const pkg = json(join(root, 'package.json'));
const inputs = resolve(process.env.MAKER_RELEASE_INPUTS || join(root, 'build/release-inputs'));
const cellar = process.env.MAKER_HOMEBREW_CELLAR || '/opt/homebrew/Cellar';
const nativeInputs = process.env.MAKER_NATIVE_INPUTS && resolve(process.env.MAKER_NATIVE_INPUTS);
const dist = join(root, 'dist');
const name = `Maker-${pkg.version}-mac-arm64`;
const run = (command, args, options = {}) => execFileSync(command, args, { encoding: 'utf8', cwd: root, ...options });
const copy = (source, dest) => {
  mkdirSync(dirname(dest), { recursive: true });
  cpSync(source, dest, { recursive: true, dereference: true });
};
const checkSignature = path => run('/usr/bin/codesign', ['--verify', '--deep', '--strict', '--all-architectures', path]);

async function verify(path, sha256) {
  if (!existsSync(path)) throw new Error(`Missing release input: ${path}`);
  const hash = createHash('sha256');
  for await (const chunk of createReadStream(path)) hash.update(chunk);
  if (hash.digest('hex') !== sha256) throw new Error(`Unexpected SHA-256: ${path}`);
  return path;
}

async function archive(entry, fallback, offline) {
  let path = join(inputs, entry.file);
  if (!existsSync(path) && fallback && existsSync(fallback)) path = fallback;
  if (!existsSync(path) && !offline) {
    const temporary = path + '.download-' + process.pid;
    try {
      run('/usr/bin/curl', ['--fail', '--location', '--retry', '2', '--output', temporary, entry.url], { stdio: 'inherit' });
      await verify(temporary, entry.sha256);
      renameSync(temporary, path);
    } finally { rmSync(temporary, { force: true }); }
  }
  return verify(path, entry.sha256);
}

function sign(path) {
  run('/usr/bin/codesign', ['--force', '--sign', '-', '--timestamp=none', path]);
}

function relocateNative(path, names, dylib) {
  if (!lstatSync(path).isFile()) throw new Error(`Expected a private native file: ${path}`);
  run('/usr/bin/lipo', [path, '-verify_arch', 'arm64']);
  const commands = run('/usr/bin/otool', ['-l', path]);
  const currentId = /cmd LC_ID_DYLIB\s+cmdsize \d+\s+name (.+) \(offset/.exec(commands)?.[1];
  const changes = [];
  if (dylib || currentId) changes.push('-id', '@loader_path/' + basename(path));
  for (const match of commands.matchAll(/cmd LC_RPATH\s+cmdsize \d+\s+path (.+) \(offset/g)) {
    changes.push('-delete_rpath', match[1]);
  }
  for (const line of run('/usr/bin/otool', ['-L', path]).split('\n').slice(1)) {
    const dependency = /^\s+(.+?) \(compatibility version/.exec(line)?.[1];
    if (!dependency || dependency === currentId || /^\/(usr\/lib|System\/Library)\//.test(dependency)) continue;
    const file = basename(dependency);
    if (!names.has(file)) throw new Error(`Unbundled dependency ${dependency} (${path})`);
    changes.push('-change', dependency, '@loader_path/' + file);
  }
  if (changes.length) run('/usr/bin/install_name_tool', [...changes, path]);
  sign(path);
}

function setPlist(plist, key, value) {
  run('/usr/bin/plutil', ['-replace', key, '-string', value, plist]);
}

if (process.platform !== 'darwin' || process.arch !== 'arm64') throw new Error('Run this command on Apple Silicon with arm64 Node.js');
const args = process.argv.slice(2);
if (args.some(arg => arg !== '--offline')) throw new Error('Usage: npm run package:mac -- [--offline]');
const offline = args.includes('--offline');
if (lock.prusa.version !== json(join(root, 'config/fdm.json')).engine.version ||
    lock.electron.version !== pkg.devDependencies.electron ||
    pkg.dependencies.three !== json(join(root, 'node_modules/three/package.json')).version) {
  throw new Error('Release runtime versions do not match app configuration');
}
mkdirSync(inputs, { recursive: true });
mkdirSync(dist, { recursive: true });
const staging = mkdtempSync(join(dist, '.maker-stage-'));
try {
  const [prusaImage, prusaSource, electronZip, ...nativeSources] = await Promise.all([
    archive(lock.prusa.dmg, join(homedir(), 'Library/Application Support/CavoTools/prusaslicer-2.9.7', lock.prusa.dmg.file), offline),
    archive(lock.prusa.source, null, offline),
    archive(lock.electron, null, offline),
    ...Object.entries(lock.homebrew).filter(([, entry]) => entry.sourceFile).map(async ([formula, entry]) =>
      [formula, await archive({ file: entry.sourceFile, url: entry.source, sha256: entry.sourceSha256 }, null, offline)]),
  ]);

  const image = join(staging, 'image');
  const app = join(image, 'Maker.app');
  const resources = join(app, 'Contents/Resources');
  const appCode = join(resources, 'app');
  const notices = join(resources, 'Licenses');
  const prusaNotices = join(notices, 'PrusaSlicer');
  const source = join(image, 'Source');
  const extracted = join(staging, 'electron');
  mkdirSync(image);
  run('/usr/bin/ditto', ['-x', '-k', electronZip, extracted]);
  renameSync(join(extracted, 'Electron.app'), app);
  const contents = join(app, 'Contents');
  const plist = join(contents, 'Info.plist');
  for (const [key, value] of Object.entries({
    CFBundleDisplayName: 'Maker', CFBundleName: 'Maker', CFBundleExecutable: 'Maker',
    CFBundleIdentifier: 'com.cavo.maker.desktop', CFBundleShortVersionString: pkg.version,
    CFBundleVersion: pkg.version, LSMinimumSystemVersion: '26.0',
    LSApplicationCategoryType: 'public.app-category.productivity',
  })) setPlist(plist, key, value);
  run('/usr/bin/plutil', ['-remove', 'ElectronAsarIntegrity', plist]);
  renameSync(join(contents, 'MacOS/Electron'), join(contents, 'MacOS/Maker'));
  rmSync(join(resources, 'default_app.asar'));

  // Use the normal Electron production entry with only its runtime files.
  for (const folder of ['main', 'renderer', 'services', 'shared']) copy(join(root, folder), join(appCode, folder));
  for (const file of ['fdm.json', 'fdm-sample.json']) copy(join(root, 'config', file), join(appCode, 'config', file));
  writeFileSync(join(appCode, 'package.json'), JSON.stringify({ name: 'maker', version: pkg.version, type: pkg.type, main: pkg.main }));
  const three = join(root, 'node_modules/three');
  for (const file of ['package.json', 'build', 'examples/jsm/lines']) {
    copy(join(three, file), join(appCode, 'node_modules/three', file));
  }

  for (const [from, to] of [
    ['../qt/app/shell/assets/icons', 'icons'], ['../qt/app/shell/assets/artwork', 'artwork'],
    ['../docs/design/ui/assets/home/loading-v.svg', 'brand/loading-v.svg'],
    ['../../maker-sdk/target/mobile/ios-simulator-arm64/assets/NotoSansCJKsc-Regular.otf', 'fonts/NotoSansCJKsc-Regular.otf'],
  ]) copy(resolve(root, from), join(resources, 'assets', to));
  const desktopRoot = resolve(root, '..');
  const examples = run('git', ['-C', desktopRoot, 'ls-files', '-z', '--', 'example/proj']).split('\0').filter(Boolean);
  for (const file of examples) {
    const relative = file.slice('example/proj/'.length);
    copy(join(desktopRoot, file), join(resources, 'assets/examples', relative));
  }

  run(process.execPath, [join(root, 'scripts/build-native.mjs')], { stdio: 'inherit' });
  const nativeDir = join(resources, 'native');
  copy(join(root, 'build/cavo-native.node'), join(nativeDir, 'cavo-native.node'));
  const libraries = new Set(Object.keys(lock.nativeLibraries));
  for (const [file, entry] of Object.entries(lock.nativeLibraries)) {
    const from = nativeInputs ? join(nativeInputs, file) : resolve(root, entry.default);
    copy(await verify(from, entry.sha256), join(nativeDir, file));
  }
  for (const [formula, entry] of Object.entries(lock.homebrew)) {
    const formulaPath = join(cellar, formula, entry.version);
    for (const [file, hash] of Object.entries(entry.binaries)) {
      copy(await verify(join(formulaPath, 'lib', file), hash), join(nativeDir, file));
      libraries.add(file);
    }
    for (const file of entry.notices) copy(join(formulaPath, file), join(notices, 'Native', formula, file));
    copy(join(formulaPath, 'INSTALL_RECEIPT.json'), join(notices, 'Native', formula, 'build-receipt.json'));
  }
  for (const file of libraries) relocateNative(join(nativeDir, file), libraries, true);
  relocateNative(join(nativeDir, 'cavo-native.node'), libraries, false);

  for (const [formula, path] of nativeSources) {
    copy(path, join(source, basename(path)));
    for (const file of lock.homebrew[formula].sourceNotices ?? []) {
      writeFileSync(join(notices, 'Native', formula, basename(file)),
        run('/usr/bin/tar', ['-xOf', path, file]));
    }
  }
  copy(prusaSource, join(source, lock.prusa.source.file));
  copy(lockPath, join(source, 'macos-release-lock.json'));
  copy(lockPath, join(notices, 'macos-release-lock.json'));
  const prusaSourceDir = join(staging, 'prusa-source');
  mkdirSync(prusaSourceDir);
  run('/usr/bin/tar', ['-xf', prusaSource, '-C', prusaSourceDir, '--strip-components', '1']);
  for (const file of ['LICENSE', 'resources/fonts/README.txt', 'src/slic3r/GUI/AboutDialog.cpp']) {
    copy(join(prusaSourceDir, file), join(prusaNotices, file));
  }
  for (const file of run('/usr/bin/find', ['bundled_deps', 'src', 'resources', '-type', 'f',
    '(', '-iname', 'license*', '-o', '-iname', 'copying*', '-o', '-iname', '*copyright*', ')'], { cwd: prusaSourceDir }).trim().split('\n')) {
    copy(join(prusaSourceDir, file), join(prusaNotices, file));
  }
  for (const [from, to] of [
    [join(extracted, 'LICENSE'), 'Electron/LICENSE'], [join(extracted, 'LICENSES.chromium.html'), 'Electron/LICENSES.chromium.html'],
    [join(three, 'LICENSE'), 'Three/LICENSE'], [resolve(root, '../LICENSE'), 'Maker/LICENSE'],
    [resolve(root, '../qt/app/shell/assets/icons/LICENSE.lucide'), 'Assets/LICENSE.lucide'],
    [resolve(root, '../docs/design/ui/assets/home/LICENSE'), 'Assets/Home-LICENSE'],
    [resolve(root, '../docs/design/ui/assets/home/TYPOGRAPHY-NOTICE.md'), 'Assets/TYPOGRAPHY-NOTICE.md'],
    [resolve(root, '../../tablet-studio/third_party/maker-sdk/NOTO-OFL-1.1.txt'), 'Assets/NOTO-OFL-1.1.txt'],
    [resolve(root, '../../maker-sdk/licenses/third-party'), 'Native/Maker-SDK'],
    [resolve(root, '../../../mako-kit/mako-core/LICENSE'), 'Native/Mako-Core/LICENSE'],
    [join(root, 'docs/macos-third-party.md'), 'README.md'],
  ]) copy(from, join(notices, to));

  // Preserve the original, signed app including its vendor profiles, fonts and other assets.
  const mount = join(staging, 'prusa-volume');
  const prusa = join(resources, 'slicers/PrusaSlicer.app');
  mkdirSync(mount);
  mkdirSync(dirname(prusa));
  run('/usr/bin/hdiutil', ['attach', '-readonly', '-nobrowse', '-mountpoint', mount, prusaImage]);
  try {
    const upstream = join(mount, 'Original Prusa Drivers/PrusaSlicer.app');
    checkSignature(upstream);
    const signature = spawnSync('/usr/bin/codesign', ['-dv', '--verbose=4', upstream], { encoding: 'utf8' });
    if (signature.status !== 0 || !signature.stderr.split('\n').includes('TeamIdentifier=' + lock.prusa.teamIdentifier)) {
      throw new Error('Unexpected PrusaSlicer signing team');
    }
    run('/usr/bin/ditto', [upstream, prusa]);
  } finally { run('/usr/bin/hdiutil', ['detach', mount]); }
  checkSignature(prusa);
  const engine = join(prusa, 'Contents/MacOS/PrusaSlicer');
  run('/usr/bin/lipo', [engine, '-verify_arch', 'arm64']);
  const version = /^PrusaSlicer-(\S+)/.exec(run(engine, ['--help']))?.[1];
  if (version !== lock.prusa.version) throw new Error(`Unexpected slicer version: ${version}`);
  const frameworks = join(contents, 'Frameworks');
  for (const file of readdirSync(frameworks)) {
    if (file.endsWith('.app')) sign(join(frameworks, file));
    if (file.endsWith('.framework')) sign(join(frameworks, file, 'Versions/A'));
  }
  sign(app);
  checkSignature(app);
  checkSignature(prusa);
  copy(join(root, 'docs/macos-install.md'), join(image, 'Read Me.md'));
  symlinkSync('/Applications', join(image, 'Applications'));

  const temporary = join(staging, name + '.dmg');
  run('/usr/bin/hdiutil', ['create', '-volname', 'Maker', '-srcfolder', image, '-format', 'UDZO', '-ov', temporary], { stdio: 'inherit' });
  run('/usr/bin/hdiutil', ['verify', temporary], { stdio: 'inherit' });
  const artifact = join(dist, name + '.dmg');
  renameSync(temporary, artifact);
  console.log(artifact);
} finally {
  // If detaching failed, never walk the mounted filesystem to remove staging.
  if (!existsSync(join(staging, 'prusa-volume/Original Prusa Drivers'))) rmSync(staging, { recursive: true, force: true });
}
