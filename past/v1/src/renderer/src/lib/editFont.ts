import { corePlatform } from '../../../core/platform';
import { fontMetrics } from '../../../core/loaders';

// 原地编辑文字用的网页字体：把画布用的同一个字体文件注册成 FontFace，保证所见即所得。
// .ttc（字体集合）浏览器不能直接加载，退回系统无衬线字体（大小与基线仍对齐）。

export interface EditFont {
  family: string;
  ascent: number;
  descent: number;
}

const cache = new Map<string, Promise<EditFont>>();
let counter = 0;

export function loadEditFont(path: string): Promise<EditFont> {
  let pending = cache.get(path);
  if (!pending) {
    pending = (async () => {
      const metrics = await fontMetrics(path).catch(() => ({ ascent: 0.9, descent: 0.22 }));
      let family = 'sans-serif';
      if (!/\.ttc$/i.test(path)) {
        try {
          const bytes = await corePlatform().readFile(path);
          counter += 1;
          const face = new FontFace(`cavo-edit-${counter}`, bytes.slice().buffer);
          await face.load();
          document.fonts.add(face);
          family = `"${face.family}", sans-serif`;
        } catch {
          // 加载失败就用系统字体
        }
      }
      return { family, ...metrics };
    })();
    cache.set(path, pending);
  }
  return pending;
}
