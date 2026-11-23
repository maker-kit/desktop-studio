// Read the bounded CBOR sequence emitted by the SDK preview reader. No geometry
// generation or reordering occurs here; coordinates stay in SDK stream order.
export function* cborSequence(input) {
  const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), decoder = new TextDecoder('utf-8', { fatal: true });
  let offset = 0, items = 0;
  const take = size => { if (offset + size > bytes.length) throw new Error('SDK 预览 CBOR 不完整'); const start = offset; offset += size; return start; };
  const number = info => {
    if (info < 24) return info;
    if (info === 24) return view.getUint8(take(1));
    if (info === 25) return view.getUint16(take(2));
    if (info === 26) return view.getUint32(take(4));
    if (info === 27) { const n = Number(view.getBigUint64(take(8))); if (Number.isSafeInteger(n)) return n; }
    throw new Error('SDK 预览 CBOR 数值或长度不受支持');
  };
  const read = (depth = 0) => {
    if (depth > 16 || ++items > 12_000_000) throw new Error('SDK 预览 CBOR 超过读取限制');
    const head = view.getUint8(take(1)), major = head >> 5, info = head & 31;
    if (major === 7) {
      if (info === 20) return false; if (info === 21) return true; if (info === 22) return null;
      if (info === 26) return view.getFloat32(take(4));
      if (info === 27) return view.getFloat64(take(8));
      if (info === 25) { const n = view.getUint16(take(2)), e = (n >> 10) & 31, f = n & 1023; return (n & 32768 ? -1 : 1) * (e === 0 ? 2 ** -14 * f / 1024 : e === 31 ? f ? NaN : Infinity : 2 ** (e - 15) * (1 + f / 1024)); }
      throw new Error('SDK 预览 CBOR 简单值不受支持');
    }
    const size = number(info);
    if (major === 0) return size; if (major === 1) return -1 - size;
    if (major === 2 || major === 3) { const start = take(size), value = bytes.subarray(start, offset); return major === 3 ? decoder.decode(value) : value; }
    if (size > 1_000_000) throw new Error('SDK 预览 CBOR 集合过大');
    if (major === 4) return Array.from({ length: size }, () => read(depth + 1));
    if (major === 5) {
      const result = Object.create(null);
      for (let i = 0; i < size; i++) { const key = read(depth + 1); if (typeof key !== 'string' || Object.hasOwn(result, key)) throw new Error('SDK 预览 CBOR 键无效'); result[key] = read(depth + 1); }
      return result;
    }
    throw new Error('SDK 预览 CBOR 类型不受支持');
  };
  while (offset < bytes.length) yield read();
}

export function pointPreview(bytes, plan) {
  const sequence = cborSequence(bytes), header = sequence.next().value;
  if (!header || header.planHash !== plan.planHash || header.sourceRevision !== plan.sourceRevision || header.pointCount !== plan.pointCount
    || header.unit !== 'mm' || header.coordinateSystem !== plan.coordinateSystem || !Number.isSafeInteger(header.pointCount) || header.pointCount > 1_000_000)
    throw new Error('SDK 点序预览与计划不一致');
  const positions = new Float32Array(header.pointCount * 3); let index = 0, batchIndex = 0;
  for (const batch of sequence) {
    if (batch.batchIndex !== batchIndex++ || !Array.isArray(batch.points)) throw new Error('SDK 点序预览批次无效');
    for (const point of batch.points) {
      if (point.sourceIndex !== index || !Array.isArray(point.positionMm) || point.positionMm.length !== 3 || point.positionMm.some(n => !Number.isFinite(n)) || index >= header.pointCount)
        throw new Error('SDK 点序预览坐标或顺序无效');
      positions.set(point.positionMm, index++ * 3);
    }
  }
  if (index !== header.pointCount) throw new Error('SDK 点序预览不完整');
  return { positions, points: true };
}

export function toolpathPreview(bytes, plan) {
  const sequence = cborSequence(bytes), header = sequence.next().value;
  if (!header || header.planHash !== plan.planHash || header.sourceRevision !== plan.sourceRevision || header.unit !== 'mm'
    || header.schemaVersion !== 1 || !Array.isArray(header.bounds) || header.bounds.length !== 4 || header.bounds.some(n => !Number.isFinite(n))
    || JSON.stringify(header.bounds) !== JSON.stringify(plan.bounds) || (plan.process && header.process !== plan.process))
    throw new Error('SDK 路径预览与冻结计划不一致');
  const segments = []; let batchIndex = 0;
  const append = segment => {
    if (segments.length >= 2_000_000 || !['move', 'work'].includes(segment.motion) || !['cut', 'engraveLine', 'engraveFill', 'raster', 'router'].includes(segment.operation)
      || !Array.isArray(segment.from) || !Array.isArray(segment.to) || segment.from.length !== 2 || segment.to.length !== 2 || [...segment.from, ...segment.to].some(n => !Number.isFinite(n)))
      throw new Error('SDK 路径预览坐标或规模无效');
    segments.push(segment);
  };
  for (const batch of sequence) {
    if (batch.batchIndex !== batchIndex++) throw new Error('SDK 路径预览批次不连续');
    if (plan.process === 'router2.5d') {
      const operation = plan.operations?.[batch.operationIndex];
      if (!Array.isArray(batch.path) || !Number.isFinite(batch.depthMm) || !operation?.depthPassesMm?.includes(batch.depthMm)) throw new Error('SDK 刀路预览缺少加工深度或操作');
      for (let i = 1; i < batch.path.length; i++) append({ from: batch.path[i - 1], to: batch.path[i], motion: 'work', operation: 'router', depthMm: batch.depthMm, tabLimited: batch.tabLimited });
    } else {
      if (!Array.isArray(batch.segments) || !plan.operations?.[batch.batchIndex]) throw new Error('SDK 路径预览缺少片段或操作');
      for (const segment of batch.segments) append(segment);
      for (const row of batch.rasterRows || []) {
        if (!Array.isArray(row.segments) || !Number.isFinite(row.yMm)) throw new Error('SDK 栅格预览行无效');
        for (const segment of row.segments) {
          if (!Array.isArray(segment) || segment.length !== 3 || !Number.isFinite(segment[2]) || segment[2] < 0 || segment[2] > 100) throw new Error('SDK 栅格预览功率无效');
          append({ from: [segment[0], row.yMm], to: [segment[1], row.yMm], motion: 'work', operation: 'raster', powerPercent: segment[2] });
        }
      }
    }
  }
  const expectedBatches = plan.process === 'router2.5d' ? plan.operations.reduce((n, op) => n + op.depthPassesMm.length, 0) : plan.operations.length;
  if (batchIndex !== expectedBatches) throw new Error('SDK 路径预览不完整');
  return { bounds: { min: header.bounds.slice(0, 2), max: header.bounds.slice(2) }, segments };
}
