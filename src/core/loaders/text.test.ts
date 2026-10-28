import { mkdtempSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import opentype from 'opentype.js';
import { beforeAll, describe, expect, it } from 'vitest';
import { textToFragment } from './text';
import { geometryBounds } from '../geometry';

const anyOpentype = opentype as any;

function glyphPath(offset: number) {
  const path = new anyOpentype.Path();
  path.moveTo(offset, 0);
  path.lineTo(offset, 700);
  path.lineTo(offset + 400, 700);
  path.lineTo(offset + 400, 0);
  path.close();
  return path;
}

const fontPath = join(mkdtempSync(join(tmpdir(), 'cavo-font-')), 'test.otf');

beforeAll(() => {
  const notdef = new anyOpentype.Glyph({ name: '.notdef', unicode: 0, advanceWidth: 600, path: new anyOpentype.Path() });
  const glyphA = new anyOpentype.Glyph({ name: 'A', unicode: 65, advanceWidth: 600, path: glyphPath(100) });
  const glyphB = new anyOpentype.Glyph({ name: 'B', unicode: 66, advanceWidth: 600, path: glyphPath(150) });
  const font = new anyOpentype.Font({
    familyName: 'CavoTest',
    styleName: 'Regular',
    unitsPerEm: 1000,
    ascender: 800,
    descender: -200,
    glyphs: [notdef, glyphA, glyphB],
  });
  writeFileSync(fontPath, Buffer.from(font.toArrayBuffer()));
  (globalThis as any).window = {
    cavoNative: {
      fontPaths: async () => [fontPath],
      readFile: async (path: string) => ({ path, name: 'test.otf', data: new Uint8Array(opentype as any ? require('node:fs').readFileSync(path) : []) }),
    },
  };
});

describe('text to paths', () => {
  it('attaches editable text metadata', async () => {
    const fragment = await textToFragment('A', 20);
    const object = fragment.objects[0];
    expect(object.text).toMatchObject({ content: 'A', size: 20, lineHeight: 1.2 });
    expect(object.text?.fontPath).toBe(fontPath);
    expect(object.geometry.closed.length).toBeGreaterThan(0);
  });

  it('scales the generated geometry with the font size', async () => {
    const small = (await textToFragment('A', 20)).objects[0].geometry;
    const large = (await textToFragment('A', 40)).objects[0].geometry;
    expect(geometryBounds(large).height).toBeGreaterThan(geometryBounds(small).height * 1.8);
  });

  it('offsets multiple lines by size x lineHeight', async () => {
    const single = (await textToFragment('A', 20, undefined, 1)).objects[0].geometry;
    const double = (await textToFragment('A\nB', 20, undefined, 2)).objects[0].geometry;
    const singleHeight = geometryBounds(single).height;
    const doubleHeight = geometryBounds(double).height;
    expect(doubleHeight).toBeGreaterThan(singleHeight * 1.5);
    expect((await textToFragment('A\nB', 20, undefined, 2)).objects[0].text?.lineHeight).toBe(2);
  });

  it('regenerates geometry when the content changes', async () => {
    const a = (await textToFragment('A', 20)).objects[0].geometry;
    const b = (await textToFragment('B', 20)).objects[0].geometry;
    expect(geometryBounds(b).x).not.toBe(geometryBounds(a).x);
    expect((await textToFragment('B', 20)).objects[0].text?.content).toBe('B');
  });
});
