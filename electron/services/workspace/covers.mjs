import { readFile, realpath } from 'node:fs/promises';
import { resolve, sep, extname } from 'node:path';

// Only a bounded image from the already authorized project root, never renderer paths.
export async function coverData(root, relative = 'thumbnails/cover.png') {
  try {
    const directory = await realpath(root), path = await realpath(resolve(directory, relative));
    const type = { '.png': 'image/png', '.jpg': 'image/jpeg', '.jpeg': 'image/jpeg', '.svg': 'image/svg+xml' }[extname(path).toLowerCase()];
    if (!path.startsWith(directory + sep) || !type) return null;
    const data = await readFile(path);
    return data.length <= 2 * 1024 * 1024 ? `data:${type};base64,${data.toString('base64')}` : null;
  } catch (error) { if (['ENOENT', 'ENOTDIR', 'EACCES'].includes(error.code)) return null; throw error; }
}
