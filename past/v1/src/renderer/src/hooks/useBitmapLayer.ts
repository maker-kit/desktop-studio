import { useCallback, useEffect, useRef } from 'react';
import { isBitmapObject, type Id, type SceneObject } from '../../../core/types';
import type { SceneStore } from '../../../core/store';
import { corePlatform, type RasterImage } from '../../../core/platform';
import { isIdentityAdjust, type ImageAdjustOps } from '../../../core/imageOps';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { runImageAdjust } from '../../../worker/workerClient';
import { canvasToPng, rgbaToCanvas } from '../lib/bitmapCanvas';

interface BitmapLayerArgs {
  store: SceneStore;
  renderer: PixiRenderer;
  version: number;
}

export interface BitmapLayerApi {
  /** 拖动滑块时的实时预览：不写 SceneState，最新一次覆盖旧的（R9c）。 */
  preview: (id: Id, ops: ImageAdjustOps) => void;
  /** 回到对象当前已提交的调节（取消预览）。 */
  resetPreview: (id: Id) => void;
  /** 当前已提交像素的 PNG（描摹用，含图像调节）。 */
  adjustedPng: (id: Id) => Promise<{ bytes: Uint8Array; width: number } | null>;
}

function keyFor(object: SceneObject, ops: ImageAdjustOps | undefined): string {
  return `${object.sourceAssetId}|${isIdentityAdjust(ops) ? '' : JSON.stringify(ops)}`;
}

/**
 * 位图像素层（R9a）：为位图对象（isBitmapObject）解码源图、经 Worker 应用图像调节，交给渲染器画。
 * 解码结果按资产缓存；调节结果按“资产 + 参数”去重，参数没变不重算。
 */
export function useBitmapLayer({ store, renderer, version }: BitmapLayerArgs): BitmapLayerApi {
  const decoded = useRef(new Map<Id, Promise<RasterImage>>());
  const shown = useRef(new Map<Id, string>());
  const committed = useRef(new Map<Id, HTMLCanvasElement>());
  const tokens = useRef(new Map<Id, number>());

  const decode = useCallback((assetId: Id): Promise<RasterImage> | null => {
    const asset = store.project.assets.get(assetId);
    if (!asset) return null;
    let pending = decoded.current.get(assetId);
    if (!pending) {
      pending = corePlatform().decodeImage(asset.bytes, asset.mime);
      decoded.current.set(assetId, pending);
      pending.catch(() => decoded.current.delete(assetId));
    }
    return pending;
  }, [store]);

  const draw = useCallback(async (object: SceneObject, ops: ImageAdjustOps | undefined, commit: boolean) => {
    const pending = isBitmapObject(object) ? decode(object.sourceAssetId) : null;
    if (!pending) return;
    const token = (tokens.current.get(object.id) ?? 0) + 1;
    tokens.current.set(object.id, token);
    const key = keyFor(object, ops);
    try {
      const image = await pending;
      const rgba = isIdentityAdjust(ops)
        ? image.rgba
        : (await runImageAdjust(image.rgba.slice(), image.width, image.height, ops!)).rgba;
      if (tokens.current.get(object.id) !== token) return; // 已有更新的请求，丢弃旧结果
      const canvas = rgbaToCanvas(rgba, image.width, image.height);
      if (commit) committed.current.set(object.id, canvas);
      shown.current.set(object.id, key);
      renderer.setBitmap(object.id, { image: canvas, key });
    } catch (error) {
      console.error(error);
    }
  }, [decode, renderer]);

  useEffect(() => {
    const present = new Set<Id>();
    for (const object of store.scene.objects.values()) {
      if (!isBitmapObject(object)) continue;
      present.add(object.id);
      if (shown.current.get(object.id) !== keyFor(object, object.imageAdjust) || !committed.current.has(object.id)) {
        void draw(object, object.imageAdjust, true);
      }
    }
    for (const id of [...shown.current.keys()]) {
      if (present.has(id)) continue;
      shown.current.delete(id);
      committed.current.delete(id);
      tokens.current.delete(id);
    }
    // 工程被替换（打开 .cavo）后旧资产解码缓存失效。
    for (const assetId of [...decoded.current.keys()]) {
      if (!store.project.assets.has(assetId)) decoded.current.delete(assetId);
    }
  }, [draw, store, version]);

  const preview = useCallback((id: Id, ops: ImageAdjustOps) => {
    const object = store.scene.objects.get(id);
    if (object) void draw(object, ops, false);
  }, [draw, store]);

  const resetPreview = useCallback((id: Id) => {
    const object = store.scene.objects.get(id);
    if (object) void draw(object, object.imageAdjust, true);
  }, [draw, store]);

  const adjustedPng = useCallback(async (id: Id) => {
    const canvas = committed.current.get(id);
    if (!canvas) return null;
    return { bytes: await canvasToPng(canvas), width: canvas.width };
  }, []);

  return { preview, resetPreview, adjustedPng };
}
