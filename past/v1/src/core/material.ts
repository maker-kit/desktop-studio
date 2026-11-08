import type { LaserAttr, LaserMode } from './types';

export interface MaterialPreset {
  id: string;
  /** i18n key, resolved by the shell. */
  name: string;
  thickness?: number;
  params: Partial<Record<LaserMode, Partial<LaserAttr>>>;
}

export const UNKNOWN_MATERIAL_ID = 'unknown';

export const MATERIAL_PRESETS: MaterialPreset[] = [
  {
    id: 'plywood-3',
    name: 'materials.plywood3',
    thickness: 3,
    params: {
      cut: { power: 60, speed: 600, repeat: 1, kerf: 0.15, overcut: 0.5 },
      'engrave-line': { power: 25, speed: 1500, repeat: 1, grayscale: 100 },
      engrave: { power: 35, speed: 1800, repeat: 1, grayscale: 100, scanMode: 'bi' },
      depth: { power: 45, speed: 900, repeat: 1, grayscale: 100, depth: 1 },
    },
  },
  {
    id: 'acrylic-3',
    name: 'materials.acrylic3',
    thickness: 3,
    params: {
      cut: { power: 70, speed: 500, repeat: 1, kerf: 0.1, overcut: 0.3 },
      'engrave-line': { power: 22, speed: 1800, repeat: 1, grayscale: 100 },
      engrave: { power: 30, speed: 2000, repeat: 1, grayscale: 100, scanMode: 'bi' },
      depth: { power: 40, speed: 1100, repeat: 1, grayscale: 100, depth: 0.6 },
    },
  },
  {
    id: 'leather-2',
    name: 'materials.leather2',
    thickness: 2,
    params: {
      cut: { power: 35, speed: 900, repeat: 1, kerf: 0.05, overcut: 0.2 },
      'engrave-line': { power: 18, speed: 2200, repeat: 1, grayscale: 100 },
      engrave: { power: 20, speed: 2200, repeat: 1, grayscale: 100, scanMode: 'bi' },
      depth: { power: 25, speed: 1200, repeat: 1, grayscale: 100, depth: 0.4 },
    },
  },
  {
    id: 'cardboard-3',
    name: 'materials.cardboard3',
    thickness: 3,
    params: {
      cut: { power: 45, speed: 800, repeat: 1, kerf: 0.1, overcut: 0.4 },
      'engrave-line': { power: 20, speed: 2000, repeat: 1, grayscale: 100 },
      engrave: { power: 25, speed: 2500, repeat: 1, grayscale: 100, scanMode: 'bi' },
      depth: { power: 30, speed: 1000, repeat: 1, grayscale: 100, depth: 0.8 },
    },
  },
  {
    id: 'pine-3',
    name: 'materials.pine3',
    thickness: 3,
    params: {
      cut: { power: 80, speed: 400, repeat: 1, kerf: 0.2, overcut: 0.6 },
      'engrave-line': { power: 30, speed: 1400, repeat: 1, grayscale: 100 },
      engrave: { power: 40, speed: 1600, repeat: 1, grayscale: 100, scanMode: 'bi' },
      depth: { power: 50, speed: 800, repeat: 1, grayscale: 100, depth: 1.2 },
    },
  },
  {
    id: UNKNOWN_MATERIAL_ID,
    name: 'materials.unknown',
    params: {},
  },
];

export function materialById(id: string | null | undefined): MaterialPreset | undefined {
  if (!id) return undefined;
  return MATERIAL_PRESETS.find((preset) => preset.id === id);
}

/**
 * Merges the recommended values for `mode` on top of a complete attribute set.
 * The caller keeps the result complete: it is fed to SetLaserAttrCommand,
 * which replaces the whole LaserAttr.
 */
export function applyMaterial(base: LaserAttr, preset: MaterialPreset, mode: LaserMode = base.mode): LaserAttr {
  const recommended = preset.params[mode];
  if (!recommended) return { ...base, mode };
  return { ...base, ...recommended, mode };
}
