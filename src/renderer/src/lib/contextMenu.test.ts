import { describe, expect, it, vi } from 'vitest';
import { buildContextItems, CONTEXT_GROUP_ORDER, type ContextActions } from './contextMenu';

function mockActions(): ContextActions {
  return {
    booleanSelection: vi.fn(),
    offsetSelection: vi.fn(),
    arrange: vi.fn(),
    deleteSelection: vi.fn(),
  };
}

function disabledMap(count: number) {
  const items = buildContextItems(count, mockActions());
  return Object.fromEntries(items.map((item) => [item.key, item.disabled]));
}

describe('buildContextItems disabled rules', () => {
  it('empty selection (n=0): everything disabled', () => {
    const map = disabledMap(0);
    for (const value of Object.values(map)) expect(value).toBe(true);
  });

  it('single selection (n=1): offset/duplicate/delete enabled, boolean/align/distribute disabled', () => {
    const map = disabledMap(1);
    expect(map['offset-out']).toBe(false);
    expect(map['offset-in']).toBe(false);
    expect(map['duplicate']).toBe(false);
    expect(map['delete']).toBe(false);
    expect(map['union']).toBe(true);
    expect(map['intersect']).toBe(true);
    expect(map['difference']).toBe(true);
    expect(map['align-left']).toBe(true);
    expect(map['distribute-x']).toBe(true);
  });

  it('two selected (n=2): boolean + align enabled, distribute still disabled', () => {
    const map = disabledMap(2);
    expect(map['union']).toBe(false);
    expect(map['intersect']).toBe(false);
    expect(map['difference']).toBe(false);
    expect(map['align-left']).toBe(false);
    expect(map['align-center-y']).toBe(false);
    expect(map['distribute-x']).toBe(true);
    expect(map['distribute-y']).toBe(true);
  });

  it('three selected (n=3): distribute enabled', () => {
    const map = disabledMap(3);
    expect(map['distribute-x']).toBe(false);
    expect(map['distribute-y']).toBe(false);
  });

  it('exposes all three groups in order', () => {
    const items = buildContextItems(3, mockActions());
    const groups = [...new Set(items.map((item) => item.group))];
    expect(groups).toEqual(CONTEXT_GROUP_ORDER);
  });
});

describe('buildContextItems run wiring', () => {
  it('each item calls the matching action with the right argument', () => {
    const actions = mockActions();
    const items = buildContextItems(3, actions);
    const run = (key: string) => items.find((item) => item.key === key)!.run();

    run('union');
    run('intersect');
    run('difference');
    expect(actions.booleanSelection).toHaveBeenCalledWith('union');
    expect(actions.booleanSelection).toHaveBeenCalledWith('intersect');
    expect(actions.booleanSelection).toHaveBeenCalledWith('difference');

    run('offset-out');
    run('offset-in');
    expect(actions.offsetSelection).toHaveBeenCalledWith(1);
    expect(actions.offsetSelection).toHaveBeenCalledWith(-1);

    run('duplicate');
    run('align-left');
    run('align-center-x');
    run('align-right');
    run('align-top');
    run('align-center-y');
    run('align-bottom');
    run('distribute-x');
    run('distribute-y');
    expect(actions.arrange).toHaveBeenCalledWith('duplicate');
    expect(actions.arrange).toHaveBeenCalledWith('left');
    expect(actions.arrange).toHaveBeenCalledWith('center-x');
    expect(actions.arrange).toHaveBeenCalledWith('right');
    expect(actions.arrange).toHaveBeenCalledWith('top');
    expect(actions.arrange).toHaveBeenCalledWith('center-y');
    expect(actions.arrange).toHaveBeenCalledWith('bottom');
    expect(actions.arrange).toHaveBeenCalledWith('distribute-x');
    expect(actions.arrange).toHaveBeenCalledWith('distribute-y');

    run('delete');
    expect(actions.deleteSelection).toHaveBeenCalledTimes(1);
  });
});

describe('buildContextItems text editing', () => {
  it('offers "edit text" only for a single text selection and wires it', () => {
    const actions = { ...mockActions(), editText: vi.fn() };
    expect(buildContextItems(1, actions).some((item) => item.key === 'edit-text')).toBe(false);
    const items = buildContextItems(1, actions, { canEditText: true });
    expect(items[0].key).toBe('edit-text');
    items[0].run();
    expect(actions.editText).toHaveBeenCalled();
  });
});

describe('buildContextItems grouping', () => {
  it('group needs 2+, ungroup needs a group in the selection', () => {
    const actions = { ...mockActions(), group: vi.fn(), ungroup: vi.fn() };
    const state = (n: number, hasGroup: boolean) =>
      Object.fromEntries(buildContextItems(n, actions, { hasGroup }).filter((i) => i.key === 'group' || i.key === 'ungroup').map((i) => [i.key, i.disabled]));
    expect(state(1, false)).toEqual({ group: true, ungroup: true });
    expect(state(2, false)).toEqual({ group: false, ungroup: true });
    expect(state(2, true)).toEqual({ group: false, ungroup: false });
  });
});
