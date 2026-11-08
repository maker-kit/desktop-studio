// 核与平台的唯一接缝契约（CorePlatform）。
//
// 本质：核不自带"平台能力"（文件 IO / 图像解码 / 位图描摹 / XML 解析 / 下载），
// 这些是环境相关的副作用，由平台（Electron renderer / 测试 / 将来 mobile/tablet）
// 实现并在启动时注入。核只依赖这个接口，签名里零 DOM 类型（纯数据进出）。
//
// 契约稳定性：这是跨端注入点。新增方法意味着接缝设计漏了平台能力——要扩先停等审，
// 别默默加。

/** 解码后的位图：RGBA 像素，length = width*height*4。平台无关。 */
export interface RasterImage {
  width: number;
  height: number;
  rgba: Uint8Array;
}

/**
 * 平台无关的 SVG 节点树（不暴露 DOM Element）。
 * svg.ts 的 walkSvg 遍历它而非 DOM，DOM 解析被关在平台实现里。
 */
export interface SvgNode {
  /** 小写标签名（svg/g/path/rect/circle/...）。 */
  tag: string;
  /** 属性名 → 值。 */
  attrs: Record<string, string>;
  children: SvgNode[];
}

/** 核向平台索取的能力门面。实现由 UI/测试注入。 */
export interface CorePlatform {
  // —— 文件 / 字体 IO ——
  /** 读文件字节（字体文件等）。 */
  readFile(path: string): Promise<Uint8Array>;
  /** 列出可用字体文件路径。 */
  fontPaths(): Promise<string[]>;
  /** 落盘 / 触发下载（工程文件、G-code）。 */
  download(name: string, bytes: Uint8Array, mime: string): void | Promise<void>;

  // —— 位图解码（描摹回退 + 真 2.5D 栅格共用）——
  /** 位图字节 → RGBA。 */
  decodeImage(bytes: Uint8Array, mime: string): Promise<RasterImage>;

  // —— 位图描摹 ——
  /** 位图字节 → SVG 字符串（vtracer 主选 + imagetracerjs 回退，整条链在平台侧）。 */
  traceBitmap(bytes: Uint8Array, mime: string): Promise<string>;

  // —— XML / SVG 解析 ——
  /** SVG 文本 → 平台无关节点树（根节点）。 */
  parseSvg(text: string): SvgNode;
  /** 节点树 → SVG 字符串（bitmap 清洗浅色 path 后回写）。 */
  serializeSvg(node: SvgNode): string;
}

let injected: CorePlatform | null = null;

/** 应用启动 / 测试 setup 调用一次，注入平台实现。 */
export function setCorePlatform(platform: CorePlatform): void {
  injected = platform;
}

/** 核内部取平台能力；未注入即报错（而非悄悄摸全局）。 */
export function corePlatform(): CorePlatform {
  if (!injected) throw new Error('CorePlatform not injected: call setCorePlatform() at startup');
  return injected;
}
