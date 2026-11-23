import { randomUUID } from 'node:crypto';
import { failure } from './tasks.mjs';
import { objectCreationEdits } from './surfaces.mjs';

export const inkMime = 'application/vnd.maker-desktop.ink+json;version=1';
const renderer = { id: 'maker-desktop-ink', version: '1' };
export function validateInk(input) {
  const source = { schemaVersion: 1, codec: 'maker-desktop-ink', rendererVersion: 1, unit: 'mm',
    boundsMm: input.boundsMm, dpi: input.dpi ?? 254, strokes: input.strokes };
  if (!Array.isArray(source.boundsMm) || source.boundsMm.length !== 4 || source.boundsMm.some(n => !Number.isFinite(n))
    || source.boundsMm[2] <= 0 || source.boundsMm[3] <= 0 || !Number.isFinite(source.dpi) || source.dpi <= 0 || !Array.isArray(source.strokes))
    throw failure('invalid_arguments', '笔迹范围、分辨率或笔画无效');
  const width = Math.ceil(source.boundsMm[2] * source.dpi / 25.4), height = Math.ceil(source.boundsMm[3] * source.dpi / 25.4);
  if (width > 32768 || height > 32768 || width * height > 64_000_000) throw failure('invalid_arguments', '手绘输出最多 6400 万像素，单边不超过 32768 像素');
  let count = 0;
  for (const stroke of source.strokes) {
    if (!Number.isFinite(stroke.widthMm) || stroke.widthMm <= 0 || typeof stroke.eraser !== 'boolean'
      || !Array.isArray(stroke.rgba16) || stroke.rgba16.length !== 4 || stroke.rgba16.some(n => !Number.isInteger(n) || n < 0 || n > 65535)
      || !Array.isArray(stroke.points) || !stroke.points.length) throw failure('invalid_arguments', '笔画颜色、宽度或采样点无效');
    for (const point of stroke.points) if (!Array.isArray(point) || point.length !== 3 || point.some(n => !Number.isFinite(n)) || point[2] < 0 || point[2] > 1)
      throw failure('invalid_arguments', '笔迹采样点无效');
    count += stroke.points.length;
  }
  if (count > 1_000_000 || Buffer.byteLength(JSON.stringify(source)) > 64 * 1024 * 1024) throw failure('invalid_arguments', '笔迹源超过上限');
  return source;
}

export class InkService {
  constructor(workspace, render) { this.workspace = workspace; this.render = render; }
  async read(context, id) {
    const object = context.raw.scene.objects.find(o => o.id === id), link = object?.extensions?.cavoInkDrawing;
    if (object?.kind !== 'image' || link?.sourceMime !== inkMime || link.renderer?.id !== renderer.id || link.renderer.version !== renderer.version)
      throw failure('unavailable', '此图片没有可编辑的笔迹源，原图仍可使用');
    const data = await this.workspace.asset({ hash: link.sourceAssetHash, id: context.id });
    const source = JSON.parse(data.toString('utf8'));
    if (source.codec !== 'maker-desktop-ink' || source.schemaVersion !== 1 || source.rendererVersion !== 1 || source.unit !== 'mm')
      throw failure('unavailable', '暂不支持此笔迹源版本，原图仍可使用');
    return { source: validateInk(source), object, expectedSourceAssetHash: link.sourceAssetHash };
  }
  async store(context, input, { signal, scope } = {}) {
    if (!this.render) throw failure('unavailable', '手绘渲染器尚未连接');
    const source = validateInk(input), before = context.read(), frozen = { id: context.id, epoch: context.epoch, revision: before.revision };
    const previous = input.id ? before.scene.objects.find(o => o.id === input.id) : null;
    if (input.id && (!previous?.extensions?.cavoInkDrawing || previous.extensions.cavoInkDrawing.sourceAssetHash !== input.expectedSourceAssetHash))
      throw failure('conflict', '笔迹源已变化，请重新打开');
    const png = Buffer.from(await this.render(source, signal));
    signal?.throwIfAborted(); this.workspace.guard(context, frozen);
    if (!png.subarray(0, 8).equals(Buffer.from([137,80,78,71,13,10,26,10]))) throw failure('failed', '没有收到有效透明 PNG，笔迹草稿仍保留');
    const assets = [];
    const importBytes = async (bytes, name, mime, purpose) => {
      const value = await this.workspace.tasks.run(context.handle, 'startImportAsset', { schemaVersion: 1, expectedRevision: context.raw.revision, name, mime, purpose }, bytes, { signal });
      assets.push(value); context.read(); return value.assetHash;
    };
    try {
      const sourceHash = await importBytes(Buffer.from(JSON.stringify(source)), 'drawing.ink.json', inkMime, 'inkSource');
      const imageHash = await importBytes(png, 'drawing.png', 'image/png', 'inkDerivedImage');
      signal?.throwIfAborted();
      const link = { schemaVersion: 1, sourceAssetHash: sourceHash, sourceMime: inkMime, derivedImageAssetHash: imageHash, renderer };
      const image = { assetHash: imageHash, widthMm: previous?.widthMm ?? source.boundsMm[2], heightMm: previous?.heightMm ?? source.boundsMm[3],
        adjustments: previous?.adjustments || { cropNormalized: null, brightness: 0, contrast: 0, gamma: 1, grayscale: false, invert: false } };
      let edits, id = input.id;
      if (previous) edits = [{ kind: 'replaceInkDrawing', id, expectedSourceAssetHash: input.expectedSourceAssetHash,
        source: { assetHash: sourceHash, mime: inkMime }, derivedImage: image, renderer }];
      else {
        id = `ink-${randomUUID()}`;
        const object = { ...image, id, kind: 'image', layerId: 'layer-default', name: '手绘作品', output: true,
          transform: [1, 0, 0, 1, source.boundsMm[0], source.boundsMm[1]],
          laser: { mode: 'raster', powerPercent: 22, feedMmMin: 1000, repeat: 1, airAssist: false, lineIntervalMm: .2 }, extensions: { cavoInkDrawing: link } };
        edits = objectCreationEdits(object, this.workspace.artwork.surface(context, scope));
      }
      const result = context.apply(edits, { before, assets }); context.selection.objectId = id;
      return { ...result, sceneObjectId: id, sourceAssetHash: sourceHash };
    } catch (error) { try { await this.workspace.artwork.rollback(context, assets); } catch (recovery) { error.details = { ...error.details, recovery: recovery.message }; } throw error; }
  }
}
