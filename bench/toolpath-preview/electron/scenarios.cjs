'use strict';
// 场景脚本：每个场景返回一个可序列化结果。与 qt 侧 scenarios 一一对应（同名、同参数）。
const WINDOW = 40, STEPS = [1, 10, 100], ROUNDS = 3, FRAMES = 300, BUDGET_FRACTION = 0.3;
const url = name => `cavo://bench/preview/${name}`;

async function loadOnce(c, { name, budgetFraction, window }) {
  const { summary, t0 } = await c.slice('toolpath', c.assetPath(`${c.options.asset}.xtsrc`), name);
  return { slicer: summary, load: await c.command('load', { url: url(name), t0, chunkSegments: c.options.chunk, budgetFraction, window, opt: c.options.opt }) };
}
async function probeInput(c, window, count) {
  await c.command('armInput', { window, prefetch: !!c.options.opt.prefetch }); const latency = [];
  for (let i = 0; i < count; i++) { latency.push(await c.input(20 + ((i * 397) % 1560), 500)); await c.sleep(30); }
  await c.command('disarmInput'); return latency;
}

module.exports = {
  async smoke(c) { const init = await c.command('init'), r = await loadOnce(c, { name: 'smoke.xtpv' }); return { init, ...r, ...await c.command('coverage') }; },
  /** 指标 3（合理性检查）：多次加载，第 1 次冷（含管线创建），其余热。 */
  async load(c) {
    const init = await c.command('init'), loads = [];
    c.mark('idle'); await c.sleep(2500);
    for (let i = 0; i < c.options.loads; i++) {
      loads.push(await loadOnce(c, { name: 'load.xtpv' }));
      if (i === 0) { c.mark('plateau'); await c.sleep(4000); }
      await c.command('unload');
    }
    return { init, loads };
  },
  /** 指标 1：tier = unlimited（全常驻，只改 uniform）| budget（预算=30% 线段，窗口 40 层，按层换入）。三档拖动速度各 3 轮。 */
  async interact(c) {
    const budget = c.options.tier === 'budget', init = await c.command('init');
    c.mark('idle'); await c.sleep(2500);
    const r = await loadOnce(c, { name: `${c.options.tier}.xtpv`, budgetFraction: budget ? BUDGET_FRACTION : null, window: budget ? WINDOW : null });
    const speeds = {};
    const steps = c.options.step ? [c.options.step] : STEPS;
    if (!steps.every(step => STEPS.includes(step))) throw new Error('step must be 1, 10 or 100');
    for (const step of steps) {
      c.mark(`speed${step}`); speeds[step] = [];
      await c.command(budget ? 'sliderSwap' : 'sliderResident', { frames: 30, window: WINDOW, step, prefetch: !!c.options.opt.prefetch, paceMs: c.options.pace });
      for (let round = 0; round < ROUNDS; round++) speeds[step].push(await c.command(budget ? 'sliderSwap' : 'sliderResident', { frames: FRAMES, window: WINDOW, step, prefetch: !!c.options.opt.prefetch, paceMs: c.options.pace }));
    }
    c.mark('input'); const latency = await probeInput(c, budget ? WINDOW : null, 60);
    const rotate = budget ? null : await c.command('rotate', { frames: FRAMES });
    c.mark('plateau'); await c.sleep(4000);
    return { init, tier: c.options.tier, opt: c.options.opt, chunk: c.options.chunk, pace: c.options.pace, budgetFraction: budget ? BUDGET_FRACTION : null, window: budget ? WINDOW : null, load: r.load, speeds, latency, rotate, ...await c.command('coverage'), memory: await c.command('memory') };
  }
};
