import { DOMParser as XmlDOMParser } from '@xmldom/xmldom';

class DomParserShim {
  parseFromString(text: string, mime: string) {
    const document = new XmlDOMParser().parseFromString(text, mime);
    const prototype = Object.getPrototypeOf(document.documentElement);
    if (!Object.getOwnPropertyDescriptor(prototype, 'children')) {
      Object.defineProperty(prototype, 'children', {
        configurable: true,
        get(this: { childNodes?: ArrayLike<{ nodeType: number }> }) {
          return Array.from(this.childNodes ?? []).filter((node) => node.nodeType === 1);
        },
      });
    }
    return document;
  }
}

Object.defineProperty(globalThis, 'DOMParser', { value: DomParserShim, configurable: true, writable: true });
