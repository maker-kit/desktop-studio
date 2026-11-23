import { readFile } from 'node:fs/promises';
import { basename } from 'node:path';
import { randomUUID } from 'node:crypto';
import { failure } from './tasks.mjs';
import { objectCreationEdits, surfaceTarget } from './surfaces.mjs';

const laser = (mode = 'engraveFill') => ({ mode, powerPercent: 18, feedMmMin: 1200, repeat: 1, airAssist: false, lineIntervalMm: 0.2 });
const mimeFor = path => /\.png$/i.test(path) ? 'image/png' : /\.jpe?g$/i.test(path) ? 'image/jpeg' : /\.webp$/i.test(path) ? 'image/webp' : 'image/svg+xml';

export class ArtworkService {
  constructor(workspace) { this.workspace = workspace; this.traces = new Map(); }
  replace(context, object) {
    const previous = context.raw.scene.objects.find(o => o.id === object.id);
    if (!previous) throw failure('invalid_arguments', '对象已不存在');
    const bindings = (context.raw.scene.space3d?.surfaceBindings || []).filter(b => b.objectIds.includes(object.id));
    return context.apply([{ kind: 'deleteObjects', ids: [object.id] }, { kind: 'addObject', object },
      ...bindings.map(({ id, ...binding }) => ({ kind: 'setSurfaceBinding', id, binding }))]);
  }
  properties(context, args) {
    const object = context.raw.scene.objects.find(o => o.id === args.id);
    if (!object) throw failure('invalid_arguments', '对象已不存在');
    if (object.extensions?.cavoPhotoContext) throw failure('permission_denied', '设备照片不能启用加工或改写图像设置');
    const next = structuredClone(object);
    if (typeof args.output === 'boolean') next.output = args.output;
    if (args.laser) next.laser = args.laser;
    if (args.adjustments && object.kind === 'image') next.adjustments = args.adjustments;
    return this.replace(context, next);
  }
  surface(context, scope) {
    const view = scope?.view || context.view;
    const selection = scope?.selection || context.selection;
    return view.mode === 'surface' ? surfaceTarget(context.raw.scene, selection.nodeId) : null;
  }
  async import(context, path, mime, purpose, { signal } = {}) {
    const frozen = { id: context.id, epoch: context.epoch, revision: context.raw.revision };
    const data = await readFile(path);
    signal?.throwIfAborted(); this.workspace.guard(context, frozen);
    if (!data.length || data.length > 256 * 1024 * 1024) throw failure('invalid_arguments', '资产为空或超过 256 MiB');
    const value = await this.workspace.tasks.run(context.handle, 'startImportAsset', {
      schemaVersion: 1, expectedRevision: frozen.revision, name: basename(path), mime, purpose,
    }, data, { signal });
    context.read();
    this.workspace.guard(context, { ...frozen, revision: value.revision ?? frozen.revision });
    return value;
  }
  async rollback(context, imports) {
    for (const asset of imports.toReversed()) {
      if (!asset?.undoCheckpoint) continue;
      context.request('apply', { action: 'undoTransaction', expectedCheckpointId: asset.checkpointId });
    }
  }
  async text(context, args, { scope, signal } = {}) {
    const content = args.content ?? args.text ?? context.raw.scene.objects.find(o => o.id === (args.objectId || args.object_id))?.content;
    if (typeof content !== 'string' || !content.trim()) throw failure('invalid_arguments', '请输入文字');
    const before = context.read(); const imports = [];
    const objectId = args.objectId || args.object_id;
    const original = objectId ? before.scene.objects.find(value => value.id === objectId) : null;
    if (objectId && original?.kind !== 'text') throw failure('invalid_arguments', '请选择可编辑文字对象');
    const surface = this.surface(context, scope);
    if (scope && !surface && context.raw.scene.space3d?.nodes?.length) throw failure('permission_denied', '三维工程文字需要先进入板面编辑');
    if (scope?.view.mode === 'surface' && objectId && !surface.binding.objectIds.includes(objectId))
      throw failure('permission_denied', '当前文字不在冻结的板面范围内');
    try {
      let fontRef = original?.fontRef;
      if (!fontRef) {
        const font = this.workspace.settings.font;
        if (!font?.path || !font.postscriptName) throw failure('unavailable', '尚未准备可用字体，请在设置中选择字体');
        const imported = await this.import(context, font.path, font.mime || 'font/ttf', 'font', { signal });
        imports.push(imported);
        fontRef = { assetHash: imported.assetHash, postscriptName: font.postscriptName, faceIndex: 0 };
      }
      const style = args.text_style || args;
      const request = { schemaVersion: 1, sourceRevision: context.raw.revision, content, fontRef,
        sizeMm: style.sizeMm ?? style.size_mm ?? original?.sizeMm ?? 12,
        lineHeight: style.lineHeight ?? original?.lineHeight ?? 1.2,
        letterSpacingMm: style.letterSpacingMm ?? original?.letterSpacingMm ?? 0.2,
        alignment: style.alignment ?? original?.alignment ?? 'start', direction: style.direction ?? original?.direction ?? 'auto',
        language: style.language ?? original?.language ?? 'zh-CN', fillRule: original?.fillRule || 'nonzero' };
      const frozen = { id: context.id, epoch: context.epoch, revision: context.raw.revision };
      const shaped = await this.workspace.tasks.run(context.handle, 'startShapeText', request, undefined, { signal });
      this.workspace.guard(context, frozen);
      if (signal?.aborted) throw failure('cancelled', '文字修改已停止');
      if (shaped.text?.kind !== 'text') throw failure('failed', 'SDK 没有返回有效文字轮廓');
      let edits, id = objectId;
      if (original) {
        edits = [{ kind: 'replaceText', id, text: shaped.text }];
        if (args.transform) edits.push({ kind: 'setObjectTransform', id, transform: args.transform });
      } else {
        id = `text-${randomUUID()}`;
        const placement = surface ? [(surface.binding.boundsMm.min[0] + surface.binding.boundsMm.max[0] - shaped.advanceXMm) / 2,
          (surface.binding.boundsMm.min[1] + surface.binding.boundsMm.max[1]) / 2] : [48, 56];
        const object = { ...shaped.text, id, layerId: 'layer-default', name: content.slice(0, 32),
          transform: args.transform || [1, 0, 0, 1, ...placement], output: true, laser: laser(), extensions: {} };
        edits = objectCreationEdits(object, surface);
      }
      const result = context.apply(edits, { expectedRevision: frozen.revision, before, assets: imports });
      context.selectObjects([id]);
      return { ...result, sceneObjectId: id };
    } catch (error) {
      try { await this.rollback(context, imports); } catch (recovery) { error.details = { ...error.details, recovery: recovery.message }; }
      throw error;
    } finally { context.read(); }
  }
  async image(context, args, { signal, scope } = {}) {
    if (!args.path) throw failure('invalid_arguments', '请选择图片文件');
    const before = context.read(), imports = [];
    try {
      const imported = await this.import(context, args.path, args.mime || mimeFor(args.path), 'source-image', { signal }); imports.push(imported);
      if (signal?.aborted) throw failure('cancelled', '图片导入已停止');
      const id = `image-${randomUUID()}`, surface = this.surface(context, scope);
      const object = { id, layerId: 'layer-default', name: basename(args.path), kind: 'image', assetHash: imported.assetHash,
        widthMm: args.widthMm || 60, heightMm: args.heightMm || 60, transform: args.transform || [1, 0, 0, 1, 30, 30], output: true,
        adjustments: { cropNormalized: null, brightness: 0, contrast: 0, gamma: 1, grayscale: false, invert: false },
        laser: laser('raster'), extensions: {} };
      context.apply(objectCreationEdits(object, surface), { expectedRevision: imported.revision ?? context.raw.revision, before, assets: imports });
      context.selectObjects([id]); return { sceneObjectId: id, revision: context.raw.revision };
    } catch (error) { await this.rollback(context, imports); throw error; }
  }
  async trace(context, args, { signal, scope } = {}) {
    const source = context.raw.scene.objects.find(value => value.id === (args.id || args.object_id));
    if (source?.kind !== 'image') throw failure('invalid_arguments', '请选择图片');
    const frozen = { id: context.id, epoch: context.epoch, revision: context.raw.revision };
    const traced = await this.workspace.tasks.run(context.handle, 'startTraceImage', { schemaVersion: 1,
      sourceRevision: frozen.revision, assetHash: source.assetHash, widthMm: source.widthMm, heightMm: source.heightMm,
      adjustments: source.adjustments, threshold: args.settings?.threshold ?? 128, filterSpeckle: args.settings?.filterSpeckle ?? 4 }, undefined, { signal });
    this.workspace.guard(context, frozen);
    const pathD = traced.path?.d;
    if (typeof pathD !== 'string' || traced.sourceRevision !== frozen.revision || traced.sourceAssetHash !== source.assetHash
      || traced.tracedWidthMm !== source.widthMm || traced.tracedHeightMm !== source.heightMm) throw failure('failed', 'SDK 描摹结果与冻结源图不一致');
    const id = `trace-${randomUUID()}`;
    const object = { id, layerId: source.layerId, name: `${source.name} · 描摹`, ...traced.path,
      transform: source.transform, output: true, laser: laser('engraveLine'), extensions: { cavoImageTrace: { schemaVersion: 1,
        sourceObjectId: source.id, sourceAssetHash: source.assetHash, sourceRevision: frozen.revision, widthMm: source.widthMm, heightMm: source.heightMm,
        adjustments: source.adjustments, threshold: args.settings?.threshold ?? 128, filterSpeckle: args.settings?.filterSpeckle ?? 4 } } };
    const preview = { id, frozen, source: structuredClone(source), object, scope };
    this.traces.set(context.id, preview);
    return { state: 'preview', id, path: traced.path, sourceObjectId: source.id, sourceRevision: frozen.revision, modified: false };
  }
  commitTrace(context, args) {
    const preview = this.traces.get(context.id);
    if (!preview || preview.id !== args.id) throw failure('conflict', '描摹预览已失效或已加入');
    this.workspace.guard(context, preview.frozen);
    const { source, object, scope, frozen } = preview, id = object.id;
    if (JSON.stringify(context.raw.scene.objects.find(o => o.id === source.id)) !== JSON.stringify(source)) throw failure('conflict', '源图已变化，请重新描摹');
    const surface = this.surface(context, scope);
    const bindings = context.raw.scene.space3d?.surfaceBindings?.filter(b => b.objectIds.includes(source.id)) || [];
    const edits = [{ kind: 'deleteObjects', ids: [source.id] }, { kind: 'addObject', object: { ...source, output: false, ...(source.border && { border: { ...source.border, output: false } }) } },
      ...bindings.map(({ id, ...binding }) => ({ kind: 'setSurfaceBinding', id, binding })), ...objectCreationEdits(object, surface)];
    context.apply(edits, { expectedRevision: frozen.revision }); this.traces.delete(context.id); context.selectObjects([id]);
    return { sceneObjectId: id, revision: context.raw.revision };
  }
  addPath(context, args, options = {}) {
    if (typeof args.pathD !== 'string' || !args.pathD.trim()) throw failure('invalid_arguments', '需要有效路径');
    const id = `path-${randomUUID()}`;
    const object = { id, layerId: 'layer-default', name: args.name || '图形', kind: 'path', d: args.pathD,
      transform: args.transform || [1, 0, 0, 1, 0, 0], output: true, laser: { ...laser(args.mode || 'engraveLine'), ...args.laser }, extensions: args.extensions || {} };
    const result = context.apply(objectCreationEdits(object, this.surface(context, options.scope)), { expectedRevision: args.expectedRevision ?? context.raw.revision });
    context.selectObjects([id]); return { ...result, sceneObjectId: id };
  }
}
