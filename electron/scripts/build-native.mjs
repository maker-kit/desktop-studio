import { existsSync, mkdirSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const workspace = resolve(root, '../../..');
const include = process.env.CAVO_NODE_INCLUDE || resolve(dirname(process.execPath), '../include/node');
if (!existsSync(resolve(include, 'node_api.h'))) throw new Error('Set CAVO_NODE_INCLUDE to the installed Node headers');
mkdirSync(resolve(root, 'build'), { recursive: true });
const sources = ['addon.cc', 'maker_bridge.cc', 'core_bridge.cc', 'iot_bridge.cc'];
const args = ['-std=c++20', '-O2', '-DNAPI_VERSION=8', '-shared', '-fPIC', '-I', include,
  '-I', resolve(workspace, 'maker-kit/maker-sdk/include'),
  '-I', resolve(workspace, 'mako-kit/mako-core/include'),
  '-I', resolve(workspace, 'iot-kit/sdk/app-ffi/include'),
  ...sources.map(name => resolve(root, 'native', name)), '-o', resolve(root, 'build/cavo-native.node')];
if (process.platform === 'darwin') args.push('-undefined', 'dynamic_lookup');
else if (process.platform === 'linux') args.push('-ldl');
else throw new Error('Native build toolchain for this platform has not been configured');
const result = spawnSync(process.env.CXX || 'c++', args, { stdio: 'inherit' });
process.exit(result.status ?? 1);
