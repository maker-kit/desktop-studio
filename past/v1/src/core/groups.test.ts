import { describe, expect, it } from 'vitest';
import { AddObjectsCommand, createObject } from './commands';
import { geometryFromRect } from './geometry';
import { expandGroups, GroupCommand, hasGroup, objectsInRect, UngroupCommand } from './groups';
import { loadCavo, saveCavo } from './project';
import { SceneStore } from './store';

const at = (x: number) => createObject(geometryFromRect(x, 0, 10, 10));

describe('groups', () => {
  it('groups, expands selection to members, ungroups and undoes', () => {
    const store = new SceneStore();
    const [a, b, c] = [at(0), at(20), at(40)];
    store.execute(new AddObjectsCommand([a, b, c]));
    store.execute(new GroupCommand([a.id, b.id]));
    expect(expandGroups(store.scene, [a.id])).toEqual([a.id, b.id]);
    expect(expandGroups(store.scene, [c.id])).toEqual([c.id]);
    expect(hasGroup(store.scene, [a.id])).toBe(true);
    expect(loadCavo(saveCavo(store.project)).project.scene.objects.get(b.id)!.groupId).toBe(store.scene.objects.get(a.id)!.groupId);

    store.execute(new UngroupCommand([b.id]));
    expect(hasGroup(store.scene, [a.id, b.id])).toBe(false);
    store.undo();
    expect(hasGroup(store.scene, [a.id])).toBe(true);
  });

  it('grouping a member with another object merges into one group', () => {
    const store = new SceneStore();
    const [a, b, c] = [at(0), at(20), at(40)];
    store.execute(new AddObjectsCommand([a, b, c]));
    store.execute(new GroupCommand([a.id, b.id]));
    store.execute(new GroupCommand([a.id, c.id]));
    expect(new Set([a, b, c].map((o) => store.scene.objects.get(o.id)!.groupId)).size).toBe(1);
  });

  it('marquee picks intersecting objects and their group members', () => {
    const store = new SceneStore();
    const [a, b, c] = [at(0), at(20), at(100)];
    store.execute(new AddObjectsCommand([a, b, c]));
    expect(objectsInRect(store.scene, { x: 5, y: 5, width: 20, height: 2 })).toEqual([a.id, b.id]);
    store.execute(new GroupCommand([a.id, c.id]));
    expect(objectsInRect(store.scene, { x: -1, y: -1, width: 2, height: 2 })).toEqual([a.id, c.id]);
    expect(objectsInRect(store.scene, { x: 300, y: 300, width: 5, height: 5 })).toEqual([]);
  });
});
