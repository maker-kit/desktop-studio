import { defineConfig } from 'vite';
import type { Plugin } from 'vite';
import { readFileSync } from 'node:fs';

function inlineWasm(): Plugin {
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

export default defineConfig({
  plugins: [inlineWasm()],
  base: './',
  server: {
    host: '127.0.0.1',
    port: 5173,
    strictPort: true,
  },
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    target: 'es2022',
  },
});
