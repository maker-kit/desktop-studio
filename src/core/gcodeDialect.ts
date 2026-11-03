import type { CanvasState, LaserJob } from './types';
import { laserJobToGcode } from './cam';
import { laserJobToXtoolGcode } from './gcodeXtool';

// G-code 方言：标准（GRBL 风格 .gcode）或 xTool（.gc，样例推导、未经真机验证）。
export type GcodeDialect = NonNullable<CanvasState['gcodeDialect']>;

export const GCODE_DIALECTS: GcodeDialect[] = ['standard', 'xtool'];

export function renderGcode(job: LaserJob, dialect: GcodeDialect = 'standard'): string {
  return dialect === 'xtool' ? laserJobToXtoolGcode(job) : laserJobToGcode(job);
}

export function gcodeFileName(dialect: GcodeDialect = 'standard'): string {
  return dialect === 'xtool' ? 'cavo-job.gc' : 'cavo-job.gcode';
}
