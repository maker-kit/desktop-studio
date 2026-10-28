import { unzipSync, strFromU8, strToU8, zipSync } from 'fflate';
import { describe, expect, it } from 'vitest';
import { addAsset } from './assets';
import { createObject } from './commands';
import { geometryFromRect } from './geometry';
import { FORMAT_VERSION, loadCavo, saveCavo } from './project';
import { resolvedLaser } from './commands';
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
    expect(manifest.formatVersion).toBe(FORMAT_VERSION);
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

describe('v1 project compatibility', () => {
  function v1Archive(): Uint8Array {
    const legacyAttr = { mode: 'cut', power: 55, speed: 800, repeat: 1 };
    const manifest = {
      app: 'cavo',
      formatVersion: 1,
      createdAt: '2026-01-01T00:00:00.000Z',
      canvas: { width: 400, height: 400, unit: 'mm', mode: '2D', background: '#11151b' },
      assets: [],
    };
    const scene = {
      canvas: { width: 400, height: 400, unit: 'mm', mode: '2D', background: '#11151b' },
      layers: [{ id: 'layer_1', name: 'Laser · C01', visible: true, locked: false }],
      objects: [{
        id: 'obj_legacy',
        layerId: 'layer_1',
        name: 'Legacy',
        transform: { x: 0, y: 0, scaleX: 1, scaleY: 1, rotation: 0 },
        geometry: { closed: [{ contour: [{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 10 }], holes: [] }], open: [], unit: 'mm', origin: { x: 0, y: 0 } },
        laser: legacyAttr,
      }],
    };
    return zipSync({
      'manifest.json': strToU8(JSON.stringify(manifest)),
      'scene.json': strToU8(JSON.stringify(scene)),
    });
  }

  it('opens a v1 archive without losing objects', () => {
    const reopened = loadCavo(v1Archive());
    expect(reopened.project.scene.objects.size).toBe(1);
    const object = reopened.project.scene.objects.get('obj_legacy')!;
    expect(object.name).toBe('Legacy');
    expect(object.laser).toEqual({ mode: 'cut', power: 55, speed: 800, repeat: 1 });
  });

  it('fills v2 defaults through resolvedLaser for legacy attributes', () => {
    const reopened = loadCavo(v1Archive());
    const object = reopened.project.scene.objects.get('obj_legacy')!;
    const resolved = resolvedLaser(reopened.project, object);
    expect(resolved.power).toBe(55);
    expect(resolved.kerf).toBe(0);
    expect(resolved.zOffset).toBe(0);
    expect(resolved.airAssist).toBe(true);
    expect(resolved.scanMode).toBe('bi');
    expect(resolved.overcut).toBe(0);
    expect(resolved.resumeFromBreak).toBe(false);
  });

  it('rejects archives from a newer format version', () => {
    const files = unzipSync(v1Archive());
    const manifest = JSON.parse(strFromU8(files['manifest.json']));
    manifest.formatVersion = FORMAT_VERSION + 1;
    const newer = zipSync({ ...files, 'manifest.json': strToU8(JSON.stringify(manifest)) });
    expect(() => loadCavo(newer)).toThrow();
  });

  it('roundtrips text metadata', () => {
    const project = createInitialProject();
    const object = createObject(geometryFromRect(0, 0, 5, 5), {
      transform: { ...DEFAULT_TRANSFORM },
      name: 'Hello',
    });
    object.text = { content: 'Hello', fontPath: '/fonts/test.ttf', size: 24, lineHeight: 1.4 };
    project.scene.objects.set(object.id, object);
    const reopened = loadCavo(saveCavo(project));
    expect(reopened.project.scene.objects.get(object.id)!.text).toEqual(object.text);
  });
});
