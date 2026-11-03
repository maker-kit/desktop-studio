import type { Geometry2D, LaserAttr, LaserJob, LaserPass, Point, ProjectState, SceneState } from './types';
import { flattenClosed, geometryBounds, transformGeometry } from './geometry';
import { resolvedLaser } from './commands';
import { offsetGeometry } from './geometryOps';
import { corePlatform } from './platform';
import { ditherJarvis, rasterScan, rgbaToGray, DEFAULT_RASTER_MAP, type RasterSource } from './raster';
import { applyImageAdjust, isIdentityAdjust } from './imageOps';
import { clampPower, lineInterval } from './laserLimits';
import { isOutputObject } from './preflight';

/**
 * G-code 主轴/激光 S 量程上限（power 100% → S_MAX）。
 * 抽成常量为将来机型适配留口子；当前值与历史 `power * 10` 等价（0–1000），不改行为。
 */
export const S_MAX = 1000;

export interface ILaserCAM {
  generate(state: SceneState): LaserJob;
}

export class ClipperLaserCAM implements ILaserCAM {
  generate(state: SceneState): LaserJob {
    return generateLaserJob({ scene: state, assets: new Map() });
  }
}

export const laserCAM: ILaserCAM = new ClipperLaserCAM();

/** 单对象加工输入（纯数据：已在世界坐标的几何 + 解析后的 laser 参数）。供 Worker 下沉复用。 */
export interface CamUnit {
  worldGeometry: Geometry2D;
  laser: LaserAttr;
  sourceObjectId: string;
  /** 真 2.5D 栅格源（仅位图对象在 raster 模式时填充；纯数据可传 Worker）。 */
  raster?: RasterSource;
}

/**
 * 单对象 → LaserPass 的纯函数（无 project 依赖）。
 * 从 generateLaserJob 提取，逻辑不变；主线程与 Worker 共用此核心。
 * 返回 null 表示该对象无可加工路径（跳过）。
 */
export function buildPass(unit: CamUnit, order: number): LaserPass | null {
  const { worldGeometry } = unit;
  // 防御外部数据（.cavo、未经 UI 的 Command）：功率一律压回 0–100。
  const laser = { ...unit.laser, power: clampPower(unit.laser.power) };

  // 真 2.5D：逐像素灰度→功率调制。需栅格源，缺则跳过（无可加工数据）。
  if (laser.mode === 'raster') {
    if (!unit.raster) return null;
    const map = {
      ...DEFAULT_RASTER_MAP,
      maxPower: laser.power,
      gamma: laser.rasterGamma ?? DEFAULT_RASTER_MAP.gamma,
      white: laser.rasterWhite ?? DEFAULT_RASTER_MAP.white,
    };
    const rows = rasterScan(unit.raster, map, lineInterval(laser), laser.scanMode ?? 'bi');
    if (rows.length === 0) return null;
    return {
      mode: 'raster',
      paths: [],
      rasterRows: rows,
      power: laser.power,
      speed: laser.speed,
      repeat: laser.repeat,
      zOffset: laser.zOffset ?? 0,
      airAssist: laser.airAssist ?? true,
      scanMode: laser.scanMode ?? 'bi',
      resumeFromBreak: laser.resumeFromBreak ?? false,
      sourceObjectIds: [unit.sourceObjectId],
      order,
    };
  }

  const grayscale = Math.max(0, Math.min(100, laser.grayscale ?? 100));
  const power = laser.mode === 'cut' ? laser.power : Math.round(laser.power * (grayscale / 100));
  const overcut = Math.max(0, laser.overcut ?? 0);
  let paths: Point[][] = [];
  if (laser.mode === 'cut' || laser.mode === 'engrave-line') {
    const kerf = laser.mode === 'cut' ? Math.max(0, laser.kerf ?? 0) : 0;
    const outline = kerf > 0 ? offsetGeometry(worldGeometry, kerf / 2) : worldGeometry;
    paths = flattenClosed(outline).map((contour) => applyOvercut(closePath(contour), overcut));
    if (outline.open.length > 0) {
      paths.push(...outline.open.map((path) => path.map((point) => ({ ...point }))));
    }
  } else {
    paths = hatchGeometry(worldGeometry, lineInterval(laser));
  }
  paths = laser.mode === 'cut'
    ? orderCutPaths(paths)
    : sortPaths(paths, laser.scanMode !== 'uni');
  if (paths.length === 0) return null;
  const repeat = laser.mode === 'depth'
    ? Math.max(laser.repeat, Math.ceil(Math.max(0, laser.depth ?? 0) / 0.1))
    : laser.repeat;
  return {
    mode: laser.mode,
    paths,
    power,
    speed: laser.speed,
    repeat,
    depth: laser.mode === 'depth' ? (laser.depth ?? 0) : undefined,
    kerf: laser.mode === 'cut' ? Math.max(0, laser.kerf ?? 0) : undefined,
    zOffset: laser.zOffset ?? 0,
    airAssist: laser.airAssist ?? true,
    scanMode: laser.scanMode ?? 'bi',
    overcut: laser.mode === 'cut' ? overcut : undefined,
    resumeFromBreak: laser.resumeFromBreak ?? false,
    sourceObjectIds: [unit.sourceObjectId],
    order,
  };
}

