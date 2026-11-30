export const percentile = (values, p) => { const s = [...values].sort((a, b) => a - b); return s.length ? s[Math.min(s.length - 1, Math.floor(s.length * p))] : null; };
/** 帧/延迟分布：p50/p95/p99/max，以及超过 16.7、33.3、50 ms 的次数。 */
export const summarize = values => ({ n: values.length, p50: percentile(values, .5), p95: percentile(values, .95), p99: percentile(values, .99), max: values.length ? Math.max(...values) : null,
  over16: values.filter(v => v > 16.7).length, over33: values.filter(v => v > 33.3).length, over50: values.filter(v => v > 50).length });
