import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { CANVAS_VARS, hexToNumber, readCanvasPalette } from './palette';

function luminance(color: number): number {
  const red = (color >> 16) & 0xff;
  const green = (color >> 8) & 0xff;
  const blue = color & 0xff;
  return (0.2126 * red + 0.7152 * green + 0.0722 * blue) / 255;
}

const css = readFileSync(new URL('../styles.css', import.meta.url), 'utf8');

describe('theme variables in CSS', () => {
  it('defines both theme sets', () => {
    expect(css).toContain(":root[data-theme='dark']");
    expect(css).toContain(":root[data-theme='light']");
  });

  it('defines every canvas token in both themes', () => {
    for (const name of CANVAS_VARS) {
      const occurrences = css.split(name).length - 1;
      expect(occurrences, `${name} should appear in dark and light`).toBeGreaterThanOrEqual(2);
    }
  });
});

describe('canvas palette', () => {
  it('reads colors from CSS variables', () => {
    const palette = readCanvasPalette(() => '#123456', 'dark');
    expect(palette.appBackground).toBe(0x123456);
    expect(palette.plate).toBe(0x123456);
    expect(palette.selection).toBe(0x123456);
  });

  it('falls back to theme defaults when variables are missing', () => {
    const light = readCanvasPalette(() => '', 'light');
    const dark = readCanvasPalette(() => '', 'dark');
    expect(luminance(light.plate)).toBeGreaterThan(0.9);
    expect(luminance(dark.plate)).toBeLessThan(0.2);
    expect(luminance(light.appBackground)).toBeGreaterThan(luminance(dark.appBackground));
    expect(luminance(light.gridMajor)).toBeGreaterThan(luminance(dark.gridMajor));
  });

  it('parses hex colors', () => {
    expect(hexToNumber('#ffffff', 0)).toBe(0xffffff);
    expect(hexToNumber('#abc', 0)).toBe(0xaabbcc);
    expect(hexToNumber('123456', 0)).toBe(0x123456);
    expect(hexToNumber('nope', 0x999999)).toBe(0x999999);
  });
});
