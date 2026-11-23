import { test } from 'node:test';
import assert from 'node:assert/strict';
import { homeSuggestions, homeSuggestionsFor } from '../renderer/home-suggestions.mjs';

function fixture(reduced = false) {
  const input = Object.assign(new EventTarget(), { value: '', placeholder: '', focus() { this.focused = true; },
    setSelectionRange(start, end) { this.selection = [start, end]; } });
  const document = Object.assign(new EventTarget(), { hidden: false });
  const motion = Object.assign(new EventTarget(), { matches: reduced });
  const timers = new Map(); let sequence = 0;
  const controller = homeSuggestionsFor(input, { document, motion,
    schedule: (run, delay) => { timers.set(++sequence, { run, delay }); return sequence; }, cancel: id => timers.delete(id) });
  const next = () => { assert.equal(timers.size, 1); const [id, timer] = [...timers][0]; timers.delete(id); timer.run(); return timer.delay; };
  return { input, document, motion, timers, controller, next };
}

test('typing uses 70ms, holds complete suggestion for 2s and cycles; fill never uses a partial prefix', () => {
  const f = fixture(); assert.equal(f.input.placeholder, homeSuggestions[0].slice(0, 1));
  assert.equal(f.controller.full, homeSuggestions[0]);
  while (f.input.placeholder !== homeSuggestions[0]) assert.equal(f.next(), 70);
  assert.equal(f.next(), 2000); assert.equal(f.controller.full, homeSuggestions[1]);
  assert.equal(f.input.placeholder, homeSuggestions[1].slice(0, 1));
  f.controller.fill(); assert.equal(f.input.value, homeSuggestions[1]); assert.equal(f.input.focused, true);
  assert.deepEqual(f.input.selection, [homeSuggestions[1].length, homeSuggestions[1].length]);
  assert.equal(f.timers.size, 0); f.controller.dispose();
});

test('input, IME, visibility pause without touching text/caret; clearing resumes and disposal removes timers/listeners', () => {
  const f = fixture(); f.input.value = 'my text'; f.input.selection = [2, 4]; f.input.dispatchEvent(new Event('input'));
  assert.equal(f.timers.size, 0); assert.deepEqual(f.input.selection, [2, 4]);
  const prefix = f.input.placeholder; f.motion.matches = true; f.motion.dispatchEvent(new Event('change'));
  assert.equal(f.input.placeholder, prefix); assert.equal(f.timers.size, 0);
  f.motion.matches = false;
  f.input.value = ''; f.input.dispatchEvent(new Event('input')); assert.equal(f.timers.size, 1);
  f.input.dispatchEvent(new Event('compositionstart')); assert.equal(f.timers.size, 0); assert.equal(f.controller.composing, true);
  f.controller.fill(); assert.equal(f.input.value, '');
  f.input.dispatchEvent(new Event('compositionend')); assert.equal(f.timers.size, 1);
  f.document.hidden = true; f.document.dispatchEvent(new Event('visibilitychange')); assert.equal(f.timers.size, 0);
  f.document.hidden = false; f.document.dispatchEvent(new Event('visibilitychange')); assert.equal(f.timers.size, 1);
  f.controller.dispose(); assert.equal(f.timers.size, 0);
  f.input.dispatchEvent(new Event('input')); f.document.dispatchEvent(new Event('visibilitychange')); f.motion.dispatchEvent(new Event('change'));
  assert.equal(f.timers.size, 0);
});

test('reduced motion displays complete suggestions and still rotates after the hold', () => {
  const f = fixture(true); assert.equal(f.input.placeholder, homeSuggestions[0]);
  assert.equal(f.next(), 2000); assert.equal(f.input.placeholder, homeSuggestions[1]);
  f.motion.matches = false; f.motion.dispatchEvent(new Event('change')); assert.equal(f.next(), 2000);
  assert.equal(f.input.placeholder, homeSuggestions[0].slice(0, 1));
  f.motion.matches = true; f.motion.dispatchEvent(new Event('change')); assert.equal(f.input.placeholder, homeSuggestions[0]);
  f.controller.dispose();
});
