/// <reference lib="webworker" />
// 计算 Worker 入口：在 renderer 的独立线程里跑几何重计算，不卡 UI/画布。
// 不改算法——直接复用 core/geometryOps 的纯几何入口。clipper2-wasm 在本线程独立初始化。

import { booleanGeometries, offsetGeometry, initGeometryOps } from '../core/geometryOps';
import { generateLaserJobFromUnits } from '../core/cam';
import { applyImageAdjust } from '../core/imageOps';
import { loadClipperBinary } from '../clipperBinary';
import type { WorkerRequest, WorkerResponse } from './protocol';

let geomReady: Promise<void> | null = null;
const ensureGeom = (): Promise<void> => (geomReady ??= initGeometryOps(loadClipperBinary()));

async function handle(request: WorkerRequest): Promise<WorkerResponse> {
  const { id, task } = request;
  try {
    // 图像调节是纯 RGBA 数组运算，不需几何引擎，先短路（避免无谓 init）。
    if (task.type === 'imageAdjust') {
      const { rgba, width, height, ops } = task.payload;
      const result = applyImageAdjust(rgba, ops, width);
      return { id, ok: true, result: { rgba: result, width, height } };
    }
    await ensureGeom();
    if (task.type === 'boolean') {
      return { id, ok: true, result: booleanGeometries(task.payload.geometries, task.payload.op) };
    }
    if (task.type === 'cam') {
      return { id, ok: true, result: generateLaserJobFromUnits(task.payload.units) };
    }
    return { id, ok: true, result: offsetGeometry(task.payload.geometry, task.payload.delta) };
  } catch (error) {
    return { id, ok: false, error: error instanceof Error ? error.message : String(error) };
  }
}

function transferablesFor(response: WorkerResponse): Transferable[] {
  if (response.ok && 'rgba' in response.result) {
    return [response.result.rgba.buffer];
  }
  return [];
}

self.onmessage = (event: MessageEvent<WorkerRequest>) => {
  void handle(event.data).then((response) => self.postMessage(response, transferablesFor(response)));
};
