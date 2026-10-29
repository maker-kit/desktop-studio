// 计算 Worker 协议：主线程 ↔ 计算 Worker 之间只传纯数据。
// 本质：不改算法，只换"在哪跑"。几何用 Geometry2D（纯数据：Point[] / ContourNode）。
//
// 本期（v4 首刀）下沉：布尔(boolean) + 偏移(offset)——它们是高频、同步卡 UI 的
// 几何重计算，数据边界干净（Geometry2D 进出），调用点已是 async。
// CAM / 位图描摹的下沉留后续子项（CAM 深依赖 resolvedLaser + 内部 offset；
// 描摹需 Worker 内 OffscreenCanvas 环境改造），不在本刀强推。

import type { Geometry2D, LaserJob } from '../core/types';
import type { CamUnit } from '../core/cam';
import type { ImageAdjustOps } from '../core/imageOps';

export type BooleanOp = 'union' | 'intersect' | 'difference';

/** 布尔：传各对象的世界坐标几何（主线程已 transformGeometry）。 */
export interface BooleanPayload {
  geometries: Geometry2D[];
  op: BooleanOp;
}

export interface OffsetPayload {
  geometry: Geometry2D;
  delta: number;
}

/** CAM：传各对象的纯数据单元（主线程 extractCamUnits 产出），Worker 生成 LaserJob。 */
export interface CamPayload {
  units: CamUnit[];
}

/**
 * 图像调节：主线程把位图解码成 RGBA → Worker 逐像素算 → 返回调整后 RGBA。
 * 纯数组运算，rgba 走 Transferable（ArrayBuffer）避免拷贝。
 */
export interface ImageAdjustPayload {
  rgba: Uint8Array;
  width: number;
  height: number;
  ops: ImageAdjustOps;
}

export interface ImageAdjustResult {
  rgba: Uint8Array;
  width: number;
  height: number;
}

export type WorkerTask =
  | { type: 'boolean'; payload: BooleanPayload }
  | { type: 'offset'; payload: OffsetPayload }
  | { type: 'cam'; payload: CamPayload }
  | { type: 'imageAdjust'; payload: ImageAdjustPayload };

export interface WorkerRequest {
  id: number;
  task: WorkerTask;
}

export type WorkerResponse =
  | { id: number; ok: true; result: Geometry2D | LaserJob | ImageAdjustResult }
  | { id: number; ok: false; error: string };

/** 结果类型映射，供客户端做类型收窄。 */
export type ResultFor<T extends WorkerTask['type']> =
  T extends 'boolean' ? Geometry2D :
  T extends 'offset' ? Geometry2D :
  T extends 'cam' ? LaserJob :
  T extends 'imageAdjust' ? ImageAdjustResult :
  never;
