export type CanvasTheme = 'light' | 'dark';

export interface CanvasPalette {
  appBackground: number;
  plate: number;
  plateStroke: number;
  gridMajor: number;
  gridMinor: number;
  shapeFill: number;
  shapeStroke: number;
  shapeFillSelected: number;
  shapeStrokeSelected: number;
  previewCut: number;
  previewEngrave: number;
  selection: number;
  /** 辅助线（选中框、测距、画线预览）：虚线，与图形描边区分。 */
  guide: number;
}

const CSS_VARS: Record<keyof CanvasPalette, string> = {
  appBackground: '--canvas-app-bg',
  plate: '--canvas-plate',
  plateStroke: '--canvas-plate-stroke',
  gridMajor: '--canvas-grid-major',
  gridMinor: '--canvas-grid-minor',
  shapeFill: '--canvas-shape-fill',
  shapeStroke: '--canvas-shape-stroke',
  shapeFillSelected: '--canvas-shape-fill-selected',
  shapeStrokeSelected: '--canvas-shape-stroke-selected',
  previewCut: '--canvas-preview-cut',
  previewEngrave: '--canvas-preview-engrave',
  selection: '--canvas-selection',
  guide: '--canvas-guide',
};

export const CANVAS_VARS: string[] = Object.values(CSS_VARS);

const FALLBACK: Record<CanvasTheme, Record<keyof CanvasPalette, string>> = {
  dark: {
    appBackground: '#0b0d10',
    plate: '#11151b',
    plateStroke: '#2a3340',
    gridMajor: '#27303b',
    gridMinor: '#1a222c',
    shapeFill: '#58a6ff',
    shapeStroke: '#5b8fc7',
    shapeFillSelected: '#4ea1ff',
    shapeStrokeSelected: '#9bd8ff',
    previewCut: '#ff5c6c',
    previewEngrave: '#43d6ff',
    selection: '#7dd3fc',
    guide: '#e6edf3',
  },
  light: {
    appBackground: '#eef1f6',
    plate: '#ffffff',
    plateStroke: '#c3ccd8',
    gridMajor: '#d5dce5',
    gridMinor: '#e7ebf1',
    shapeFill: '#2f7fd6',
    shapeStroke: '#7fa5c9',
    shapeFillSelected: '#2f7fd6',
    shapeStrokeSelected: '#1d6fbf',
    previewCut: '#e04352',
    previewEngrave: '#0b8fb8',
    selection: '#1d6fbf',
    guide: '#4b5563',
  },
};

export function hexToNumber(value: string, fallback: number): number {
  const match = /^#?([0-9a-f]{3}|[0-9a-f]{6})$/i.exec(value.trim());
  if (!match) return fallback;
  let hex = match[1];
  if (hex.length === 3) hex = hex.split('').map((character) => character + character).join('');
  return Number.parseInt(hex, 16);
}

export function readCanvasPalette(getVar: (name: string) => string, theme: CanvasTheme): CanvasPalette {
  const palette = {} as CanvasPalette;
  for (const key of Object.keys(CSS_VARS) as Array<keyof CanvasPalette>) {
    const fallback = hexToNumber(FALLBACK[theme][key], 0);
    palette[key] = hexToNumber(getVar(CSS_VARS[key]), fallback);
  }
  return palette;
}

export function documentVarReader(): (name: string) => string {
  if (typeof document === 'undefined') return () => '';
  const style = getComputedStyle(document.documentElement);
  return (name) => style.getPropertyValue(name);
}
