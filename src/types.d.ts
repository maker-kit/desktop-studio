declare module 'fflate';
declare module 'imagetracerjs';
declare module 'opentype.js';
declare module '@visioncortex/vtracer' {
  export function convertBuffer(buffer: Uint8Array, options?: Record<string, unknown>): string;
  export function convertPixels(rgba: Uint8Array, width: number, height: number, options?: Record<string, unknown>): string;
}

declare module '*.wasm?inline' {
  const dataUrl: string;
  export default dataUrl;
}

interface CavoNativeFile {
  path: string;
  name: string;
  data: Uint8Array;
}

interface CavoTestHook {
  objectCount(): number;
  selectionCount(): number;
  backgroundHex(): number;
  screen(): { width: number; height: number };
  zoom(): number;
  theme(): string;
  language(): string;
}

interface Window {
  __cavoTest?: CavoTestHook;
  cavoNative?: {
    openFile: (filters?: Array<{ name: string; extensions: string[] }>) => Promise<CavoNativeFile | null>;
    readFile: (filePath: string) => Promise<CavoNativeFile>;
    saveFile: (name: string, data: Uint8Array) => Promise<string | null>;
    fontPaths: () => Promise<string[]>;
    traceBitmap?: (data: Uint8Array, options?: Record<string, unknown>) => Promise<string>;
    setMenu: (labels: Record<string, string>) => void;
    e2e?: boolean;
    platform: string;
  };
}
