import { useCallback, useMemo, useState } from 'react';
import type { AssetRecord } from '../../../core/types';
import type { ImageAdjustOps } from '../../../core/imageOps';
import { addAsset } from '../../../core/assets';
import { ImportCommand } from '../../../core/commands';
import { loadImportFile, mimeForName } from '../../../core/loaders';
import { runImageAdjust } from '../../../worker/workerClient';
import type { SceneStore } from '../../../core/store';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { t } from '../../../shell/i18n';
import type { ToastKind } from '../ui-types';

interface ImageAdjustArgs {
  store: SceneStore;
  renderer: PixiRenderer;
  version: number;
  setSelection: (ids: string[]) => void;
  onViewChange: () => void;
  show: (text: string, kind: ToastKind) => void;
  showError: (error: unknown) => void;
}

export interface ImageAdjustApi {
  /** 项目内的位图资产（可调节源）。 */
  assets: AssetRecord[];
  selectedId: string | null;
  select: (id: string | null) => void;
  ops: ImageAdjustOps;
  setInvert: (value: boolean) => void;
  setGrayscale: (value: boolean) => void;
  setBrightness: (value: number) => void;
  setContrast: (value: number) => void;
  reset: () => void;
  busy: boolean;
  /** 应用调节：Worker 跑像素运算 → 重描摹（现有管线）→ 作为新对象 import（可撤销）。 */
  apply: () => Promise<void>;
}

const EMPTY_OPS: ImageAdjustOps = { invert: false, grayscale: false, brightness: 0, contrast: 0 };

function isBitmapAsset(asset: AssetRecord): boolean {
  return asset.mime.startsWith('image/') && asset.mime !== 'image/svg+xml' && asset.bytes.byteLength > 0;
}

export function useImageAdjust(args: ImageAdjustArgs): ImageAdjustApi {
  const { store, renderer, version, setSelection, onViewChange, show, showError } = args;
  const [selectedId, setSelectedId] = useState<string | null>(null);
  const [ops, setOps] = useState<ImageAdjustOps>(EMPTY_OPS);
  const [busy, setBusy] = useState(false);

  const assets = useMemo(
    // version 变化时重新枚举资产（导入新位图后刷新）。
    () => [...store.project.assets.values()].filter(isBitmapAsset),
    [store, version],
  );

  const select = useCallback((id: string | null) => {
    setSelectedId(id);
    setOps(EMPTY_OPS);
  }, []);

  const reset = useCallback(() => setOps(EMPTY_OPS), []);

  const apply = useCallback(async () => {
    const id = selectedId ?? assets[0]?.id ?? null;
    if (!id) {
      show(t('toast.imageNeedsAsset'), 'error');
      return;
    }
    const asset = store.project.assets.get(id);
    if (!asset) {
      show(t('toast.imageNeedsAsset'), 'error');
      return;
    }
    setBusy(true);
    try {
      // 1) 主线程解码位图成 RGBA（主线程有 canvas）。
      const { rgba, width, height } = await decodeToRgba(asset);
      // 2) Worker 跑像素运算（复用 v4 通道，degraded 有 fallback）。
      const adjusted = await runImageAdjust(rgba, width, height, ops);
      // 3) 把调整后 RGBA 编码回 PNG bytes（供重描摹，复用现有 traceBitmap 管线）。
      const pngBytes = await rgbaToPngBytes(adjusted.rgba, adjusted.width, adjusted.height);
      // 4) 作为新资产 + 重描摹对象 import（原资产保留；可撤销）。
      const name = adjustedName(asset.name);
      const newAsset = addAsset(store.project, name, pngBytes, 'image/png');
      const fragment = await loadImportFile(store.project, { ...newAsset, name });
      store.execute(new ImportCommand(fragment.objects, newAsset, `Image adjust ${name}`));
      const ids = fragment.objects.map((object) => object.id);
      setSelection(ids);
      renderer.render({ scene: store.scene, selection: ids });
      onViewChange();
      show(t('toast.imageAdjusted'), 'ok');
    } catch (error) {
      showError(error);
    } finally {
      setBusy(false);
    }
  }, [assets, onViewChange, ops, renderer, selectedId, setSelection, show, showError, store]);

  return {
    assets,
    selectedId,
    select,
    ops,
    setInvert: (value) => setOps((current) => ({ ...current, invert: value })),
    setGrayscale: (value) => setOps((current) => ({ ...current, grayscale: value })),
    setBrightness: (value) => setOps((current) => ({ ...current, brightness: value })),
    setContrast: (value) => setOps((current) => ({ ...current, contrast: value })),
    reset,
    busy,
    apply,
  };
}

function adjustedName(name: string): string {
  const dot = name.lastIndexOf('.');
  const stem = dot > 0 ? name.slice(0, dot) : name;
  return `${stem}-adjusted.png`;
}

async function decodeToRgba(asset: AssetRecord): Promise<{ rgba: Uint8Array; width: number; height: number }> {
  const blob = new Blob([asset.bytes.slice().buffer], { type: asset.mime || mimeForName(asset.name) });
  const bitmap = await createImageBitmap(blob);
  const canvas = document.createElement('canvas');
  canvas.width = bitmap.width;
  canvas.height = bitmap.height;
  const context = canvas.getContext('2d');
  if (!context) throw new Error('Canvas 2D unavailable');
  context.drawImage(bitmap, 0, 0);
  const data = context.getImageData(0, 0, canvas.width, canvas.height);
  return { rgba: new Uint8Array(data.data.buffer.slice(0)), width: canvas.width, height: canvas.height };
}

async function rgbaToPngBytes(rgba: Uint8Array, width: number, height: number): Promise<Uint8Array> {
  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  const context = canvas.getContext('2d');
  if (!context) throw new Error('Canvas 2D unavailable');
  const imageData = new ImageData(new Uint8ClampedArray(rgba), width, height);
  context.putImageData(imageData, 0, 0);
  const blob = await new Promise<Blob | null>((resolve) => canvas.toBlob(resolve, 'image/png'));
  if (!blob) throw new Error('PNG encode failed');
  return new Uint8Array(await blob.arrayBuffer());
}
