import type { AssetRef, ImportFormat, ProjectState, SceneFragment } from '../types';
import { getAsset } from '../assets';
import { parseSvg } from './svg';
import { parseDxf } from './dxf';
import { parseBitmap, traceBitmapObject } from './bitmap';
import { formatFromName } from './common';
import { CavoError } from '../errors';

export { parseSvg, parseDxf, parseBitmap, traceBitmapObject, formatFromName };
export { textToFragment, availableFontPaths, fontMetrics } from './text';

export interface IProjectLoader {
  format: Exclude<ImportFormat, 'cavo' | 'unknown'>;
  canImport(asset: AssetRef): boolean;
  import(project: ProjectState, asset: AssetRef): Promise<SceneFragment>;
}

const plugins: IProjectLoader[] = [
  {
    format: 'svg',
    canImport: (asset) => formatFromName(asset.name) === 'svg',
    import: async (project, asset) => parseSvg(new TextDecoder().decode(requireAsset(project, asset).bytes), asset.name),
  },
  {
    format: 'dxf',
    canImport: (asset) => formatFromName(asset.name) === 'dxf',
    import: async (project, asset) => parseDxf(new TextDecoder().decode(requireAsset(project, asset).bytes), asset.name),
  },
  {
    format: 'bitmap',
    canImport: (asset) => formatFromName(asset.name) === 'bitmap',
    import: async (project, asset) => parseBitmap(requireAsset(project, asset).bytes, asset.mime, asset.name, asset.id, project.scene.canvas),
  },
];

export async function loadImportFile(project: ProjectState, asset: AssetRef): Promise<SceneFragment> {
  const plugin = plugins.find((candidate) => candidate.canImport(asset));
  if (!plugin) throw new CavoError('errors.unsupportedFile', { name: asset.name });
  return plugin.import(project, asset);
}

export function mimeForName(name: string): string {
  const extension = name.toLowerCase().split('.').pop();
  if (extension === 'png') return 'image/png';
  if (extension === 'jpg' || extension === 'jpeg') return 'image/jpeg';
  if (extension === 'webp') return 'image/webp';
  if (extension === 'bmp') return 'image/bmp';
  if (extension === 'svg') return 'image/svg+xml';
  return 'application/octet-stream';
}

function requireAsset(project: ProjectState, asset: AssetRef) {
  const record = getAsset(project, asset.id);
  if (!record) throw new CavoError('errors.missingAsset', { name: asset.name });
  return record;
}
