import type { Id, LaserMode, ProjectState, SceneObject } from './types';
import { resolvedLaser } from './commands';
import { geometryBounds, transformGeometry } from './geometry';
import { clampPower } from './laserLimits';

// 加工前检查（R1 + C1）：纯函数，只读 ProjectState，不生成路径。
// cam.ts 依赖本模块的 isOutputObject；本模块不依赖 cam（无环）。

export type PreflightIssueKind = 'implicit-params' | 'out-of-bounds' | 'power-clamped' | 'nothing-to-output' | 'dialect-unverified';

export interface PassGroup {
  key: string;
  mode: LaserMode;
  /** 已 clamp 到 0–100（与 CAM 实际输出一致）。 */
  power: number;
  /** mm/min（存储单位；显示换算在 UI 边界）。 */
  speed: number;
  repeat: number;
  objectIds: Id[];
  /** 组内有对象未显式设置参数（对象与图层都没有 laser，走 DEFAULT_LASER）。 */
  implicit: boolean;
}

export interface PreflightIssue {
  kind: PreflightIssueKind;
  objectIds: Id[];
  groupKey?: string;
}

export interface PreflightReport {
  groups: PassGroup[];
  issues: PreflightIssue[];
}

/** 是否参与加工：与 CAM 抽取单元的口径唯一一处定义。 */
export function isOutputObject(project: ProjectState, object: SceneObject): boolean {
  if (object.output === false) return false;
  const layer = project.scene.layers.find((item) => item.id === object.layerId);
  return Boolean(layer?.visible);
}

/** 对象或其图层显式设置过加工参数。 */
export function hasExplicitLaser(project: ProjectState, object: SceneObject): boolean {
  if (object.laser) return true;
  const layer = project.scene.layers.find((item) => item.id === object.layerId);
  return Boolean(layer?.laser);
}

/** 画布基准（D5）：对象世界包围盒必须完全落在 [0,w]×[0,h] 内。 */
function insideCanvas(project: ProjectState, object: SceneObject): boolean {
  const { width, height } = project.scene.canvas;
  const bounds = geometryBounds(transformGeometry(object.geometry, object.transform));
  if (bounds.width === 0 && bounds.height === 0) return true;
  const eps = 1e-6;
  return bounds.x >= -eps
    && bounds.y >= -eps
    && bounds.x + bounds.width <= width + eps
    && bounds.y + bounds.height <= height + eps;
}

export function groupKey(mode: LaserMode, power: number, speed: number, repeat: number): string {
  return `${mode}|${power}|${speed}|${repeat}`;
}

export function preflight(project: ProjectState): PreflightReport {
  const groups = new Map<string, PassGroup>();
  const implicitByGroup = new Map<string, Id[]>();
  const outOfBounds: Id[] = [];
  const clamped: Id[] = [];

  for (const object of project.scene.objects.values()) {
    if (!isOutputObject(project, object)) continue;
    const laser = resolvedLaser(project, object);
    const power = clampPower(laser.power);
    if (power !== laser.power) clamped.push(object.id);
    const key = groupKey(laser.mode, power, laser.speed, laser.repeat);
    let group = groups.get(key);
    if (!group) {
      group = { key, mode: laser.mode, power, speed: laser.speed, repeat: laser.repeat, objectIds: [], implicit: false };
      groups.set(key, group);
    }
    group.objectIds.push(object.id);
    if (!hasExplicitLaser(project, object)) {
      group.implicit = true;
      implicitByGroup.set(key, [...(implicitByGroup.get(key) ?? []), object.id]);
    }
    if (!insideCanvas(project, object)) outOfBounds.push(object.id);
  }

  const issues: PreflightIssue[] = [];
  if (groups.size === 0) issues.push({ kind: 'nothing-to-output', objectIds: [] });
  // xTool 方言由样例推导、未在真机上验证过：每次导出都提醒。
  if (project.scene.canvas.gcodeDialect === 'xtool') issues.push({ kind: 'dialect-unverified', objectIds: [] });
  for (const [key, ids] of implicitByGroup) issues.push({ kind: 'implicit-params', objectIds: ids, groupKey: key });
  if (outOfBounds.length > 0) issues.push({ kind: 'out-of-bounds', objectIds: outOfBounds });
  if (clamped.length > 0) issues.push({ kind: 'power-clamped', objectIds: clamped });
  return { groups: [...groups.values()], issues };
}
