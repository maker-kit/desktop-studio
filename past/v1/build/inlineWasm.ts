import { readFileSync } from 'node:fs';
import type { Plugin } from 'vite';

/** Inlines `*.wasm?inline` imports as base64 data URLs (clipper2-wasm ships a wasm asset). */
export function inlineWasm(): Plugin {
  return {
    name: 'cavo-inline-wasm',
    enforce: 'pre',
    load(id) {
      if (!id.endsWith('.wasm?inline')) return null;
      const file = id.slice(0, -'?inline'.length);
      const base64 = readFileSync(file).toString('base64');
      return `export default "data:application/wasm;base64,${base64}";`;
    },
  };
}
