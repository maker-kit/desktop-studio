import { defineConfig } from 'vitest/config';
import { inlineWasm } from './build/inlineWasm';

export default defineConfig({
  plugins: [inlineWasm()],
  test: {
    environment: 'node',
    include: ['src/**/*.test.ts'],
    setupFiles: ['./src/test/setup.ts'],
  },
});
