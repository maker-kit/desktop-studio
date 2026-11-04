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

interface CavoRecentEntry {
  path: string;
  name: string;
  openedAt: string;
  exists: boolean;
}

interface CavoTestHook {
  objectCount(): number;
  selectionCount(): number;
  backgroundHex(): number;
  screen(): { width: number; height: number };
  zoom(): number;
  theme(): string;
  language(): string;
  /** 单选对象的世界包围盒宽度（无选区/多选为 0）。供缩放手柄 e2e 断言尺寸变化。 */
  selectionWidth(): number;
  /** 单选对象某角手柄的浏览器 client 坐标（无单选为 null）。供 e2e 定位手柄拖拽。 */
  selectionHandleClient(corner: 'tl' | 'tr' | 'bl' | 'br'): { x: number; y: number } | null;
  /** 单选对象：画布上的绘制位置与工程里的坐标（拖拽松手不弹回的断言用）。 */
  selectionPositions(): { rendered: { x: number; y: number } | null; stored: { x: number; y: number } } | null;
  /** 画布上已画出像素的位图对象数（R9a）。 */
  bitmapCount(): number;
  /** 当前悬停高亮的缩放手柄。 */
  hotHandle(): string | null;
  hotHandleClient(): { x: number; y: number } | null;
  /** 单选对象的图像调节参数（R9b）；无则 null。 */
  selectionImageAdjust(): Record<string, unknown> | null;
}

interface CavoIotState {
  state: 'disconnected' | 'connecting' | 'connected' | 'unconfigured';
  error?: string;
  deviceId?: string;
  job?: CavoDeviceJobState;
  position?: CavoDevicePosition;
}

type CavoDeviceJobPhase =
  | 'empty'
  | 'downloading'
  | 'downloaded'
  | 'loading'
  | 'loaded'
  | 'running'
  | 'finished'
  | 'failed'
  | 'cancelled';

interface CavoDeviceProgress {
  mode: 'determinate' | 'indeterminate';
  percent?: number;
  bytes_received?: number;
  bytes_total?: number;
  segment?: number;
  eta_seconds?: number;
}

interface CavoDeviceJobState {
  runtime_id: string;
  device_seq: number;
  job_id: string | null;
  phase: CavoDeviceJobPhase;
  progress: CavoDeviceProgress;
  reason: string | null;
  simulated: true;
  time_scale: number;
}

interface CavoDevicePosition {
  runtime_id: string;
  device_seq: number;
  x: number;
  y: number;
  z: number;
  simulated: true;
}

interface CavoIotSettings {
  brokerUrl: string;
  appId: string;
  deviceId: string;
  cloudUrl: string;
  ownerId: string;
  hasPassword: boolean;
}

type CavoIotEvent =
  | ({ type: 'state' } & CavoIotState)
  | { type: 'action-result'; action: string; ok: boolean; summary: string; ms: number }
  | { type: 'job-progress'; step: string; ok: boolean; ms: number; message?: string }
  | { type: 'job-done'; ok: boolean; ms: number; message?: string }
  | { type: 'device-job-state'; job: CavoDeviceJobState }
  | { type: 'device-position'; position: CavoDevicePosition };

type CavoJogAxis = 'x' | 'y' | 'z';
type CavoIotCommand =
  | { type: 'jog-start'; axis: CavoJogAxis; direction: '+' | '-'; feedrate: number }
  | { type: 'jog-stop'; axis: CavoJogAxis }
  | { type: 'status' };

interface Window {
  __cavoTest?: CavoTestHook;
  cavoNative?: {
    openFile: (filters?: Array<{ name: string; extensions: string[] }>) => Promise<CavoNativeFile | null>;
    readFile: (filePath: string) => Promise<CavoNativeFile>;
    saveFile: (name: string, data: Uint8Array, targetPath?: string) => Promise<string | null>;
    setDirty?: (dirty: boolean, labels?: Record<string, string>) => void;
    onSaveBeforeClose?: (callback: () => void) => void;
    closeNow?: () => void;
    recentList?: () => Promise<CavoRecentEntry[]>;
    recentAdd?: (filePath: string) => Promise<unknown>;
    recentRemove?: (filePath: string) => Promise<unknown>;
    fontPaths: () => Promise<string[]>;
    traceBitmap?: (data: Uint8Array, options?: Record<string, unknown>) => Promise<string>;
    setMenu: (labels: Record<string, string>) => void;
    e2e?: boolean;
    platform: string;
    iot?: {
      state: () => Promise<CavoIotState>;
      run: (command: CavoIotCommand) => Promise<unknown>;
      dispatchJob: (bytes: Uint8Array) => Promise<unknown>;
      settingsGet: () => Promise<CavoIotSettings>;
      settingsSet: (patch: Record<string, unknown>) => Promise<CavoIotSettings>;
      onEvent: (callback: (event: CavoIotEvent) => void) => void;
      debugDrop?: ((reason?: string) => Promise<unknown>) | null;
    };
  };
}
