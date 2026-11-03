import type { LaserJob, LaserPass, Point } from './types';
import { S_MAX } from './cam';
import { clampPower } from './laserLimits';

// xTool G-code 方言（.gc）。
//
// 依据：xTool Studio 1.7.30 导出的 3 个样例（3mm 亚克力：切割 / 线条雕刻 / 填充雕刻，
// CO2 机型，幅面 915×458），见 物料/xtools-gcode/。可确认的规则：
// - S = 功率% × 10（0–1000，与 powerFactor 一致），F = mm/min，绝对坐标 mm，M4 动态功率；
// - 每个加工块：VECTOR（切割 M2519 S3、线条雕刻 S1）或 BITMAP（填充/图像雕刻 S4）；
// - 填充：沿扫描行 G1 移动，S 在 0 与功率之间切换，两端带 overscan。
// 含义未确认、按样例原样复制的值都集中在 XTOOL_SAMPLE_PROFILE（M9043 / M15 / M2516 /
// M32 / M540 / 平台 V 轴 / overscan）。**未经真机验证。**

export interface XtoolProfile {
  /** 机器幅面 mm（文件头 gc.size）。 */
  bed: { w: number; h: number };
  /** 焦距 mm：每块开始 G0 Z。 */
  focalLen: number;
  /** 升降平台 V 轴位置（切割 / 雕刻样例不同）。 */
  platformV: { cut: number; engrave: number };
  /** 文件头 G198 P76 "M9043 …"（切割 / 雕刻样例不同）。 */
  m9043: { cut: string; engrave: string };
  /** 块内 M15 S…（切割 / 雕刻样例不同）。 */
  m15: { cut: number; engrave: number };
  /** 切割块开头 M2516 A…（雕刻块没有）。 */
  cutM2516: number;
  /** 块头加速度设置（切割 / 其余）。 */
  headAccel: { cut: string[]; other: string[] };
  /** 位图扫描两端的 overscan mm。 */
  overscan: number;
  /** 空程速度 mm/min。 */
  travelFeed: number;
}

export const XTOOL_SAMPLE_PROFILE: XtoolProfile = {
  bed: { w: 915, h: 458 },
  focalLen: 39.9,
  platformV: { cut: 181.10000900000003, engrave: 180.500006 },
  m9043: { cut: 'M9043 H55 I55 J55 K583 L55 M55', engrave: 'M9043 H5 I5 J5 K194 L5 M5' },
  m15: { cut: 77, engrave: 64 },
  cutM2516: 80,
  headAccel: {
    cut: ['M32X1000Y1000', 'M540X200000Y200000'],
    other: ['M32X19600Y500', 'M540X350000Y200000'],
  },
  overscan: 18.917,
  travelFeed: 30000,
};

const MODE_ID: Record<LaserPass['mode'], number> = {
  cut: 3,
  'engrave-line': 1,
  engrave: 4,
  depth: 4,
  raster: 4,
};

// 坐标固定 3 位小数（样例为 Z39.900、X66.856）。
const n = (value: number) => value.toFixed(3);

const sOf = (power: number) => Math.round((clampPower(power) / 100) * S_MAX);

function isVector(pass: LaserPass): boolean {
  return pass.mode === 'cut' || pass.mode === 'engrave-line';
}

/** 填充/图像雕刻统一成扫描行：hatch 的两点线段按 y 归行；raster 直接用变功率行。 */
function scanRows(pass: LaserPass): Array<{ y: number; segments: Array<{ x0: number; x1: number; power: number }> }> {
  if (pass.rasterRows && pass.rasterRows.length > 0) {
    return pass.rasterRows.map((row) => ({
      y: row.y,
      segments: row.segments
        .map((seg) => ({ x0: Math.min(seg.x0, seg.x1), x1: Math.max(seg.x0, seg.x1), power: seg.power }))
        .sort((a, b) => a.x0 - b.x0),
    }));
  }
  const byY = new Map<number, Array<{ x0: number; x1: number; power: number }>>();
  for (const path of pass.paths) {
    if (path.length < 2) continue;
    const y = Math.round(path[0].y * 1000) / 1000;
    const x0 = Math.min(path[0].x, path[path.length - 1].x);
    const x1 = Math.max(path[0].x, path[path.length - 1].x);
    byY.set(y, [...(byY.get(y) ?? []), { x0, x1, power: pass.power }]);
  }
  return [...byY.entries()]
    .sort((a, b) => a[0] - b[0])
    .map(([y, segments]) => ({ y, segments: segments.sort((a, b) => a.x0 - b.x0) }));
}

