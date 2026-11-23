const decoder = new TextDecoder('utf-8', { fatal: true });

export function assetBytes(value) {
  if (value instanceof Uint8Array) return value;
  if (value instanceof ArrayBuffer) return new Uint8Array(value);
  if (value?.buffer instanceof ArrayBuffer) return new Uint8Array(value.buffer, value.byteOffset || 0, value.byteLength);
  if (Array.isArray(value?.data)) return Uint8Array.from(value.data);
  if (value?.bytes) return assetBytes(value.bytes);
  throw new Error('资产读取未返回字节');
}

export function decodeMesh(value) {
  const bytes = assetBytes(value);
  if (bytes.length < 24 || decoder.decode(bytes.subarray(0, 8)) !== 'CAVOMSH1') throw new Error('网格资产格式不受支持');
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const vertices = Number(view.getBigUint64(8, true));
  const triangles = Number(view.getBigUint64(16, true));
  if (!Number.isSafeInteger(vertices) || !Number.isSafeInteger(triangles) || vertices < 1 || triangles < 1
      || vertices * 12 + triangles * 12 !== bytes.length - 24) throw new Error('网格资产长度无效');
  const positions = new Float32Array(vertices * 3), indices = new Uint32Array(triangles * 3);
  const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < positions.length; i++) {
    const coordinate = view.getFloat32(24 + i * 4, true);
    if (!Number.isFinite(coordinate)) throw new Error('网格包含无效坐标');
    positions[i] = coordinate; min[i % 3] = Math.min(min[i % 3], coordinate); max[i % 3] = Math.max(max[i % 3], coordinate);
  }
  for (let i = 0; i < indices.length; i++) {
    const index = view.getUint32(24 + positions.length * 4 + i * 4, true);
    if (index >= vertices) throw new Error('网格索引超出顶点范围');
    indices[i] = index;
  }
  return { positions, indices, bounds: { min, max } };
}

export function decodePoints(value) {
  const lines = decoder.decode(assetBytes(value)).trim().split(/\r?\n/);
  if (lines.shift()?.trim() !== 'x_mm,y_mm,z_mm') throw new Error('点资产格式不受支持');
  const values = [];
  for (const line of lines) {
    if (!line.trim()) continue;
    const point = line.split(',').map(Number);
    if (point.length !== 3 || point.some(value => !Number.isFinite(value))) throw new Error('点资产坐标无效');
    if (values.length >= 3_000_000) throw new Error('点资产超过渲染限制');
    values.push(...point);
  }
  if (!values.length) throw new Error('点资产为空');
  return { positions: Float32Array.from(values), points: true };
}

export const identity = () => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
export function multiply(a, b) {
  const result = new Array(16).fill(0);
  for (let column = 0; column < 4; column++) for (let row = 0; row < 4; row++)
    for (let k = 0; k < 4; k++) result[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
  return result;
}
export function transform(matrix, point, w = 1) {
  const result = [0, 0, 0, 0];
  for (let row = 0; row < 4; row++) result[row] = matrix[row] * point[0] + matrix[4 + row] * point[1]
    + matrix[8 + row] * point[2] + matrix[12 + row] * w;
  return result;
}
export function inverse(matrix) {
  const rows = Array.from({ length: 4 }, (_, row) => Array.from({ length: 8 }, (_, column) =>
    column < 4 ? matrix[column * 4 + row] : Number(column - 4 === row)));
  for (let column = 0; column < 4; column++) {
    let pivot = column;
    for (let row = column + 1; row < 4; row++) if (Math.abs(rows[row][column]) > Math.abs(rows[pivot][column])) pivot = row;
    if (Math.abs(rows[pivot][column]) < 1e-12) throw new Error('场景变换不可逆');
    [rows[column], rows[pivot]] = [rows[pivot], rows[column]];
    const divisor = rows[column][column]; rows[column] = rows[column].map(value => value / divisor);
    for (let row = 0; row < 4; row++) if (row !== column) {
      const factor = rows[row][column];
      rows[row] = rows[row].map((value, index) => value - factor * rows[column][index]);
    }
  }
  return Array.from({ length: 16 }, (_, index) => rows[index % 4][4 + Math.floor(index / 4)]);
}
export const subtract = (a, b) => a.map((value, index) => value - b[index]);
export const add = (a, b) => a.map((value, index) => value + b[index]);
export const scale = (a, factor) => a.map(value => value * factor);
export const dot = (a, b) => a.reduce((sum, value, index) => sum + value * b[index], 0);
export const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
export const normalize = a => scale(a, 1 / (Math.hypot(...a) || 1));

export function lookAt(eye, center) {
  const z = normalize(subtract(eye, center)), x = normalize(cross([0, 0, 1], z)), y = cross(z, x);
  return [x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0,
    -dot(x, eye), -dot(y, eye), -dot(z, eye), 1];
}
export function perspective(fov, aspect, near, far) {
  const f = 1 / Math.tan(fov / 2), nf = 1 / (near - far);
  return [f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) * nf, -1, 0, 0, 2 * far * near * nf, 0];
}
export function sceneNodes(space = {}) {
  const nodes = space.nodes || [], definitions = new Map((space.definitions || []).map(value => [value.id, value]));
  const byId = new Map(nodes.map(value => [value.id, value])), cache = new Map();
  const world = (node, chain = new Set()) => {
    if (cache.has(node.id)) return cache.get(node.id);
    if (chain.has(node.id)) throw new Error('场景节点层级成环');
    const local = node.localTransform || identity();
    if (local.length !== 16 || local.some(value => !Number.isFinite(value))) throw new Error('场景节点变换无效');
    const parent = byId.get(node.parentId); chain.add(node.id);
    const matrix = parent ? multiply(world(parent, chain), local) : [...local];
    chain.delete(node.id); cache.set(node.id, matrix); return matrix;
  };
  return nodes.filter(node => definitions.has(node.definitionId)).map(node => ({ ...node, definition: definitions.get(node.definitionId), world: world(node) }));
}

export function surfaceFor(workspace) {
  const scene = workspace?.scene || {}, space = scene.space3d || {}, selection = workspace?.selection || {};
  const persisted = (space.surfaceBindings || []).find(binding => binding.id === selection.surfaceBindingId)
    || (space.surfaceBindings || []).find(binding => binding.nodeId === selection.nodeId);
  if (persisted) return persisted;
  const node = (space.nodes || []).find(value => value.id === selection.nodeId);
  const definition = (space.definitions || []).find(value => value.id === node?.definitionId);
  if (!node || !definition) return null;
  const role = node.extensions?.furnitureRole || definition.extensions?.generator?.role;
  const generator = definition.extensions?.generator?.id;
  if (!((generator === 'finger-joint-box' && ['front', 'lid'].includes(role)) || (generator === 'single-sheet-table' && role === 'top'))) return null;
  const { min, max } = definition.boundsMm || {};
  if (!min || !max) return null;
  const bottom = role === 'front';
  return { nodeId: node.id, definitionId: definition.id, scope: 'instance', objectIds: [],
    boundsMm: { min: [0, 0], max: [max[0] - min[0], max[1] - min[1]] },
    planeToDefinition: [1, 0, 0, 0, 0, -1, 0, 0, 0, 0, bottom ? -1 : 1, 0, min[0], max[1], bottom ? min[2] : max[2], 1] };
}
