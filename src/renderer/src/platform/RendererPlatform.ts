// 浏览器/Electron renderer 的 CorePlatform 实现。
// 把原先散在核里的 DOM/原生桥逻辑集中到这里——核只依赖 CorePlatform 接口，实现在此注入。
import type { CorePlatform, RasterImage, SvgNode } from '../../../core/platform';
import { CavoError } from '../../../core/errors';

export class RendererPlatform implements CorePlatform {
  // —— 文件 / 字体 IO ——
  async readFile(path: string): Promise<Uint8Array> {
    if (!window.cavoNative?.readFile) throw new CavoError('errors.needsDesktopShell');
    const file = await window.cavoNative.readFile(path);
    return file.data;
  }

  async fontPaths(): Promise<string[]> {
    if (!window.cavoNative?.fontPaths) return [];
    return window.cavoNative.fontPaths();
  }

  download(name: string, bytes: Uint8Array, mime: string): void {
    const blob = new Blob([bytes.slice().buffer], { type: mime });
    const url = URL.createObjectURL(blob);
    const anchor = document.createElement('a');
    anchor.href = url;
    anchor.download = name;
    anchor.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  // —— 位图解码 ——
  async decodeImage(bytes: Uint8Array, mime: string): Promise<RasterImage> {
    const blob = new Blob([bytes.slice().buffer], { type: mime || 'image/png' });
    const bitmap = await createImageBitmap(blob);
    const canvas = document.createElement('canvas');
    canvas.width = bitmap.width;
    canvas.height = bitmap.height;
    const context = canvas.getContext('2d');
    if (!context) throw new CavoError('errors.canvasUnavailable');
    context.drawImage(bitmap, 0, 0);
    const data = context.getImageData(0, 0, canvas.width, canvas.height);
    return { width: canvas.width, height: canvas.height, rgba: new Uint8Array(data.data.buffer.slice(0)) };
  }

  // —— 位图描摹：vtracer 主选（主进程 wasm，经 cavoNative）+ imagetracerjs 回退 ——
  async traceBitmap(bytes: Uint8Array, mime: string): Promise<string> {
    const native = window.cavoNative?.traceBitmap;
    if (native) return native(bytes);
    const image = await this.decodeImage(bytes, mime);
    const imageData = { data: image.rgba, width: image.width, height: image.height };
    const module = await import('imagetracerjs');
    const ImageTracer: any = (module as any).default ?? module;
    return ImageTracer.imagedataToSVG(imageData, {
      numberofcolors: 2,
      colorsampling: 0,
      colorquantcycles: 1,
      ltres: 1,
      qtres: 1,
      pathomit: 8,
      rightangleenhance: false,
      linefilter: false,
      strokewidth: 0,
      scale: 1,
    });
  }

  // —— XML / SVG 解析 ——
  parseSvg(text: string): SvgNode {
    const doc = new DOMParser().parseFromString(text, 'image/svg+xml');
    const root = doc.documentElement;
    if (!root) throw new CavoError('errors.notSvg');
    return elementToSvgNode(root);
  }

  serializeSvg(node: SvgNode): string {
    return svgNodeToString(node);
  }
}

/** DOM Element → 平台无关 SvgNode（递归，仅元素节点）。 */
function elementToSvgNode(element: Element): SvgNode {
  const attrs: Record<string, string> = {};
  for (const attribute of Array.from(element.attributes)) attrs[attribute.name] = attribute.value;
  const children: SvgNode[] = [];
  for (const child of Array.from(element.childNodes)) {
    if (child.nodeType === 1) children.push(elementToSvgNode(child as Element));
  }
  return { tag: element.nodeName.toLowerCase(), attrs, children };
}

/** SvgNode → XML 字符串（清洗后回写用，输出最小有效 SVG）。 */
function svgNodeToString(node: SvgNode): string {
  const attrs = Object.entries(node.attrs)
    .map(([key, value]) => `${key}="${escapeXml(value)}"`)
    .join(' ');
  const open = attrs ? `${node.tag} ${attrs}` : node.tag;
  if (node.children.length === 0) return `<${open}/>`;
  return `<${open}>${node.children.map(svgNodeToString).join('')}</${node.tag}>`;
}

function escapeXml(value: string): string {
  return value
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}