/** 从 SceneState 抽出 CAM 所需的纯数据单元（主线程用；可序列化传 Worker）。 */
export function extractCamUnits(project: ProjectState): CamUnit[] {
  const units: CamUnit[] = [];
  for (const object of project.scene.objects.values()) {
    if (!isOutputObject(project, object)) continue;
    units.push({
      worldGeometry: transformGeometry(object.geometry, object.transform),
      laser: resolvedLaser(project, object),
      sourceObjectId: object.id,
    });
  }
  return units;
}

/**
 * 异步版抽取：为 raster 模式的位图对象解码灰度栅格填入 CamUnit。
 * 非 raster 对象与同步版等价。解码走平台 decodeImage（平台无关）。
 * 用在导出/预览前（已是 async 链路）；产出的 units 可直接喂 Worker。
 */
export async function extractCamUnitsWithRaster(project: ProjectState): Promise<CamUnit[]> {
  const units = extractCamUnits(project);
  for (const unit of units) {
    if (unit.laser.mode !== 'raster') continue;
    const object = project.scene.objects.get(unit.sourceObjectId);
    const assetId = object?.sourceAssetId;
    const asset = assetId ? project.assets.get(assetId) : undefined;
    if (!asset) continue; // 无源位图，buildPass 会跳过该 unit
    const image = await corePlatform().decodeImage(asset.bytes, asset.mime);
    // R9e：取灰度前应用对象的图像调节，保证加工与画布所见一致。
    const rgba = isIdentityAdjust(object?.imageAdjust)
      ? image.rgba
      : applyImageAdjust(image.rgba, object!.imageAdjust!, image.width);
    const luminance = rgbaToGray(rgba, image.width, image.height);
    const gray = unit.laser.ditherMode === 'jarvis' ? ditherJarvis(luminance, image.width, image.height) : luminance;
    unit.raster = {
      width: image.width,
      height: image.height,
      gray,
      worldRect: geometryBounds(unit.worldGeometry),
    };
  }
  return units;
}

/**
 * 加工顺序（C2）：先雕后切，切割内先内后外。
 * 外轮廓先切断，零件会掉落或移位，之后的雕刻/内孔就会错位，造成废件。
 * - 非切割单元在前，切割单元在后；同类内保持插入顺序（稳定排序）。
 * - 切割单元按包含深度降序：被越多切割单元包围盒包含者越先切。
 */
export function orderUnits(units: CamUnit[]): CamUnit[] {
  const engrave = units.filter((unit) => unit.laser.mode !== 'cut');
  const cuts = units.filter((unit) => unit.laser.mode === 'cut');
  const bounds = cuts.map((unit) => geometryBounds(unit.worldGeometry));
  const depth = bounds.map((inner, index) =>
    bounds.filter((outer, other) => other !== index && containsRect(outer, inner)).length,
  );
  const orderedCuts = cuts
    .map((unit, index) => ({ unit, index, depth: depth[index] }))
    .sort((a, b) => b.depth - a.depth || a.index - b.index)
    .map((entry) => entry.unit);
  return [...engrave, ...orderedCuts];
}

