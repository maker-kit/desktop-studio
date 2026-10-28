import { defineConfig, externalizeDepsPlugin } from 'electron-vite';
import react from '@vitejs/plugin-react';
import type { Plugin } from 'vite';
import { inlineWasm } from './build/inlineWasm';

const DEV_CSP = [
  "default-src 'self'",
  // clipper2-wasm 的 emscripten glue 用 new Function 做动态绑定，需放行 unsafe-eval
  "script-src 'self' 'unsafe-inline' 'unsafe-eval' 'wasm-unsafe-eval'",
  "style-src 'self' 'unsafe-inline'",
  "img-src 'self' data: blob:",
  "font-src 'self' data:",
  "connect-src 'self' ws://localhost:* ws://127.0.0.1:* ws://[::1]:* http://localhost:* http://127.0.0.1:* http://[::1]:*",
  "object-src 'none'",
  "base-uri 'none'",
  "form-action 'none'",
].join('; ');

const PROD_CSP = [
  "default-src 'self'",
  // 同上：clipper2-wasm 依赖动态执行，生产环境同样放行
  "script-src 'self' 'unsafe-eval' 'wasm-unsafe-eval'",
  "style-src 'self'",
  "img-src 'self' data:",
  "font-src 'self'",
  "connect-src 'self'",
  "object-src 'none'",
  "base-uri 'none'",
  "form-action 'none'",
].join('; ');

const CSP_MARKER = '<!-- CSP -->';

function cspPlugin(): Plugin {
  return {
    name: 'cavo-csp',
    transformIndexHtml(html, context) {
      if (!html.includes(CSP_MARKER)) {
        throw new Error('CSP marker is missing from src/renderer/index.html');
      }
      const csp = context.server ? DEV_CSP : PROD_CSP;
      return html.replace(CSP_MARKER, `<meta http-equiv="Content-Security-Policy" content="${csp}" />`);
    },
  };
}

export default defineConfig({
  main: {
    plugins: [externalizeDepsPlugin()],
  },
  preload: {
    plugins: [externalizeDepsPlugin()],
  },
  renderer: {
    plugins: [react(), inlineWasm(), cspPlugin()],
    // 计算 Worker（src/worker/computeWorker.ts）也 import clipper2-wasm 的 *.wasm?inline，
    // Worker 子构建走独立插件管线，必须同样挂 inlineWasm，否则 rollup 无法解析 .wasm。
    worker: {
      format: 'es',
      plugins: () => [inlineWasm()],
    },
    build: {
      target: 'es2022',
    },
  },
});
