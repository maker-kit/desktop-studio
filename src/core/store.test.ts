import { describe, expect, it } from 'vitest';
import { AddObjectsCommand, TranslateObjectsCommand, createObject } from './commands';
import { geometryFromRect } from './geometry';
import { SceneStore } from './store';
import { DEFAULT_TRANSFORM } from './types';

function storeWithObject() {
  const store = new SceneStore();
  const object = createObject(geometryFromRect(0, 0, 10, 10), { transform: { ...DEFAULT_TRANSFORM } });
  store.execute(new AddObjectsCommand([object]));
  return { store, object };
}

describe('SceneStore undo/redo', () => {
  it('undoes and redoes an add command', () => {
    const { store } = storeWithObject();
    expect(store.scene.objects.size).toBe(1);
    expect(store.canUndo()).toBe(true);
    expect(store.canRedo()).toBe(false);

    expect(store.undo()).toBe(true);
    expect(store.scene.objects.size).toBe(0);
    expect(store.canRedo()).toBe(true);

    expect(store.redo()).toBe(true);
    expect(store.scene.objects.size).toBe(1);
  });

  it('restores transforms when undoing a move', () => {
    const { store, object } = storeWithObject();
    store.execute(new TranslateObjectsCommand([object.id], 30, -12));
    expect(store.scene.objects.get(object.id)!.transform.x).toBe(30);
    expect(store.scene.objects.get(object.id)!.transform.y).toBe(-12);

    store.undo();
    expect(store.scene.objects.get(object.id)!.transform.x).toBe(0);
    expect(store.scene.objects.get(object.id)!.transform.y).toBe(0);

    store.redo();
    expect(store.scene.objects.get(object.id)!.transform.x).toBe(30);
  });

  it('clears the redo stack after a new command', () => {
    const { store, object } = storeWithObject();
    store.undo();
    expect(store.canRedo()).toBe(true);
    store.execute(new TranslateObjectsCommand([object.id], 1, 1));
    expect(store.canRedo()).toBe(false);
  });

  it('notifies subscribers', () => {
    const store = new SceneStore();
    let calls = 0;
    const unsubscribe = store.subscribe(() => { calls += 1; });
    store.execute(new AddObjectsCommand([createObject(geometryFromRect(0, 0, 5, 5))]));
    expect(calls).toBe(1);
    unsubscribe();
    store.undo();
    expect(calls).toBe(1);
  });
});

describe('C3 dirty tracking', () => {
  it('is clean after load, dirty after an edit, clean again after save or undo to the save point', () => {
    const store = new SceneStore();
    expect(store.isDirty()).toBe(false);
    store.execute(new AddObjectsCommand([createObject(geometryFromRect(0, 0, 1, 1))]));
    expect(store.isDirty()).toBe(true);
    store.markSaved();
    expect(store.isDirty()).toBe(false);
    store.execute(new AddObjectsCommand([createObject(geometryFromRect(0, 0, 2, 2))]));
    expect(store.isDirty()).toBe(true);
    store.undo();
    expect(store.isDirty()).toBe(false);
    store.loadProject(store.project);
    expect(store.isDirty()).toBe(false);
  });
});
