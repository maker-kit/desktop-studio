import { unzipSync, strFromU8 } from 'fflate';
import { describe, expect, it } from 'vitest';
import { addAsset } from './assets';
import { createObject } from './commands';
import { geometryFromRect } from './geometry';
import { loadCavo, saveCavo } from './project';
import { createInitialProject } from './store';
import { DEFAULT_LASER, DEFAULT_TRANSFORM } from './types';

describe('.cavo roundtrip', () => {
  it('saves and reloads scene, assets and CAM job', () => {
    const project = createInitialProject();
    const object = createObject(geometryFromRect(0, 0, 20, 10), { name: 'Plate', transform: { ...DEFAULT_TRANSFORM } });
    project.scene.objects.set(object.id, object);
    const asset = addAsset(project, 'design.svg', new TextEncoder().encode('<svg/>'), 'image/svg+xml');
    const job = {
      createdAt: '2026-10-27T00:00:00.000Z',
      passes: [{
        mode: 'cut' as const,
        paths: [[{ x: 0, y: 0 }, { x: 10, y: 0 }]],
        power: 65,
        speed: 1200,
        repeat: 1,
        sourceObjectIds: [object.id],
        order: 0,
      }],
    };

    const bytes = saveCavo(project, job);
    const reopened = loadCavo(bytes);
    expect(reopened.project.scene.objects.size).toBe(1);
    const restored = reopened.project.scene.objects.get(object.id)!;
    expect(restored.name).toBe('Plate');
    expect(restored.geometry.closed).toHaveLength(1);
    expect(reopened.project.scene.canvas).toEqual(project.scene.canvas);
    expect(reopened.project.assets.get(asset.id)!.bytes).toEqual(asset.bytes);
    expect(reopened.job?.passes).toHaveLength(1);
    expect(reopened.job?.passes[0].mode).toBe('cut');
  });

  it('writes the expected archive entries', () => {
    const project = createInitialProject();
    const files = unzipSync(saveCavo(project));
    expect(Object.keys(files)).toEqual(expect.arrayContaining([
      'manifest.json',
      'scene.json',
      'agent/manifest.json',
      'thumbnails/placeholder.txt',
    ]));
    const manifest = JSON.parse(strFromU8(files['manifest.json']));
    expect(manifest.app).toBe('cavo');
    expect(manifest.formatVersion).toBe(1);
    const agent = JSON.parse(strFromU8(files['agent/manifest.json']));
    expect(agent).toEqual({ enabled: false, placeholder: true });
  });

  it('rejects foreign archives', () => {
    expect(() => loadCavo(new TextEncoder().encode('not a zip'))).toThrow();
  });

  it('keeps laser attributes through the roundtrip', () => {
    const project = createInitialProject();
    const object = createObject(geometryFromRect(0, 0, 5, 5), {
      transform: { ...DEFAULT_TRANSFORM },
      laser: { ...DEFAULT_LASER, mode: 'depth', depth: 0.4, grayscale: 70 },
    });
    project.scene.objects.set(object.id, object);
    const reopened = loadCavo(saveCavo(project));
    expect(reopened.project.scene.objects.get(object.id)!.laser).toMatchObject({ mode: 'depth', depth: 0.4, grayscale: 70 });
  });
});
