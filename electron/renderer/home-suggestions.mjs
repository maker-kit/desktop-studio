// The executable Qt suggestions are content; the typed prefix is presentation only.
export const homeSuggestions = Object.freeze([
  '生成一个 300 × 200 × 120 mm 的活动盖榫卯收纳盒独立方案',
  '生成一张 1200 × 700 × 740 mm 的单板榫卯桌独立方案'
]);

export function homeSuggestionsFor(input, { document: doc = document,
  motion = window.matchMedia('(prefers-reduced-motion: reduce)'),
  schedule = setTimeout, cancel = clearTimeout } = {}) {
  let index = 0, chars = 0, holding = false, composing = false, timer, disposed = false;
  const clear = () => { cancel(timer); timer = undefined; };
  const paused = () => disposed || doc.hidden || Boolean(input.value) || composing;
  const tick = () => {
    clear(); if (paused()) return;
    if (holding) { index = (index + 1) % homeSuggestions.length; chars = 0; holding = false; }
    chars = motion.matches ? homeSuggestions[index].length : Math.min(chars + 1, homeSuggestions[index].length);
    input.placeholder = homeSuggestions[index].slice(0, chars);
    holding = chars === homeSuggestions[index].length;
    timer = schedule(tick, holding ? 2000 : 70);
  };
  const resume = () => { clear(); if (!paused()) timer = schedule(tick, holding ? 2000 : 70); };
  const changed = () => {
    clear(); if (input.value) return;
    chars = 0; holding = false; input.placeholder = '';
    tick();
  };
  const start = () => { composing = true; clear(); };
  const end = () => { composing = false; resume(); };
  const motionChanged = () => {
    clear(); if (paused()) return;
    if (motion.matches) { chars = homeSuggestions[index].length; holding = true; input.placeholder = homeSuggestions[index]; }
    resume();
  };
  input.addEventListener('input', changed);
  input.addEventListener('compositionstart', start);
  input.addEventListener('compositionend', end);
  doc.addEventListener('visibilitychange', resume);
  motion.addEventListener('change', motionChanged);
  tick();
  return {
    get full() { return homeSuggestions[index]; },
    get composing() { return composing; },
    fill() {
      if (disposed || composing) return;
      clear(); input.value = homeSuggestions[index]; input.focus(); input.setSelectionRange(input.value.length, input.value.length);
    },
    dispose() {
      disposed = true; clear();
      input.removeEventListener('input', changed);
      input.removeEventListener('compositionstart', start);
      input.removeEventListener('compositionend', end);
      doc.removeEventListener('visibilitychange', resume);
      motion.removeEventListener('change', motionChanged);
    }
  };
}
