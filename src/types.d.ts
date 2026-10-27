declare module 'fflate';
declare module 'imagetracerjs';
declare module 'opentype.js';

declare module '*.wasm?inline' {
  const dataUrl: string;
  export default dataUrl;
}

interface CavoNativeFile {
  path: string;
  name: string;
  data: Uint8Array;
}

interface Window {
  cavoNative?: {
    openFile: (filters?: Array<{ name: string; extensions: string[] }>) => Promise<CavoNativeFile | null>;
    readFile: (filePath: string) => Promise<CavoNativeFile>;
    saveFile: (name: string, data: Uint8Array) => Promise<string | null>;
    fontPaths: () => Promise<string[]>;
    setMenu: (labels: Record<string, string>) => void;
    platform: string;
  };
}
