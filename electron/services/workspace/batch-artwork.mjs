import { randomUUID } from 'node:crypto';
import { failure } from './tasks.mjs';

export function selectedIds(selection = {}) {
  return selection.objectIds?.includes(selection.objectId) ? selection.objectIds : selection.objectId ? [selection.objectId] : [];
}

export class BatchArtwork {
  constructor(workspace) { this.workspace = workspace; }
  objects(context, ids) {
    if (!Array.isArray(ids) || !ids.length || ids.length > 256 || new Set(ids).size !== ids.length) throw failure('invalid_arguments', '请选择 1–256 个不同对象');
    const surface = this.workspace.artwork.surface(context), scene = context.raw.scene;
    const bound = new Set((scene.space3d?.surfaceBindings || []).flatMap(b => b.objectIds));
    return ids.map(id => {
      const object = scene.objects.find(o => o.id === id), layer = scene.layers.find(l => l.id === object?.layerId);
      if (!object || layer?.locked || layer?.visible === false) throw failure('permission_denied', '对象不存在、隐藏或图层已锁定');
      if (object.extensions?.cavoPhotoContext) throw failure('permission_denied', '设备照片仅用于定位背景，请使用照片专用操作');
      if (object.extensions?.cavoRole === 'nameplate' && this.workspace.layout.snapshot(context).locked) throw failure('conflict', '请先解除材料定位锁定');
      if (surface ? !surface.binding.objectIds.includes(id) : bound.has(id)) throw failure('permission_denied', '对象不在当前二维编辑范围');
      return object;
    });
  }
  apply(context, args) {
    const objects = this.objects(context, args.ids), ids = objects.map(o => o.id);
    let edits;
    if (args.action === 'translate') {
      if (![args.dxMm, args.dyMm].every(Number.isFinite)) throw failure('invalid_arguments', '移动距离无效');
      edits = [{ kind: 'translateObjects', ids, dxMm: args.dxMm, dyMm: args.dyMm }];
    } else if (args.action === 'transforms') {
      if (!Array.isArray(args.transforms) || args.transforms.length !== ids.length || args.transforms.some((item, i) => item.id !== ids[i]
        || !Array.isArray(item.transform) || item.transform.length !== 6 || !item.transform.every(Number.isFinite))) throw failure('invalid_arguments', '对象变换与选择范围不一致');
      edits = args.transforms.map(item => ({ kind: 'setObjectTransform', id: item.id, transform: item.transform }));
    } else if (args.action === 'delete') {
      if (args.confirmed !== true) throw failure('permission_denied', '批量删除需要用户确认');
      edits = (context.raw.scene.space3d?.surfaceBindings || []).filter(b => b.objectIds.some(id => ids.includes(id))).map(({ id, ...binding }) => {
        const objectIds = binding.objectIds.filter(id => !ids.includes(id));
        return { kind: 'setSurfaceBinding', id, binding: objectIds.length ? { ...binding, objectIds } : null };
      });
      edits.push({ kind: 'deleteObjects', ids });
    } else if (args.action === 'duplicate') {
      if (objects.some(o => o.extensions?.partId || o.extensions?.designId)) throw failure('permission_denied', '生成器板件需要通过规则设计更新，不能复制为脱离设计的加工轮廓');
      const copies = objects.map(object => ({ ...structuredClone(object), id: `copy-${randomUUID()}`, name: `${object.name || '对象'} 副本`,
        transform: object.transform.map((n, i) => n + (i >= 4 ? 10 : 0)) }));
      edits = copies.map(object => ({ kind: 'addObject', object }));
      const mapping = new Map(objects.map((o, i) => [o.id, copies[i].id]));
      for (const { id, ...binding } of context.raw.scene.space3d?.surfaceBindings || []) {
        const additions = binding.objectIds.filter(id => mapping.has(id)).map(id => mapping.get(id));
        if (additions.length) edits.push({ kind: 'setSurfaceBinding', id, binding: { ...binding, objectIds: [...binding.objectIds, ...additions] } });
      }
      const result = context.apply(edits); context.selectObjects(copies.map(o => o.id)); return result;
    } else throw failure('invalid_arguments', '批量编辑动作无效');
    const result = context.apply(edits);
    context.selectObjects(args.action === 'delete' ? [] : ids); return result;
  }
}
