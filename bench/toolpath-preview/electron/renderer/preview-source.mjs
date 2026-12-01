// XTPV1 预览文件的读取侧：头/层表、按层规划分块、按字节范围流式读取。
// 一切字节都经 cavo:// 的 fetch（Range）进入 renderer，这是 Electron 路径的"交接"部分。
export const RECORD_BYTES = 12, HEADER_BYTES = 64;

export const counters = { fetches: 0, fetchedBytes: 0, copyBytes: 0, copies: 0, fetchMs: 0, copyMs: 0, allocBytes: 0 };

async function fetchRange(url, start, endInclusive) {
  counters.fetches++; const began = performance.now();
  const response = await fetch(url, { headers: { Range: `bytes=${start}-${endInclusive ?? ''}` } }); counters.fetchMs += performance.now() - began;
  if (!response.ok) throw new Error(`fetch ${url} ${response.status}`);
  return response;
}

export async function readHeader(url) {
  const head = await (await fetchRange(url, 0, HEADER_BYTES - 1)).arrayBuffer(), view = new DataView(head);
  if (String.fromCharCode(...new Uint8Array(head, 0, 4)) !== 'XTPV') throw new Error('not XTPV');
  const layerCount = view.getUint32(8, true), table = await (await fetchRange(url, HEADER_BYTES, HEADER_BYTES + 16 * layerCount - 1)).arrayBuffer();
  const tv = new DataView(table), layers = [];
  let first = 0;
  for (let i = 0; i < layerCount; i++) {
    const count = tv.getUint32(i * 16 + 12, true);
    layers.push({ ox: tv.getFloat32(i * 16, true), oy: tv.getFloat32(i * 16 + 4, true), z: tv.getFloat32(i * 16 + 8, true), count, first });
    first += count;
  }
  const bounds = Array.from({ length: 6 }, (_, k) => view.getFloat32(32 + k * 4, true));
  return { url, layerCount, total: Number(view.getBigUint64(16, true)), quant: view.getFloat32(24, true), bounds, layers,
    segmentStart: HEADER_BYTES + 16 * layerCount };
}

/** 按层累积成分块，每块 ≤ chunkSegments（单层超限则独占一块）。 */
export function planChunks(header, chunkSegments) {
  const chunks = []; let current = null;
  for (let l = 0; l < header.layerCount; l++) {
    const layer = header.layers[l];
    if (!current || current.count + layer.count > chunkSegments) { current = { index: chunks.length, firstLayer: l, lastLayer: l, first: layer.first, count: 0 }; chunks.push(current); }
    current.lastLayer = l; current.count += layer.count;
  }
  return chunks;
}

/**
 * 连续块 [from..to] 作一次流式请求，每块读满后回调 onChunk(chunk, ArrayBuffer|null)。
 * 默认给每块新建 ArrayBuffer（计一次 JS 侧复制）；传 target(chunk) 时直接写进调用方给的 Uint8Array（可复用），回调的 data 为 null。
 * counters.fetchMs 累计等待 fetch()/reader.read() 的时间（浏览器进程读文件 + 跨进程搬运），copyMs 累计 buffer.set 的时间。
 */
export async function streamChunks(header, chunks, from, to, onChunk, target = null) {
  const start = header.segmentStart + chunks[from].first * RECORD_BYTES;
  const end = header.segmentStart + (chunks[to].first + chunks[to].count) * RECORD_BYTES - 1;
  const reader = (await fetchRange(header.url, start, end)).body.getReader();
  const allocate = chunk => { if (target) return target(chunk); counters.allocBytes += chunk.count * RECORD_BYTES; return new Uint8Array(chunk.count * RECORD_BYTES); };
  let index = from, buffer = allocate(chunks[index]), filled = 0;
  for (;;) {
    const waitStart = performance.now(), { value, done } = await reader.read(); counters.fetchMs += performance.now() - waitStart;
    if (done) break;
    counters.fetchedBytes += value.byteLength;
    let offset = 0;
    while (offset < value.byteLength) {
      const take = Math.min(value.byteLength - offset, buffer.byteLength - filled), copyStart = performance.now();
      buffer.set(value.subarray(offset, offset + take), filled); counters.copyMs += performance.now() - copyStart; counters.copyBytes += take; counters.copies++;
      filled += take; offset += take;
      if (filled === buffer.byteLength) {
        await onChunk(chunks[index], target ? null : buffer.buffer);
        if (++index > to) return;
        buffer = allocate(chunks[index]); filled = 0;
      }
    }
  }
  if (index <= to) throw new Error('stream ended early');
}