/** 由纯数据单元生成 LaserJob（Worker 与主线程共用）。 */
export function generateLaserJobFromUnits(units: CamUnit[]): LaserJob {
  const passes: LaserPass[] = [];
  let order = 0;
  for (const unit of orderUnits(units)) {
    const pass = buildPass(unit, order);
    if (pass) {
      passes.push(pass);
      order += 1;
    }
  }
  return { passes, createdAt: new Date().toISOString() };
}

export function generateLaserJob(project: ProjectState): LaserJob {
  return generateLaserJobFromUnits(extractCamUnits(project));
}

export function laserJobToGcode(job: LaserJob): string {
  const lines: string[] = [
    '; Cavo laser job',
    `; generated ${job.createdAt}`,
    'G21 ; millimeters',
    'G90 ; absolute positioning',
    'G94 ; feed in mm/min',
    'M5 ; laser off',
  ];
  for (const pass of job.passes) {
    lines.push('', `; pass ${pass.order + 1} ${pass.mode} power=${pass.power} speed=${pass.speed} repeat=${pass.repeat}`);
    if (pass.resumeFromBreak) lines.push('; resume-from-break');
    if (pass.airAssist ?? true) lines.push('M8 ; air assist on');
    const zOffset = pass.zOffset ?? 0;
    if (zOffset !== 0) lines.push(`G0 Z${format(zOffset)}`);

    // 真 2.5D 栅格雕刻：逐行逐段输出变功率 S（一行内 S 随灰度变化）。
    if (pass.rasterRows && pass.rasterRows.length > 0) {
      for (let repeat = 0; repeat < pass.repeat; repeat += 1) {
        for (const row of pass.rasterRows) {
          for (const seg of row.segments) {
            lines.push(`G0 X${format(seg.x0)} Y${format(row.y)}`);
            lines.push(`M3 S${Math.round((seg.power / 100) * S_MAX)}`);
            lines.push(`G1 X${format(seg.x1)} Y${format(row.y)} F${Math.round(pass.speed)}`);
            lines.push('M5');
          }
        }
      }
      if (zOffset !== 0) lines.push('G0 Z0');
      if (pass.airAssist ?? true) lines.push('M9 ; air assist off');
      continue;
    }

    for (let repeat = 0; repeat < pass.repeat; repeat += 1) {
      for (const path of pass.paths) {
        if (path.length < 2) continue;
        const first = path[0];
        lines.push(`G0 X${format(first.x)} Y${format(first.y)}`);
        lines.push(`M3 S${Math.round((pass.power / 100) * S_MAX)}`);
        for (let index = 1; index < path.length; index += 1) {
          const point = path[index];
          lines.push(`G1 X${format(point.x)} Y${format(point.y)} F${Math.round(pass.speed)}`);
        }
        lines.push('M5');
      }
    }
    if (zOffset !== 0) lines.push('G0 Z0');
    if (pass.airAssist ?? true) lines.push('M9 ; air assist off');
  }
  lines.push('M5', 'G0 X0 Y0', '; end');
  return lines.join('\n') + '\n';
}

function format(value: number): string {
  const fixed = value.toFixed(3);
  return fixed.replace(/(\.\d*?[1-9])0+$|\.0+$/, '$1');
}

function closePath(contour: Point[]): Point[] {
  if (contour.length === 0) return [];
  const first = contour[0];
  const last = contour[contour.length - 1];
  if (Math.hypot(first.x - last.x, first.y - last.y) > 1e-5) return [...contour, { ...first }];
  return contour.map((point) => ({ ...point }));
}

function hatchGeometry(geometry: ReturnType<typeof transformGeometry>, spacing: number): Point[][] {
  const contours = flattenClosed(geometry);
  if (contours.length === 0) return [];
  const bounds = geometryBounds(geometry);
  const paths: Point[][] = [];
  const safeSpacing = Math.max(0.05, spacing);
  for (let y = bounds.y + safeSpacing / 2; y < bounds.y + bounds.height; y += safeSpacing) {
    const intersections: number[] = [];
    for (const contour of contours) {
      for (let index = 0; index < contour.length; index += 1) {
        const a = contour[index];
        const b = contour[(index + 1) % contour.length];
        if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
          intersections.push(a.x + ((y - a.y) * (b.x - a.x)) / (b.y - a.y));
        }
      }
    }
    intersections.sort((a, b) => a - b);
    for (let index = 0; index + 1 < intersections.length; index += 2) {
      if (intersections[index + 1] - intersections[index] > 0.01) {
        paths.push([{ x: intersections[index], y }, { x: intersections[index + 1], y }]);
      }
    }
  }
  return paths;
}