function blockHeader(pass: LaserPass, profile: XtoolProfile): string[] {
  const cut = pass.mode === 'cut';
  const vector = isVector(pass);
  const lines = vector
    ? ['', '', '', '# P100 VECTOR HEAD', cut ? `M2516 A${profile.cutM2516}` : '', 'G4 P0.1', 'G90', ...(cut ? profile.headAccel.cut : profile.headAccel.other), '# motion_start', '']
    : ['', '', '# P100 BITMAP HEAD', '', 'G4 P0.1', ...profile.headAccel.other, '', '', '', '# motion_start'];
  const blockConfig = vector
    ? { powerFactor: clampPower(pass.power) / 100, isVector: true, useOffset: true, offset: {} }
    : {
        powerFactor: clampPower(pass.power) / 100,
        density: (1 / Math.max(0.01, lineSpacing(pass))).toFixed(2),
        power: [0, 100],
        bitmapMode: 'grayscale',
        useOffset: true,
        offset: {},
        isVector: false,
      };
  return [
    ...lines,
    `# blockConfig=${JSON.stringify(blockConfig)}`,
    `M2519S${MODE_ID[pass.mode]}T0`,
    'M2627 S1.0',
    `G0 V${cut ? profile.platformV.cut : profile.platformV.engrave} F2400`,
    `G0 F${profile.travelFeed}`,
    '',
    'M32X19600Y1000',
    'M540X200000Y200000',
    '',
    '',
    `M15 S${cut ? profile.m15.cut : profile.m15.engrave}`,
    'M2509 B1',
    '  ',
  ];
}

function lineSpacing(pass: LaserPass): number {
  const rows = scanRows(pass);
  if (rows.length < 2) return 0.1;
  return Math.abs(rows[1].y - rows[0].y) || 0.1;
}

function vectorBody(pass: LaserPass, profile: XtoolProfile): string[] {
  const out: string[] = [];
  const s = sOf(pass.power);
  const feed = Math.round(pass.speed);
  pass.paths.forEach((path: Point[], index) => {
    if (path.length < 2) return;
    const start = `G0X${n(path[0].x)}Y${n(path[0].y)}`;
    // 轮廓之间空移前先把功率置 0：不假设 G0 会自动关光（各方言不同，见 xtool-gcode-command-reference §2/§6）。
    // 用样例里出现过的 S0 写法；第一条轮廓前本来就是 S0（文件头 M4 S0），与样例逐字节一致。
    if (index > 0) out.push('G1S0');
    out.push(start);
    if (index === 0) out.push(`G0Z${n(profile.focalLen)}`, start);
    out.push(`G1X${n(path[1].x)}Y${n(path[1].y)}S${s}F${feed}`);
    for (const point of path.slice(2)) out.push(`G1X${n(point.x)}Y${n(point.y)}`);
  });
  return out;
}

