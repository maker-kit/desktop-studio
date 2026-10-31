// 核的第三方环境声明（仅核实际依赖的无类型包）。
// 与根 src/types.d.ts 独立——核不认 *.wasm?inline / imagetracerjs / vtracer（已移出核）。
declare module 'fflate';
declare module 'opentype.js';

// 跨平台全局（node 17+ / 浏览器 / RN 均有，TS 把类型归在 DOM lib 里）。
// 核不开 DOM lib，这里按"平台无关标准能力"最小声明——不是 DOM 耦合，是类型归属补齐。
declare function structuredClone<T>(value: T): T;
declare var crypto: { randomUUID?: () => string };
declare class TextDecoder {
  constructor(label?: string);
  decode(input?: ArrayBuffer | ArrayBufferView): string;
}
declare class TextEncoder {
  constructor();
  encode(input?: string): Uint8Array;
}