function applyOvercut(path: Point[], overcut: number): Point[] {
  if (overcut <= 0 || path.length < 3) return path;
  const first = path[0];
  const last = path[path.length - 1];
  if (Math.hypot(first.x - last.x, first.y - last.y) > 1e-5) return path;
  const previous = path[path.length - 2];
  const dx = first.x - previous.x;
  const dy = first.y - previous.y;
  const length = Math.hypot(dx, dy);
  if (length < 1e-6) return path;
  return [...path, { x: first.x + (dx / length) * overcut, y: first.y + (dy / length) * overcut }];
}

function sortPaths(paths: Point[][], allowFlip = true): Point[][] {
  const remaining = [...paths];
  const result: Point[][] = [];
  let cursor: Point = { x: 0, y: 0 };
  while (remaining.length > 0) {
    let bestIndex = 0;
    let bestDistance = Number.POSITIVE_INFINITY;
    for (let index = 0; index < remaining.length; index += 1) {
      const first = remaining[index][0];
      const last = remaining[index][remaining[index].length - 1];
      const distance = Math.min(distanceBetween(cursor, first), distanceBetween(cursor, last));
      if (distance < bestDistance) {
        bestDistance = distance;
        bestIndex = index;
      }
    }
    const next = remaining.splice(bestIndex, 1)[0];
    const first = next[0];
    const last = next[next.length - 1];
    if (allowFlip && distanceBetween(cursor, last) < distanceBetween(cursor, first)) next.reverse();
    result.push(next);
    cursor = next[next.length - 1];
  }
  return result;
}

type Bounds = { x: number; y: number; width: number; height: number };

/** outer 的包围盒严格大于且完全覆盖 inner。 */
function containsRect(outer: Bounds, inner: Bounds): boolean {
  const eps = 1e-6;
  return outer.width * outer.height > inner.width * inner.height + eps
    && outer.x <= inner.x + eps
    && outer.y <= inner.y + eps
    && outer.x + outer.width >= inner.x + inner.width - eps
    && outer.y + outer.height >= inner.y + inner.height - eps;
}

function pathBounds(path: Point[]): Bounds {
  const xs = path.map((point) => point.x);
  const ys = path.map((point) => point.y);
  const x = Math.min(...xs);
  const y = Math.min(...ys);
  return { x, y, width: Math.max(...xs) - x, height: Math.max(...ys) - y };
}

/** 同一切割 pass 内：先切被包含的轮廓（内孔），再切外轮廓；同深度内按最近邻排序。 */
function orderCutPaths(paths: Point[][]): Point[][] {
  const bounds = paths.map(pathBounds);
  const depth = bounds.map((inner, index) =>
    bounds.filter((outer, other) => other !== index && containsRect(outer, inner)).length,
  );
  const levels = [...new Set(depth)].sort((a, b) => b - a);
  return levels.flatMap((level) => sortPaths(paths.filter((_path, index) => depth[index] === level)));
}

function distanceBetween(a: Point, b: Point): number {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

export function previewJobBounds(job: LaserJob) {
  const points = job.passes.flatMap((pass) => {
    const vector = pass.paths.flat();
    const raster = (pass.rasterRows ?? []).flatMap((row) =>
      row.segments.flatMap((seg) => [{ x: seg.x0, y: row.y }, { x: seg.x1, y: row.y }]),
    );
    return [...vector, ...raster];
  });
  if (points.length === 0) return { x: 0, y: 0, width: 0, height: 0 };
  const xs = points.map((point) => point.x);
  const ys = points.map((point) => point.y);
  return {
    x: Math.min(...xs),
    y: Math.min(...ys),
    width: Math.max(...xs) - Math.min(...xs),
    height: Math.max(...ys) - Math.min(...ys),
  };
}