function bitmapBody(pass: LaserPass, profile: XtoolProfile): string[] {
  const rows = scanRows(pass).filter((row) => row.segments.length > 0);
  if (rows.length === 0) return [];
  const out: string[] = ['', '', `G1F${Math.round(pass.speed)}S0`];
  let current = 0;
  const move = (x: number, power: number, y?: number) => {
    const s = sOf(power);
    const parts = [`G1${y === undefined ? '' : `Y${n(y)}`}`];
    if (y === undefined) parts.push(`X${n(x)}`);
    if (s !== current) parts.push(`S${s}`);
    current = s;
    out.push(parts.join(''));
  };
  rows.forEach((row, index) => {
    const forward = index % 2 === 0;
    const segments = forward ? row.segments : [...row.segments].reverse();
    const left = row.segments[0].x0 - profile.overscan;
    const right = row.segments[row.segments.length - 1].x1 + profile.overscan;
    const begin = forward ? left : right;
    if (index === 0) {
      out.push(`G0X${n(begin)}Y${n(row.y)}`, `G0Z${n(profile.focalLen)}`);
    } else {
      move(0, 0, row.y);
    }
    for (const seg of segments) {
      const [from, to] = forward ? [seg.x0, seg.x1] : [seg.x1, seg.x0];
      move(from, 0);
      move(to, seg.power);
    }
    move(forward ? right : left, 0);
  });
  return out;
}

/** LaserJob → xTool .gc 文本。now 可注入（测试用）。 */
export function laserJobToXtoolGcode(job: LaserJob, profile: XtoolProfile = XTOOL_SAMPLE_PROFILE, now = new Date()): string {
  const first = job.passes[0];
  const anyCut = job.passes.some((pass) => pass.mode === 'cut');
  const stamp = [now.getFullYear(), now.getMonth() + 1, now.getDate(), now.getHours(), now.getMinutes(), now.getSeconds()]
    .map((value, index) => (index === 0 ? String(value) : String(value).padStart(2, '0')))
    .join('_');
  const lines: string[] = [
    `# date=${stamp}`,
    '# version=cavo',
    '# algorithmVersion=cavo',
    `# gc=${JSON.stringify({ size: profile.bed })}`,
    '# gc={"offset":{"x":0,"y":0}}',
    '# gc={"start":{"x":0,"y":0.0000}}',
    '# gc={"keys":["x","y"],"rm":1,"is3DMode":false}',
    '# timeConfig={"vectorAccel":420,"bitmapAccel":3200,"thresholdAngle":174}',
    'G90',
    'G0 F3000',
    '',
    '# P100 HEAD',
    '#co2 laser',
    'M2518S2',
    '  ',
    '# WorkingInfo={"mode":"LIFTING_PLATFORM_PROCESS"}',
    `# WorkingInfo={"focalLen":${profile.focalLen}}`,
    `# WorkingInfo={"speed":${first ? Math.round(first.speed / 60) : 0}}`,
    `# WorkingInfo={"power":${first ? Math.round(clampPower(first.power)) : 0}}`,
    'G198 P84 "M9033 V30"',
    'M9064 B3',
    'G198 P70 "M9064 B3"',
    'G198 P78 "M9064 B3"',
    'M9039 C4',
    'G198 P69 "M9039 C4"',
    'G198 P76 "M9039 V25"',
    `G198 P76 "${anyCut ? profile.m9043.cut : profile.m9043.engrave}"`,
    'M32X19600Y500',
    `G0 V${anyCut ? profile.platformV.cut : profile.platformV.engrave} F2400`,
    'G4 P1',
    `G0 F${profile.travelFeed}`,
    'G0 X0 Y0',
    'G0 U0',
    'M4 S0',
    'G1 F1000',
    'M19 S1',
    'M18 S0',
    'M541 S1',
  ];
  for (const pass of job.passes) {
    for (let repeat = 0; repeat < Math.max(1, pass.repeat); repeat += 1) {
      lines.push(...blockHeader(pass, profile));
      if (isVector(pass)) {
        lines.push(...vectorBody(pass, profile), '# P100 VECTOR TAIL', '# motion_end');
      } else {
        lines.push(...bitmapBody(pass, profile), '# P100 BITMAP TAIL', '# motion_end', '');
      }
    }
  }
  lines.push(
    '# END',
    '# P100 TAIL',
    'G4 P0.1',
    'G90',
    'G0 S0',
    'M3 S0',
    'G0 V0 F2400',
    'G0 Z0',
    `G0 X0 Y0 F${profile.travelFeed}`,
    'G0 U0 F12000',
    'G0 F10000',
    'G1 F10000',
    'M109 S0',
    'M6 P1',
  );
  return `${lines.join('\n')}\n`;
}
