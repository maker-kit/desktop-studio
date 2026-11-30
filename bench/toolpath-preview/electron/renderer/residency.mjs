// 分块常驻管理：预算以线段数计，LRU 驱逐；缺块按连续段合并成一次流式请求。两个原型用同一规则。
export class Residency {
  constructor({ chunks, budgetSegments = Infinity, load, release }) {
    Object.assign(this, { chunks, budgetSegments, load, release });
    this.resident = new Map(); this.tick = 0; this.residentSegments = 0;
    this.stats = { swapIns: 0, swapInSegments: 0, evictions: 0 };
  }
  has(i) { return this.resident.has(i); }
  /** 保证 indices（升序、连续优先）全部常驻；超预算先驱逐不在 indices 内最久未用的块。 */
  async ensure(indices) {
    this.tick++;
    const wanted = new Set(indices), missing = indices.filter(i => !this.resident.has(i));
    for (const i of indices) if (this.resident.has(i)) this.resident.get(i).used = this.tick;
    const need = missing.reduce((n, i) => n + this.chunks[i].count, 0);
    if (this.residentSegments + need > this.budgetSegments) {
      const victims = [...this.resident.entries()].filter(([i]) => !wanted.has(i)).sort((a, b) => a[1].used - b[1].used);
      for (const [i] of victims) {
        if (this.residentSegments + need <= this.budgetSegments) break;
        this.release(this.chunks[i]); this.resident.delete(i); this.residentSegments -= this.chunks[i].count; this.stats.evictions++;
      }
    }
    for (let k = 0; k < missing.length;) {
      let e = k; while (e + 1 < missing.length && missing[e + 1] === missing[e] + 1) e++;
      await this.load(missing[k], missing[e], (chunk, data) => {
        this.resident.set(chunk.index, { used: this.tick }); this.residentSegments += chunk.count;
        this.stats.swapIns++; this.stats.swapInSegments += chunk.count;
        return data;
      });
      k = e + 1;
    }
  }
}
