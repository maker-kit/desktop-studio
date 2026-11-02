import { describe, expect, it } from 'vitest';
import { createObject } from '../../../core/commands';
import { geometryFromRect } from '../../../core/geometry';
import { itemsFor, selectionKind } from './contextToolbarConfig';

const shape = () => createObject(geometryFromRect(0, 0, 1, 1));

describe('context toolbar config (R7)', () => {
  it('derives the selection kind from object metadata', () => {
    const text = { ...shape(), text: { content: 'A', fontPath: '/f.ttf', size: 10 } };
    const bitmap = { ...shape(), sourceAssetId: 'asset_1' };
    expect(selectionKind([shape()])).toBe('path');
    expect(selectionKind([text])).toBe('text');
    expect(selectionKind([bitmap])).toBe('bitmap');
    expect(selectionKind([shape(), text])).toBe('multi');
  });

  it('switches command sets by kind and keeps unimplemented image tools disabled', () => {
    expect(itemsFor('text').map((item) => item.key)).toContain('edit-text');
    expect(itemsFor('path').map((item) => item.key)).not.toContain('edit-text');
    expect(itemsFor('multi').map((item) => item.key)).toContain('weld');
    const bitmap = itemsFor('bitmap');
    expect(bitmap.find((item) => item.key === 'adjust')?.disabled).toBeUndefined();
    expect(bitmap.filter((item) => item.disabled).map((item) => item.key)).toEqual(['cutout', 'crop', 'mask', 'trace', 'ai']);
  });
});
