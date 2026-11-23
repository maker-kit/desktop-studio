import { createHash } from 'node:crypto';
import { failure } from './tasks.mjs';
import { selectedIds } from './batch-artwork.mjs';

export function sceneOverview(raw, detail = false) {
  if (detail) return raw;
  const result = structuredClone(raw), generators = new Map();
  for (const object of result.scene.objects || []) {
    for (const key of ['d', 'outlineD', 'glyphs']) if (Object.hasOwn(object, key)) {
      const value = typeof object[key] === 'string' ? object[key] : JSON.stringify(object[key]);
      object[`${key}Summary`] = { bytes: Buffer.byteLength(value), sha256: createHash('sha256').update(value).digest('hex') }; delete object[key];
    }
  }
  for (const definition of result.scene.space3d?.definitions || []) {
    const generator = definition.extensions?.generator;
    if (generator?.params) {
      const key = `${generator.id}:${generator.version}:${JSON.stringify(generator.params)}`;
      if (!generators.has(key)) generators.set(key, { id: `design-${generators.size + 1}`, generatorId: generator.id, version: generator.version, params: generator.params });
      generator.designRef = generators.get(key).id; delete generator.params;
    }
  }
  result.designs = [...generators.values()]; return result;
}

export function frozenAuthority(scope) { return scope.authority || { selection: scope.selection || {}, view: scope.view || {} }; }
export function assertObjectScope(context, scope, id) {
  if (context.raw.scene.objects.find(o => o.id === id)?.extensions?.cavoPhotoContext) throw failure('permission_denied', '设备照片不能作为工程加工对象修改');
  const frozen = frozenAuthority(scope);
  const ids = selectedIds(frozen.selection);
  if (ids.length && !ids.includes(id)) throw failure('permission_denied', '修改超出提交时选中的对象');
  if (scope.view.mode === 'surface') {
    const binding = context.raw.scene.space3d?.surfaceBindings?.find(b => b.id === scope.selection.surfaceBindingId);
    if (!binding?.objectIds.includes(id)) throw failure('permission_denied', '修改超出当前板面');
  } else if (context.raw.scene.space3d?.nodes?.length) throw failure('permission_denied', '请先进入选中板面的二维编辑');
}

export function assertFurnitureScope(context, args, scope) {
  const frozen = frozenAuthority(scope), selected = frozen.selection.nodeId;
  if (args.action !== 'edit') {
    if (args.scope !== 'whole_project') throw failure('permission_denied', '新方案需要整工程范围');
    return;
  }
  const generator = context.raw.scene.space3d?.definitions?.map(d => d.extensions?.generator).find(g => g?.params);
  if (!generator) throw failure('unavailable', '当前工程没有可编辑的规则设计');
  if (args.scope === 'selected_part') {
    const node = context.raw.scene.space3d.nodes.find(n => n.id === args.node_id);
    if (generator.id !== 'finger-joint-box' || node?.extensions?.furnitureRole !== 'front' || args.node_id !== selected || scope.view.mode === 'surface' || !args.design)
      throw failure('permission_denied', '局部设计编辑只支持提交时选中的前板孔阵列');
    const current = { ...generator.params, kind: 'fingerJointBox' }, proposed = { ...args.design };
    const oldHoles = current.holeArrays || [], newHoles = proposed.holeArrays || []; delete current.holeArrays; delete proposed.holeArrays;
    const canonical = value => JSON.stringify(Object.fromEntries(Object.entries(value).sort(([a], [b]) => a.localeCompare(b))));
    if (canonical(current) !== canonical(proposed) || JSON.stringify(oldHoles.filter(h => h.partRole !== 'front')) !== JSON.stringify(newHoles.filter(h => h.partRole !== 'front')))
      throw failure('permission_denied', '本轮只允许修改前板孔阵列');
  } else if (args.scope !== 'whole_project' || selected || frozen.selection.objectId || frozen.view.mode === 'surface')
    throw failure('permission_denied', '修改整工程需要先清除部件或对象选择');
  if (args.design && (generator.id !== 'finger-joint-box' || args.design.id !== generator.params.id))
    throw failure('permission_denied', '更换设计身份请生成独立方案');
}
