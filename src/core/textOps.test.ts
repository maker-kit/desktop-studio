import { beforeAll, describe, expect, it } from 'vitest';
import { BooleanCommand, TransformObjectsCommand, createObject } from './commands';
import { initGeometryOps } from './geometryOps';
import { loadClipperBinary } from '../clipperBinary';
import { geometryFromRect } from './geometry';
import { createInitialProject } from './store';
import { DEFAULT_TRANSFORM, type SceneObject, type TextMeta } from './types';

const transform = { ...DEFAULT_TRANSFORM };
const meta: TextMeta = { content: 'AB', fontPath: '/font.ttf', size: 36 };

function textObject(x = 0): SceneObject {
  const object = createObject(geometryFromRect(0, 0, 20, 10), { transform: { ...transform, x }, name: 'Text' });
  object.text = { ...meta };
  return object;
}

describe('text transform via TransformObjectsCommand', () => {
  it('scales and rotates a text object without touching other fields', () => {
    const project = createInitialProject();
    const object = textObject();
    project.scene.objects.set(object.id, object);

    const command = new TransformObjectsCommand([object.id], { scaleX: 2, scaleY: 1.5, rotation: 30 });
    command.apply(project);
    const after = project.scene.objects.get(object.id)!;
    expect(after.transform.scaleX).toBe(2);
    expect(after.transform.scaleY).toBe(1.5);
    expect(after.transform.rotation).toBe(30);
    // 文字元数据与几何不变，只是 transform。
    expect(after.text).toEqual(meta);

    command.invert().apply(project);
    const reverted = project.scene.objects.get(object.id)!;
    expect(reverted.transform.scaleX).toBe(1);
    expect(reverted.transform.rotation).toBe(0);
  });
});

describe('text weld via BooleanCommand union', () => {
  beforeAll(async () => {
    await initGeometryOps(loadClipperBinary());
  });

  it('welds text with another shape into a plain path (text meta dropped)', () => {
    const project = createInitialProject();
    const text = textObject(0);
    const shape = createObject(geometryFromRect(0, 0, 20, 10), { transform: { ...transform, x: 10 }, name: 'Shape' });
    project.scene.objects.set(text.id, text);
    project.scene.objects.set(shape.id, shape);

    const command = new BooleanCommand([text.id, shape.id], 'union');
    command.apply(project);

    // 原两对象被替换为一个结果对象。
    expect(project.scene.objects.has(text.id)).toBe(false);
    expect(project.scene.objects.has(shape.id)).toBe(false);
    expect(command.resultId).toBeDefined();
    const result = project.scene.objects.get(command.resultId!)!;
    // 焊接结果是普通路径，不再携带文字元数据。
    expect(result.text).toBeUndefined();
    expect(result.geometry.closed.length).toBeGreaterThan(0);

    // 一步撤销还原。
    command.invert().apply(project);
    expect(project.scene.objects.has(text.id)).toBe(true);
    expect(project.scene.objects.get(text.id)!.text).toEqual(meta);
  });
});
