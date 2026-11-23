import { failure } from './tasks.mjs';

export const canvasFrame = (low, high, bottom) => [1, 0, 0, 0, 0, -1, 0, 0, 0, 0, bottom ? -1 : 1, 0, low[0], high[1], bottom ? low[2] : high[2], 1];

export function surfaceTarget(scene, nodeId) {
  const node = scene.space3d?.nodes.find(node => node.id === nodeId);
  const definition = scene.space3d?.definitions.find(value => value.id === node?.definitionId);
  const generator = definition?.extensions?.generator;
  const role = node?.extensions?.furnitureRole || generator?.role;
  const editable = definition?.kind === 'mesh' && ((generator?.id === 'finger-joint-box' && ['front', 'lid'].includes(role)) ||
    (generator?.id === 'single-sheet-table' && role === 'top'));
  if (!editable) throw failure('invalid_arguments', '请选择盒前板、活动盖或桌面', {
    editable_surfaces: editableTargets(scene), node_id: nodeId,
  });
  const low = definition.boundsMm?.min, high = definition.boundsMm?.max;
  if (!low || !high || low.some((n, i) => !Number.isFinite(n) || !Number.isFinite(high[i]) || high[i] <= n)) {
    throw failure('unavailable', '板件缺少有效的毫米边界');
  }
  const surface = generator.id === 'finger-joint-box' && role === 'front' ? 'bottom' : 'top';
  const existing = scene.space3d.surfaceBindings?.find(binding => binding.surface === surface &&
    (binding.scope === 'definition' ? binding.definitionId === definition.id : binding.nodeId === nodeId));
  const id = existing?.id || `surface-${nodeId}-${surface}`;
  return { id, nodeId, name: node.name, role, binding: existing || {
    scope: 'instance', nodeId, surface, planeToDefinition: canvasFrame(low, high, surface === 'bottom'),
    boundsMm: { min: [0, 0], max: [high[0] - low[0], high[1] - low[1]] }, objectIds: [], applyToAllInstances: false,
  } };
}

export function editableTargets(scene) {
  return (scene.space3d?.nodes || []).flatMap(node => {
    const definition = scene.space3d.definitions.find(value => value.id === node.definitionId);
    const generator = definition?.extensions?.generator;
    const role = node.extensions?.furnitureRole || generator?.role;
    return ((generator?.id === 'finger-joint-box' && ['front', 'lid'].includes(role)) ||
      (generator?.id === 'single-sheet-table' && role === 'top')) ? [{ node_id: node.id, name: node.name, role }] : [];
  });
}

export function legacySurfaceEdits(scene) {
  const edits = [];
  for (const binding of scene.space3d?.surfaceBindings || []) {
    const node = scene.space3d.nodes.find(value => value.id === binding.nodeId);
    const definition = scene.space3d.definitions.find(value => value.id === (binding.scope === 'definition' ? binding.definitionId : node?.definitionId));
    const generator = definition?.extensions?.generator;
    const role = generator?.role || node?.extensions?.furnitureRole;
    if (generator?.version !== '1' || !((generator.id === 'finger-joint-box' && ['front', 'lid'].includes(role)) ||
      (generator.id === 'single-sheet-table' && role === 'top'))) continue;
    const low = definition.boundsMm?.min, high = definition.boundsMm?.max;
    if (!low || !high) continue;
    const bottom = binding.surface === 'bottom';
    if (bottom !== (generator.id === 'finger-joint-box' && role === 'front')) continue;
    const legacy = bottom ? [-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, high[0], low[1], low[2], 1]
      : [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, low[0], low[1], high[2], 1];
    if (JSON.stringify(binding.planeToDefinition) !== JSON.stringify(legacy)) continue;
    const { id, ...value } = binding;
    edits.push({ kind: 'setSurfaceBinding', id, binding: { ...value, planeToDefinition: canvasFrame(low, high, bottom) } });
  }
  return edits;
}

export function objectCreationEdits(object, surface) {
  const edits = [{ kind: 'addObject', object }];
  if (surface) {
    const { id, ...binding } = surface.binding;
    edits.push({ kind: 'setSurfaceBinding', id: surface.id, binding: { ...binding, objectIds: [...binding.objectIds, object.id] } });
  }
  return edits;
}
