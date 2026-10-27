import { describe, expect, it } from 'vitest';
import { parseSvg, parsePathData } from './svg';
import { parseDxf } from './dxf';
import { formatFromName } from './common';

describe('SVG import', () => {
  it('converts rect/circle/group into scene objects', () => {
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="40" height="20">
      <rect x="0" y="0" width="10" height="10"/>
      <circle cx="25" cy="10" r="5"/>
      <g transform="translate(30,0)"><rect width="5" height="5"/></g>
    </svg>`;
    const fragment = parseSvg(svg, 'sample.svg');
    expect(fragment.objects).toHaveLength(3);
    expect(fragment.objects.every((object) => object.geometry.closed.length > 0)).toBe(true);
  });

  it('parses path data into closed and open parts', () => {
    const closed = parsePathData('M0 0 L10 0 L10 10 Z');
    expect(closed).toHaveLength(1);
    expect(closed[0].closed).toBe(true);
    expect(closed[0].points.length).toBeGreaterThanOrEqual(4);

    const open = parsePathData('M0 0 C 5 5 10 5 15 0');
    expect(open).toHaveLength(1);
    expect(open[0].closed).toBe(false);
    expect(open[0].points.length).toBeGreaterThan(2);
  });

  it('applies transform attributes', () => {
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100">
      <rect x="0" y="0" width="10" height="10" transform="translate(20,30)"/>
    </svg>`;
    const fragment = parseSvg(svg, 'translated.svg');
    expect(fragment.objects).toHaveLength(1);
  });
});

describe('DXF import', () => {
  it('converts LINE and CIRCLE entities', () => {
    const dxf = [
      '0', 'SECTION', '2', 'ENTITIES',
      '0', 'LINE', '8', '0', '10', '0', '20', '0', '11', '10', '21', '10',
      '0', 'CIRCLE', '8', '0', '10', '20', '20', '20', '40', '5',
      '0', 'ENDSEC', '0', 'EOF',
    ].join('\n');
    const fragment = parseDxf(dxf, 'sample.dxf');
    expect(fragment.objects).toHaveLength(2);
    expect(fragment.objects.some((object) => object.geometry.open.length > 0)).toBe(true);
    expect(fragment.objects.some((object) => object.geometry.closed.length > 0)).toBe(true);
  });
});

describe('formatFromName', () => {
  it('maps extensions to import formats', () => {
    expect(formatFromName('a.SVG')).toBe('svg');
    expect(formatFromName('a.dxf')).toBe('dxf');
    expect(formatFromName('a.png')).toBe('bitmap');
    expect(formatFromName('a.cavo')).toBe('cavo');
    expect(formatFromName('a.txt')).toBe('unknown');
  });
});
