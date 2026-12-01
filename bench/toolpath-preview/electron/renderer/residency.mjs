// 分块常驻管理：预算以线段数计，LRU 驱逐；缺块按连续段合并成一次流式请求。两个原型用同一规则。
// 比 Qt 侧多两点（Qt 不动）：ensure 串行化（预取与当前帧互斥），protect 集合（预取时保护当前窗口不被驱逐）。
export class Residency {
  constructor({ chunks, budgetSegments = Infinity, load, release }) {
    Object.assign(this, { chunks, budgetSegments, load, release });
    this.resident = new Map(); this.tick = 0; this.residentSegments = 0; this.chain = Promise.resolve();
    this.stats = { swapIns: 0, swapInSegments: 0, evictions: 0, prefetchedChunks: 0, demandChunks: 0, demandHits: 0, demandPrefetchHits: 0, prefetchedEvictedUnused: 0, peakResidentSegments: 0 };
  }
  has(i) { return this.resident.has(i); }
  /** 保证 indices 全部常驻；超预算先驱逐不在 indices/protect 内最久未用的块。调用按顺序串行执行。 */
  ensure(indices, protect = [], { prefetch = false } = {}) {
    const run = this.chain.then(() => this.#ensure(indices, protect, prefetch));
    this.chain = run.catch(() => {}); return run;
  }
  /** 预取：只在预测窗口与当前窗口合计不超预算时执行；返回 Promise，调用方不必等待。 */
  prefetch(indices, current) {
    const union = new Set([...indices, ...current]);
    if ([...union].reduce((n, i) => n + this.chunks[i].count, 0) > this.budgetSegments) return Promise.resolve();
    return this.ensure(indices, current, { prefetch: true });
  }
  async #ensure(indices, protect, prefetch) {
    this.tick++;
    const wanted = new Set([...indices, ...protect]), missing = indices.filter(i => !this.resident.has(i));
    if (!prefetch) this.stats.demandChunks += indices.length;
    for (const i of indices) {
      const entry = this.resident.get(i);
      if (!entry) continue;
      entry.used = this.tick;
      if (!prefetch) {
        this.stats.demandHits++;
        if (entry.prefetched) { this.stats.demandPrefetchHits++; entry.prefetched = false; }
      }
    }
    const need = missing.reduce((n, i) => n + this.chunks[i].count, 0);
    if (this.residentSegments + need > this.budgetSegments) {
      const victims = [...this.resident.entries()].filter(([i]) => !wanted.has(i)).sort((a, b) => a[1].used - b[1].used);
      for (const [i] of victims) {
        if (this.residentSegments + need <= this.budgetSegments) break;
        if (this.resident.get(i).prefetched) this.stats.prefetchedEvictedUnused++;
        this.release(this.chunks[i]); this.resident.delete(i); this.residentSegments -= this.chunks[i].count; this.stats.evictions++;
      }
    }
    for (let k = 0; k < missing.length;) {
      let e = k; while (e + 1 < missing.length && missing[e + 1] === missing[e] + 1) e++;
      await this.load(missing[k], missing[e], (chunk, data) => {
        this.resident.set(chunk.index, { used: this.tick, prefetched: prefetch }); this.residentSegments += chunk.count;
        this.stats.peakResidentSegments = Math.max(this.stats.peakResidentSegments, this.residentSegments);
        this.stats.swapIns++; this.stats.swapInSegments += chunk.count; if (prefetch) this.stats.prefetchedChunks++;
        return data;
      });
      k = e + 1;
    }
  }
}
