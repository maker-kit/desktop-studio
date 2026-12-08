import { createHash } from 'node:crypto';
import { sceneNodes, transform } from '../../renderer/geometry.mjs';
import { failure } from '../workspace/tasks.mjs';

// FDM print facts live in the SDK project as definition-less nodes whose
// extensions carry the slots and part assignments. The SDK has no edit for node
// extensions and only deletes a node in a transaction of its own, so each change
// adds the next numbered node and the highest number is current; undo of that
// one checkpoint restores the previous setup.
export const SETUP_NODE = 'cavo-fdm-setup';
// Schema key under which the assistant reads the print-model grammar.
export const printModelKind = 'printModel';
const sequence = node => node.id.startsWith(`${SETUP_NODE}-`) && node.extensions?.[KEY] ? Number(node.id.slice(SETUP_NODE.length + 1)) : NaN;
export const setupNode = scene => (scene?.space3d?.nodes || []).filter(node => Number.isSafeInteger(sequence(node))).sort((a, b) => sequence(b) - sequence(a))[0];
const KEY = 'cavoFdm';
const colour = value => /^#[0-9A-Fa-f]{6}$/.test(value || '') ? value.toUpperCase() : null;

export function printableParts(scene) {
  return sceneNodes(scene?.space3d).filter(node => node.definition.kind === 'mesh' && !node.definition.extensions?.generator).map(node => {
    const { min, max } = node.definition.boundsMm, corners = Array.from({ length: 8 }, (_, i) =>
      transform(node.world, [i & 1 ? max[0] : min[0], i & 2 ? max[1] : min[1], i & 4 ? max[2] : min[2]]));
    return { nodeId: node.id, name: node.name || node.definition.name || '部件', assetHash: node.definition.assetHash, world: node.world,
      boundsMm: { min: [0, 1, 2].map(a => Math.min(...corners.map(c => c[a]))), max: [0, 1, 2].map(a => Math.max(...corners.map(c => c[a]))) } };
  });
}

export function defaultAssignments(parts, defaultSlots) {
  const slots = defaultSlots.map(slot => ({ ...slot }));
  const colors = [...new Set(parts.map(part => colour(part.color)).filter(Boolean))].sort();
  const assignments = new Map();
  const occupied = new Set();
  for (const color of colors) {
    const index = slots.findIndex(slot => colour(slot.color) === color);
    if (index < 0) continue;
    assignments.set(color, index);
    occupied.add(index);
  }
  for (const color of colors) {
    if (assignments.has(color)) continue;
    const index = slots.findIndex((_, index) => !occupied.has(index));
    if (index < 0) break;
    assignments.set(color, index);
    occupied.add(index);
    slots[index].color = color;
  }
  return { slots, parts: parts.map(part => {
    const color = colour(part.color);
    return { ...part, color, slot: color ? assignments.get(color) ?? null : 0 };
  }) };
}

export function readSetup(scene, config) {
  const node = setupNode(scene), saved = node?.extensions[KEY];
  const materials = new Set(config.materials.map(material => material.id));
  const slots = config.slots.map((slot, index) => {
    const stored = saved?.slots?.[index];
    return { material: stored && (stored.material === null || materials.has(stored.material)) ? stored.material : slot.material, color: colour(stored?.color) || slot.color };
  });
  const parts = printableParts(scene).map(part => {
    const stored = saved?.parts?.[part.nodeId];
    return { ...part, color: colour(stored?.color), slot: Number.isInteger(stored?.slot) && stored.slot >= 0 && stored.slot < slots.length ? stored.slot : null };
  });
  // Older generators wrote all-null placeholders in setup 1. Any manual
  // edit writes a later setup node, even when the user clears both slots.
  if (node?.id === `${SETUP_NODE}-1` && saved.schemaVersion === 1
    && saved.source?.kind === 'cavo-fdm-solids-v1'
    && saved.slots?.length === config.slots.length
    && config.slots.every((slot, index) => saved.slots[index]?.material === slot.material
      && colour(saved.slots[index]?.color) === colour(slot.color))
    && parts.length > 0 && Object.keys(saved.parts || {}).length === parts.length
    && parts.every(part => saved.parts[part.nodeId]?.slot === null
      && part.color && slots.some(slot => slot.material && colour(slot.color) === part.color))) {
    return { ...defaultAssignments(parts, slots), source: saved.source, stored: true };
  }
  // A single-part model with no stored assignment has nothing to map; it prints with slot 1.
  if (!saved && parts.length === 1) parts[0].slot = 0;
  return { slots, parts, vase: saved?.vase === true, source: saved?.source || null, stored: Boolean(saved) };
}

export function setupEdits(scene, { slots, parts, source, vase }) {
  const latest = setupNode(scene), node = { id: `${SETUP_NODE}-${latest ? sequence(latest) + 1 : 1}`, name: 'FDM 打印设置', parentId: null, definitionId: null, localTransform: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1],
    extensions: { [KEY]: { schemaVersion: 1, ...(vase ? { vase: true } : {}), slots: slots.map(slot => ({ material: slot.material, color: slot.color })),
      parts: Object.fromEntries(parts.map(part => [part.nodeId, { ...(part.color ? { color: part.color } : {}), slot: part.slot }])), ...(source ? { source } : {}) } } };
  return [{ kind: 'add3dNode', node }];
}

