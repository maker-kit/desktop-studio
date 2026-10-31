// clipper2 wasm 二进制加载器（平台侧，非核）。
//
// 核的 initGeometryOps(wasmBinary) 不认打包器语法，二进制由调用方传入。
// 这里用 Vite/vitest 的 inlineWasm 插件把 clipper2z.wasm 内联成 data-url，
// 解码成 Uint8Array 供 renderer / worker / 测试调用——`?inline` 耦合收敛在此一处，
// 不散进核。
import wasmDataUrl from 'clipper2-wasm/dist/es/clipper2z.wasm?inline';

let cached: Uint8Array | null = null;

/** 返回 clipper2z.wasm 的字节，供 initGeometryOps 使用。 */
export function loadClipperBinary(): Uint8Array {
  if (cached) return cached;
  const comma = wasmDataUrl.indexOf(',');
  if (comma < 0) throw new Error('Invalid inline WASM asset');
  const binary = atob(wasmDataUrl.slice(comma + 1));
  const bytes = new Uint8Array(binary.length);
  for (let index = 0; index < binary.length; index += 1) bytes[index] = binary.charCodeAt(index);
  cached = bytes;
  return bytes;
}
