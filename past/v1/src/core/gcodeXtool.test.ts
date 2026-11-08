import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { describe, expect, it } from 'vitest';
import type { LaserJob, LaserPass } from './types';
import { laserJobToXtoolGcode } from './gcodeXtool';
import { gcodeFileName, renderGcode } from './gcodeDialect';

// 样例：xTool Studio 1.7.30 导出的 3mm 亚克力 切割 / 线条雕刻 / 填充雕刻（同一个矩形）。
const sample = (name: string) => readFileSync(join(__dirname, '__fixtures__/xtool', `${name}.gc`), 'utf8');

/** 取 “# P100 VECTOR/BITMAP HEAD” 前的空行起到 “# END” 之前的整个加工块。 */
function block(text: string): string {
  const lines = text.split('\n');
  const start = lines.findIndex((line) => line === 'M541 S1') + 1;
  const end = lines.findIndex((line) => line === '# END');
  return lines.slice(start, end).join('\n');
}

const rect = [
  { x: 66.856, y: 81.323 },
  { x: 99.824, y: 81.323 },
  { x: 99.824, y: 116.175 },
  { x: 66.856, y: 116.175 },
  { x: 66.856, y: 81.323 },
];

const pass = (overrides: Partial<LaserPass>): LaserPass => ({
  mode: 'cut', paths: [rect], power: 80, speed: 1500, repeat: 1, sourceObjectIds: ['a'], order: 0, ...overrides,
});
const job = (p: LaserPass): LaserJob => ({ passes: [p], createdAt: '2026-01-01T00:00:00Z' });

describe('xTool G-code dialect', () => {
  it('reproduces the sample cut block byte for byte', () => {
    expect(block(laserJobToXtoolGcode(job(pass({}))))).toBe(block(sample('cut')));
  });

  it('reproduces the sample line-engrave block byte for byte', () => {
    const out = laserJobToXtoolGcode(job(pass({ mode: 'engrave-line', power: 15, speed: 12000 })));
    expect(block(out)).toBe(block(sample('line')));
  });

  it('reproduces the sample fill block byte for byte (697 scan rows, overscan, S toggling)', () => {
    const rasterRows = Array.from({ length: 697 }, (_value, index) => ({
      y: Math.round((81.323 + index * 0.05) * 1000) / 1000,
      segments: [{ x0: 66.856, x1: 99.856, power: 10 }],
    }));
    const out = laserJobToXtoolGcode(job(pass({ mode: 'raster', paths: [], rasterRows, power: 10, speed: 30000 })));
    expect(block(out)).toBe(block(sample('fill')));
  });

  it('keeps the sample file frame (header machine setup, tail) and clamps power', () => {
    const out = laserJobToXtoolGcode(job(pass({ power: 150 })));
    const lines = out.split('\n');
    expect(lines).toContain('M4 S0');
    expect(lines).toContain('G198 P76 "M9043 H55 I55 J55 K583 L55 M55"');
    expect(out.trimEnd().endsWith('M6 P1')).toBe(true);
    expect(out).toContain('S1000F1500');
    expect(out).not.toContain('S1500');
  });

  it('sets power to zero before travelling between contours', () => {
    const second = rect.map((point) => ({ x: point.x + 50, y: point.y }));
    const lines = laserJobToXtoolGcode(job(pass({ paths: [rect, second] }))).split('\n');
    const travel = lines.indexOf('G0X116.856Y81.323');
    expect(lines[travel - 1]).toBe('G1S0');
    expect(lines[travel + 1]).toBe('G1X149.824Y81.323S800F1500');
  });

  it('selects the dialect and file extension', () => {
    expect(renderGcode(job(pass({})), 'standard')).toContain('G21 ; millimeters');
    expect(renderGcode(job(pass({})), 'xtool')).toContain('# P100 VECTOR HEAD');
    expect(gcodeFileName('xtool')).toBe('cavo-job.gc');
    expect(gcodeFileName()).toBe('cavo-job.gcode');
  });
});

describe('xTool dialect as a project setting', () => {
  it('is saved with the project, undoable, and always flagged by the preflight', async () => {
    const { SceneStore } = await import('./store');
    const { SetGcodeDialectCommand } = await import('./jobCommands');
    const { preflight } = await import('./preflight');
    const { loadCavo, saveCavo } = await import('./project');
    const store = new SceneStore();
    store.execute(new SetGcodeDialectCommand('xtool'));
    expect(loadCavo(saveCavo(store.project)).project.scene.canvas.gcodeDialect).toBe('xtool');
    expect(preflight(store.project).issues.map((issue) => issue.kind)).toContain('dialect-unverified');
    store.undo();
    expect(store.scene.canvas.gcodeDialect).toBeUndefined();
  });
});
