// 主线程瘦客户端：发任务、按 id 配对回执、返回 Promise。
// 若 Worker 不可用（测试 jsdom / 环境不支持），降级为主线程同步算（degraded），保证不崩。

import type { Geometry2D, LaserJob } from '../core/types';
import { booleanGeometries, offsetGeometry, initGeometryOps } from '../core/geometryOps';
import { generateLaserJobFromUnits, type CamUnit } from '../core/cam';
import { applyImageAdjust, type ImageAdjustOps } from '../core/imageOps';
import { loadClipperBinary } from '../clipperBinary';
import type { BooleanOp, ImageAdjustResult, ResultFor, WorkerRequest, WorkerResponse, WorkerTask } from './protocol';

type AnyResult = Geometry2D | LaserJob | ImageAdjustResult;

interface Pending {
  resolve: (value: AnyResult) => void;
  reject: (error: Error) => void;
}

class ComputeClient {
  private worker: Worker | null = null;
  private degraded = false;
  private nextId = 1;
  private readonly pending = new Map<number, Pending>();

  private ensureWorker(): Worker | null {
    if (this.degraded) return null;
    if (this.worker) return this.worker;
    try {
      // Vite 识别的 Worker 构造写法；打包/HMR 由构建处理。
      this.worker = new Worker(new URL('./computeWorker.ts', import.meta.url), { type: 'module' });
      this.worker.onmessage = (event: MessageEvent<WorkerResponse>) => this.onMessage(event.data);
      this.worker.onerror = () => this.fallback();
      return this.worker;
    } catch {
      this.fallback();
      return null;
    }
  }

  private fallback(): void {
    this.degraded = true;
    if (this.worker) {
      try { this.worker.terminate(); } catch { /* ignore */ }
      this.worker = null;
    }
    // 对所有在途请求，改走主线程本地算（在 run 的 catch 外无法重放，故此处仅标记；
    // 新请求会直接走 degraded 分支。在途请求由 onerror 后的本地重算覆盖——见 run）。
  }

  private onMessage(response: WorkerResponse): void {
    const entry = this.pending.get(response.id);
    if (!entry) return;
    this.pending.delete(response.id);
    if (response.ok) entry.resolve(response.result);
    else entry.reject(new Error(response.error));
  }

  /** 主线程本地同步算（degraded / fallback 路径）。与 Worker 内走同一算法。 */
  private async local(task: WorkerTask): Promise<AnyResult> {
    if (task.type === 'cam') return generateLaserJobFromUnits(task.payload.units);
    if (task.type === 'imageAdjust') {
      const { rgba, width, height, ops } = task.payload;
      return { rgba: applyImageAdjust(rgba, ops, width), width, height };
    }
    await initGeometryOps(loadClipperBinary());
    if (task.type === 'boolean') return booleanGeometries(task.payload.geometries, task.payload.op);
    return offsetGeometry(task.payload.geometry, task.payload.delta);
  }

  async run<T extends WorkerTask>(task: T): Promise<ResultFor<T['type']>> {
    const worker = this.ensureWorker();
    if (!worker) {
      return (await this.local(task)) as ResultFor<T['type']>;
    }
    const id = this.nextId++;
    const request: WorkerRequest = { id, task };
    // 图像调节 rgba 走 Transferable，避免大块像素拷贝。
    const transfer: Transferable[] = task.type === 'imageAdjust' ? [task.payload.rgba.buffer] : [];
    try {
      return await new Promise<AnyResult>((resolve, reject) => {
        this.pending.set(id, { resolve, reject });
        worker.postMessage(request, transfer);
      }) as ResultFor<T['type']>;
    } catch {
      // Worker 侧出错 → 降级并本地重算一次，保证调用方拿到结果。
      this.pending.delete(id);
      this.fallback();
      return (await this.local(task)) as ResultFor<T['type']>;
    }
  }

  get isDegraded(): boolean {
    return this.degraded;
  }
}

export const computeClient = new ComputeClient();

// 便捷封装
export function runBoolean(geometries: Geometry2D[], op: BooleanOp): Promise<Geometry2D> {
  return computeClient.run({ type: 'boolean', payload: { geometries, op } });
}

export function runOffset(geometry: Geometry2D, delta: number): Promise<Geometry2D> {
  return computeClient.run({ type: 'offset', payload: { geometry, delta } });
}

export function runCam(units: CamUnit[]): Promise<LaserJob> {
  return computeClient.run({ type: 'cam', payload: { units } });
}

export function runImageAdjust(
  rgba: Uint8Array,
  width: number,
  height: number,
  ops: ImageAdjustOps,
): Promise<ImageAdjustResult> {
  return computeClient.run({ type: 'imageAdjust', payload: { rgba, width, height, ops } });
}