export function updateSetup(context, config, args) {
  const current = readSetup(context.raw.scene, config), materials = new Set(config.materials.map(material => material.id));
  const slots = current.slots.map((slot, index) => {
    const next = args.slots?.[index]; if (!next) return slot;
    if (next.material !== null && !materials.has(next.material)) throw failure('invalid_arguments', '耗材类型无效');
    if (!colour(next.color)) throw failure('invalid_arguments', '耗材颜色应为 #RRGGBB');
    return { material: next.material, color: colour(next.color) };
  });
  const parts = current.parts.map(part => {
    if (!Object.hasOwn(args.parts || {}, part.nodeId)) return part;
    const slot = args.parts[part.nodeId];
    if (slot !== null && !(Number.isInteger(slot) && slot >= 0 && slot < slots.length)) throw failure('invalid_arguments', '耗材槽无效');
    return { ...part, slot };
  });
  if (Object.hasOwn(args, 'vase') && typeof args.vase !== 'boolean') throw failure('invalid_arguments', '花瓶模式设置无效');
  return context.apply(setupEdits(context.raw.scene, { slots, parts, source: current.source, vase: args.vase ?? current.vase }));
}

// Rests the model on the bed and centres its footprint on the given bed point.
export function place(context, config, args) {
  const parts = printableParts(context.raw.scene);
  if (!parts.length) throw failure('unavailable', '工程中没有可打印的模型');
  const [x, y] = [args.x ?? config.printer.bedMm[0] / 2, args.y ?? config.printer.bedMm[1] / 2].map(Number);
  if (![x, y].every(Number.isFinite) || Math.abs(x) > 10000 || Math.abs(y) > 10000) throw failure('invalid_arguments', '摆放位置无效');
  const min = [0, 1, 2].map(a => Math.min(...parts.map(p => p.boundsMm.min[a]))), max = [0, 1, 2].map(a => Math.max(...parts.map(p => p.boundsMm.max[a])));
  const delta = [x - (min[0] + max[0]) / 2, y - (min[1] + max[1]) / 2, -min[2]];
  const nodes = context.raw.scene.space3d.nodes, byId = new Map(nodes.map(node => [node.id, node])), roots = new Set();
  for (const part of parts) { let node = byId.get(part.nodeId); while (node.parentId) node = byId.get(node.parentId); roots.add(node); }
  return context.apply([...roots].map(node => {
    const localTransform = [...node.localTransform]; delta.forEach((value, axis) => { localTransform[12 + axis] += value; });
    return { kind: 'set3dNodeTransform', id: node.id, localTransform };
  }));
}

const digest = value => createHash('sha256').update(JSON.stringify(value)).digest('hex');
export function digests(setup, config) {
  return { modelDigest: digest(setup.parts.map(part => [part.nodeId, part.assetHash, part.world])),
    configDigest: digest({ engine: [config.engine.id, config.engine.version], printer: config.printer.profile, process: config.process.profile,
      vase: Boolean(setup.vase), slots: setup.slots, parts: setup.parts.map(part => [part.nodeId, part.slot]) }) };
}

export function setupIssues(setup, config) {
  const issues = [], [bedX, bedY] = config.printer.bedMm, height = config.printer.heightMm, mm = value => `${value.toFixed(1)} mm`;
  if (setup.vase && setup.parts.length !== 1)
    issues.push({ code: 'vase_requires_single_part', message: '花瓶模式需要一个部件和一个耗材槽' });
  for (const part of setup.parts) {
    const target = { nodeId: part.nodeId };
    if (part.slot === null) issues.push({ code: 'slot_unassigned', message: `部件“${part.name}”尚未指派耗材槽`, target });
    else if (!setup.slots[part.slot].material) issues.push({ code: 'filament_missing', message: `部件“${part.name}”指派的槽 ${part.slot + 1} 没有装载耗材`, target: { ...target, slot: part.slot } });
    const { min, max } = part.boundsMm, over = [['X', -min[0], max[0] - bedX], ['Y', -min[1], max[1] - bedY]].flatMap(([axis, low, high]) =>
      [...(low > .01 ? [`${axis} 负向超出 ${mm(low)}`] : []), ...(high > .01 ? [`${axis} 正向超出 ${mm(high)}`] : [])]);
    if (over.length) issues.push({ code: 'out_of_bed', message: `部件“${part.name}”超出 ${bedX}×${bedY} mm 打印床：${over.join('，')}`, target });
    if (min[2] < -.01) issues.push({ code: 'below_bed', message: `部件“${part.name}”低于打印床 ${mm(-min[2])}，请重新摆放到打印床`, target });
    if (max[2] - height > .01) issues.push({ code: 'too_tall', message: `部件“${part.name}”高于可打印高度 ${height} mm`, target });
  }
  return issues;
}
