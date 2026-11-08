import type { AssetRecord, AssetRef, ProjectState } from './types';

export function hashBytes(bytes: Uint8Array): string {
  let hash = 0x811c9dc5;
  for (const byte of bytes) {
    hash ^= byte;
    hash = Math.imul(hash, 0x01000193);
  }
  const length = bytes.byteLength.toString(16).padStart(8, '0');
  return `${length}${(hash >>> 0).toString(16).padStart(8, '0')}`;
}

export function addAsset(
  project: ProjectState,
  name: string,
  bytes: Uint8Array,
  mime: string,
  path?: string,
): AssetRef {
  const hash = hashBytes(bytes);
  const existing = [...project.assets.values()].find((asset) => asset.hash === hash);
  if (existing) return existing;
  const id = `asset_${hash}`;
  const record: AssetRecord = { id, hash, name, mime, path, bytes };
  project.assets.set(id, record);
  return record;
}

export function getAsset(project: ProjectState, id: string): AssetRecord | undefined {
  return project.assets.get(id);
}
