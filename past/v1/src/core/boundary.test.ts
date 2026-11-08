import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { dirname } from 'node:path';
import { describe, expect, it } from 'vitest';

// 核平台无关边界的回归防线：core 不得摸全局 DOM、不得反向依赖 UI。
// 与 src/core/tsconfig.json（无 DOM lib 门禁）互补——门禁防类型层，这里防源码层。

const coreDir = dirname(fileURLToPath(import.meta.url));

/** 递归收集 core 下的非测试 .ts 源文件。 */
function coreSourceFiles(dir: string): string[] {
  const files: string[] = [];
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const full = join(dir, entry.name);
    if (entry.isDirectory()) files.push(...coreSourceFiles(full));
    else if (entry.name.endsWith('.ts') && !entry.name.endsWith('.test.ts') && !entry.name.endsWith('.d.ts')) {
      files.push(full);
    }
  }
  return files;
}

const FORBIDDEN_GLOBALS = [
  /\bwindow\./,
  /\bdocument\./,
  /\bDOMParser\b/,
  /\bXMLSerializer\b/,
  /\bcreateImageBitmap\b/,
  /new\s+Blob\b/,
  /URL\.createObjectURL/,
];

const FORBIDDEN_IMPORTS = /from\s+['"](pixi\.js|electron|react|react-dom|\.\.\/render|\.\.\/renderer|\.\.\/shell)/;

describe('core platform-agnostic boundary', () => {
  const files = coreSourceFiles(coreDir);

  it('finds core source files to check', () => {
    expect(files.length).toBeGreaterThan(10);
  });

  it('no core source touches global DOM/browser APIs', () => {
    const offenders: string[] = [];
    for (const file of files) {
      const text = readFileSync(file, 'utf8');
      for (const pattern of FORBIDDEN_GLOBALS) {
        if (pattern.test(text)) offenders.push(`${file} :: ${pattern}`);
      }
    }
    expect(offenders).toEqual([]);
  });

  it('no core source imports UI layers', () => {
    const offenders: string[] = [];
    for (const file of files) {
      const text = readFileSync(file, 'utf8');
      if (FORBIDDEN_IMPORTS.test(text)) offenders.push(file);
    }
    expect(offenders).toEqual([]);
  });
});
