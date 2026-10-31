// 测试环境（node + vitest）的 CorePlatform 实现。
// SVG 解析走 @xmldom/xmldom（node 无 DOMParser）；文件/字体 IO 读测试在 globalThis.window
// 塞的 cavoNative（沿用现有 text.test.ts 的 setup，断言不改）。位图解码/描摹测试未覆盖，留未实现。
import { DOMParser as XmlDOMParser } from '@xmldom/xmldom';
import type { CorePlatform, RasterImage, SvgNode } from '../core/platform';

export class TestPlatform implements CorePlatform {
  async readFile(path: string): Promise<Uint8Array> {
    const native = (globalThis as any).window?.cavoNative;
    if (!native?.readFile) throw new Error('test readFile not available');
    const file = await native.readFile(path);
    return file.data;
  }

  async fontPaths(): Promise<string[]> {
    const native = (globalThis as any).window?.cavoNative;
    if (!native?.fontPaths) return [];
    return native.fontPaths();
  }

  download(): void {
    // 测试不落盘。
  }

  async decodeImage(): Promise<RasterImage> {
    throw new Error('decodeImage not implemented in TestPlatform');
  }

  async traceBitmap(): Promise<string> {
    throw new Error('traceBitmap not implemented in TestPlatform');
  }

  parseSvg(text: string): SvgNode {
    const doc = new XmlDOMParser().parseFromString(text, 'image/svg+xml');
    const root = (doc as any).documentElement;
    if (!root) throw new Error('invalid svg');
    return elementToSvgNode(root);
  }

  serializeSvg(node: SvgNode): string {
    return svgNodeToString(node);
  }
}

function elementToSvgNode(element: any): SvgNode {
  const attrs: Record<string, string> = {};
  const attributes = element.attributes;
  if (attributes) {
    for (let i = 0; i < attributes.length; i += 1) {
      const a = attributes.item(i);
      if (a) attrs[a.name] = a.value;
    }
  }
  const children: SvgNode[] = [];
  const childNodes = element.childNodes;
  if (childNodes) {
    for (let i = 0; i < childNodes.length; i += 1) {
      const c = childNodes.item(i);
      if (c && c.nodeType === 1) children.push(elementToSvgNode(c));
    }
  }
  return { tag: String(element.nodeName).toLowerCase(), attrs, children };
}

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
