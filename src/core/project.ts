import { strFromU8, strToU8, unzipSync, zipSync } from 'fflate';
import type { AssetRecord, CanvasState, LaserJob, Layer, ProjectState, SceneObject, SceneState } from './types';
import { CavoError } from './errors';

export const FORMAT_VERSION = 2;

interface CavoManifest {
  app: 'cavo';
  formatVersion: number;
  createdAt: string;
  canvas: CanvasState;
  assets: Array<{ id: string; hash: string; name: string; mime: string; path?: string }>;
}

interface CavoSceneFile {
  canvas: CanvasState;
  layers: Layer[];
  objects: SceneObject[];
}

export function saveCavo(project: ProjectState, job?: LaserJob | null): Uint8Array {
  const manifest: CavoManifest = {
    app: 'cavo',
    formatVersion: FORMAT_VERSION,
    createdAt: new Date().toISOString(),
    canvas: project.scene.canvas,
    assets: [...project.assets.values()].map(({ bytes: _bytes, ...asset }) => asset),
  };
  const scene: CavoSceneFile = {
    canvas: project.scene.canvas,
    layers: project.scene.layers,
    objects: [...project.scene.objects.values()],
  };
  const files: Record<string, Uint8Array> = {
    'manifest.json': strToU8(JSON.stringify(manifest, null, 2)),
    'scene.json': strToU8(JSON.stringify(scene, null, 2)),
    'thumbnails/placeholder.txt': strToU8('thumbnail generation is deferred\n'),
    'agent/manifest.json': strToU8(JSON.stringify({ enabled: false, placeholder: true }, null, 2)),
  };
  if (job) files['cam/job.json'] = strToU8(JSON.stringify(job, null, 2));
  for (const asset of project.assets.values()) files[`assets/${asset.hash}`] = asset.bytes;
  return zipSync(files, { level: 6 });
}

export function loadCavo(bytes: Uint8Array): { project: ProjectState; job: LaserJob | null } {
  const files = unzipSync(bytes);
  const manifestBytes = files['manifest.json'];
  const sceneBytes = files['scene.json'];
  if (!manifestBytes || !sceneBytes) throw new CavoError('errors.invalidCavo');
  const manifest = JSON.parse(strFromU8(manifestBytes)) as CavoManifest;
  if (manifest.app !== 'cavo') throw new CavoError('errors.invalidCavo');
  const version = Number(manifest.formatVersion);
  if (!Number.isFinite(version) || version > FORMAT_VERSION) {
    throw new CavoError('errors.unsupportedCavoVersion', { version: manifest.formatVersion });
  }
  const sceneFile = JSON.parse(strFromU8(sceneBytes)) as CavoSceneFile;
  const scene: SceneState = {
    canvas: sceneFile.canvas,
    layers: sceneFile.layers,
    objects: new Map(sceneFile.objects.map((object) => [object.id, object])),
  };
  const assets = new Map<string, AssetRecord>();
  for (const asset of manifest.assets) {
    const data = files[`assets/${asset.hash}`];
    if (data) assets.set(asset.id, { ...asset, bytes: data });
  }
  let job: LaserJob | null = null;
  const jobBytes = files['cam/job.json'];
  if (jobBytes) job = JSON.parse(strFromU8(jobBytes)) as LaserJob;
  return { project: { scene, assets }, job };
}

export function downloadBytes(name: string, bytes: Uint8Array, mime = 'application/octet-stream'): void {
  const blob = new Blob([bytes.slice().buffer], { type: mime });
  const url = URL.createObjectURL(blob);
  const anchor = document.createElement('a');
  anchor.href = url;
  anchor.download = name;
  anchor.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}
