import { describe, expect, it } from 'vitest';
import { applyMaterial, MATERIAL_PRESETS, materialById, UNKNOWN_MATERIAL_ID } from './material';
import { DEFAULT_LASER } from './types';

describe('material presets', () => {
  it('ships a small built-in table with an unknown placeholder', () => {
    expect(MATERIAL_PRESETS.length).toBeGreaterThanOrEqual(5);
    expect(MATERIAL_PRESETS.length).toBeLessThanOrEqual(6);
    expect(materialById(UNKNOWN_MATERIAL_ID)).toBeDefined();
    for (const preset of MATERIAL_PRESETS) {
      expect(preset.name.startsWith('materials.')).toBe(true);
    }
  });

  it('fills the recommended values for the requested mode', () => {
    const plywood = materialById('plywood-3')!;
    const attr = applyMaterial(DEFAULT_LASER, plywood, 'cut');
    expect(attr.mode).toBe('cut');
    expect(attr.power).toBe(60);
    expect(attr.speed).toBe(600);
    expect(attr.kerf).toBe(0.15);
    expect(attr.overcut).toBe(0.5);
  });

  it('returns a complete LaserAttr even when the base was partial', () => {
    const acrylic = materialById('acrylic-3')!;
    const attr = applyMaterial({ ...DEFAULT_LASER, airAssist: false, zOffset: 0.4 }, acrylic, 'engrave');
    expect(attr.mode).toBe('engrave');
    expect(attr.scanMode).toBe('bi');
    expect(attr.airAssist).toBe(false);
    expect(attr.zOffset).toBe(0.4);
    expect(attr.speed).toBe(2000);
  });

  it('leaves attributes untouched for the unknown material', () => {
    const unknown = materialById(UNKNOWN_MATERIAL_ID)!;
    const before = { ...DEFAULT_LASER, power: 33 };
    expect(applyMaterial(before, unknown, 'cut')).toEqual({ ...before, mode: 'cut' });
  });
});
