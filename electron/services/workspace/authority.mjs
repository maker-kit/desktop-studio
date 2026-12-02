import { createHash } from 'node:crypto';
import { isDeepStrictEqual } from 'node:util';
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

export function furnitureDirectory(furniture) {
  return (furniture?.requestSelectors || []).map(({ id, field, kind }) => ({
    label: id.replaceAll('-', ' '),
    query: { furniture_schema: kind || field },
    input: kind ? { [field]: { kind } } : { [field]: {} }
  }));
}

export function furnitureSchema(capabilities, family, property) {
  const furniture = capabilities.scene3d?.parametricFurniture;
  const fields = furniture?.requestSchema?.properties;
  if (!fields) throw failure('unavailable', '当前 SDK 缺少家具生成输入契约，请更新 SDK');
  const selector = furniture.requestSelectors?.find(item => (item.kind || item.field) === family);
  const field = selector && fields[selector.field];
  const variant = selector?.kind ? field?.oneOf?.find(item => item.properties?.kind?.const === selector.kind) : field;
  const schema = property === undefined ? variant
    : typeof property === 'string' && Object.hasOwn(variant?.properties || {}, property) && variant.properties[property];
  if (!schema) throw failure('invalid_arguments', '未找到指定的家具类型或参数，请使用目录中的 query 查询 SDK 参数',
    { furniture_generators: furnitureDirectory(furniture) });
  return structuredClone(schema);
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

export function furnitureToolRequest(context, args, scope, capabilities) {
  const selectors = capabilities.scene3d?.parametricFurniture?.requestSelectors;
  if (!selectors?.length) throw failure('unavailable', '当前 SDK 缺少家具生成输入契约，请更新 SDK');
  if (!Number.isSafeInteger(args.expected_revision)) throw failure('invalid_arguments', '家具工具需要 expected_revision');
  if (args.action !== undefined && !['proposal', 'edit'].includes(args.action))
    throw failure('invalid_arguments', '家具工具 action 必须为 proposal 或 edit');
  const fields = [...new Set(selectors.map(selector => selector.field))];
  const requested = fields.filter(field => Object.hasOwn(args, field));
  if (requested.length !== 1) throw failure('invalid_arguments', `请按 SDK 契约提供且仅提供一项家具输入（${fields.join(' / ')}）`);
  const [field] = requested;
  const payload = args[field];
  if (payload === null || typeof payload !== 'object' || Array.isArray(payload))
    throw failure('invalid_arguments', `家具输入 ${field} 必须为对象`);
  const selector = selectors.find(candidate => candidate.field === field && (!candidate.kind || candidate.kind === payload.kind));
  if (!selector) throw failure('invalid_arguments', '未知或缺少家具设计类型，请使用 SDK 契约中的 kind');
  const allowed = new Set([...fields, 'scope', 'action', 'node_id', 'expected_revision']);
  const unknown = Object.keys(args).find(key => !allowed.has(key));
  if (unknown) throw failure('invalid_arguments', `未知家具工具字段 ${unknown}`);

  const frozen = frozenAuthority(scope), selected = frozen.selection.nodeId;
  if (args.action !== 'edit') {
    if (args.scope !== 'whole_project') throw failure('permission_denied', '新方案需要整工程范围');
    return { [field]: payload };
  }
  const generator = context.raw.scene.space3d?.definitions?.map(d => d.extensions?.generator).find(g => g?.params);
  if (!generator) throw failure('unavailable', '当前工程没有可编辑的参数化家具');
  if (selector.id !== generator.id || selector.version !== generator.version ||
      (selector.kind && payload.id !== generator.params.id))
    throw failure('permission_denied', '更换家具生成器或设计身份需要生成独立方案');
  if (args.scope === 'selected_part') {
    const node = context.raw.scene.space3d.nodes.find(n => n.id === args.node_id);
    if (generator.id !== 'finger-joint-box' || node?.extensions?.furnitureRole !== 'front' || args.node_id !== selected || scope.view.mode === 'surface' || !args.design)
      throw failure('permission_denied', '局部设计编辑只支持提交时选中的前板孔阵列');
    const { holeArrays: oldHoles = [], ...current } = { ...generator.params, kind: selector.kind };
    const { holeArrays: newHoles = [], ...proposed } = payload;
    if (!Array.isArray(newHoles) || newHoles.some(h => !h || typeof h !== 'object'))
      throw failure('invalid_arguments', '板件孔阵列需要对象数组');
    const outsideFront = holes => holes.filter(h => h.partRole !== 'front');
    if (!isDeepStrictEqual(current, proposed) || !isDeepStrictEqual(outsideFront(oldHoles), outsideFront(newHoles)))
      throw failure('permission_denied', '本轮只允许修改前板孔阵列');
  } else if (args.scope !== 'whole_project' || selected || frozen.selection.objectId || frozen.view.mode === 'surface')
    throw failure('permission_denied', '修改整工程需要先清除部件或对象选择');
  return { [field]: selector.kind ? payload : { ...generator.params, ...payload } };
}
