import { failure } from './tasks.mjs';

export const photoObject = context => context.raw.scene.objects.find(o => o.extensions?.cavoPhotoContext);
export class LayoutService {
  constructor(workspace) { this.workspace = workspace; }
  snapshot(context) {
    const object = photoObject(context), photo = object?.extensions.cavoPhotoContext;
    const m = photo?.calibration?.pixel_to_workspace_mm;
    const valid = Boolean(photo && object.output === false && !object.laser && !object.border?.output
      && object.widthMm === photo.width_px && object.heightMm === photo.height_px
      && object.assetHash.replace(/^sha256:/, '') === photo.sha256
      && m?.length === 9 && object.transform.every((n, i) => n === [m[0], m[3], m[1], m[4], m[2], m[5]][i]) && this.authority?.(photo));
    const locked = Boolean(context.placementLock && context.placementLock.revision === context.raw.revision
      && context.placementLock.photoId === object?.id && (!photo || valid));
    return { photo: photo ? { ...photo, id: object.id, assetHash: object.assetHash, valid } : null, locked,
      materialCount: context.raw.scene.objects.filter(o => o.extensions?.cavoRole === 'nameplate').length };
  }
  guard(context) {
    const state = this.snapshot(context);
    if (state.photo && (!state.photo.valid || !state.locked)) throw failure('conflict', '设备照片或材料定位未确认，请刷新照片并固定当前布局');
    return state;
  }
  validatePlan(context, plan) {
    const photo = this.guard(context).photo; if (!photo) return;
    const bounds = plan.bounds, workspace = photo.calibration.workspace;
    if (!Array.isArray(bounds) || bounds.length !== 4 || bounds.some(n => !Number.isFinite(n))
      || bounds[0] < 0 || bounds[1] < 0 || bounds[2] > workspace.width_mm || bounds[3] > workspace.height_mm)
      throw failure('conflict', 'SDK 加工路径超出照片绑定的设备毫米工作区');
  }
  lock(context) {
    const state = this.snapshot(context);
    if (state.photo && !state.photo.valid) throw failure('conflict', '照片标定、设备配置或摆放已失效，请重新拍照');
    if (!state.materialCount) throw failure('invalid_arguments', '请先添加铭牌材料');
    context.placementLock = { revision: context.raw.revision, photoId: state.photo?.id }; context.cam = undefined;
    return this.snapshot(context);
  }
  unlock(context) { context.placementLock = null; context.cam = undefined; return this.snapshot(context); }
  addMaterial(context, args) {
    const width = args.widthMm ?? 82, height = args.heightMm ?? 46;
    if (![width, height].every(n => Number.isFinite(n) && n >= 1 && n <= 3000)) throw failure('invalid_arguments', '材料尺寸无效');
    const count = this.snapshot(context).materialCount;
    return this.workspace.artwork.addPath(context, { name: `铭牌 ${count + 1}`, pathD: `M0 0 L${width} 0 L${width} ${height} L0 ${height} Z`,
      transform: [1, 0, 0, 1, args.xMm ?? 35 + count % 3 * 96, args.yMm ?? 48 + Math.floor(count / 3) * 72],
      mode: 'cut', laser: { powerPercent: 20, feedMmMin: 800 }, extensions: { cavoRole: 'nameplate', plateWidthMm: width, plateHeightMm: height } });
  }
  clearPhoto(context) {
    const object = photoObject(context); if (!object) return { removed: false };
    context.placementLock = null; return context.apply([{ kind: 'deleteObjects', ids: [object.id] }]);
  }
  invalidatePhotos({ all = false, freshCapture = false } = {}) {
    if (!freshCapture) this.invalidateAuthority?.();
    for (const context of this.workspace.contexts.values()) if (all || photoObject(context)) { context.placementLock = null; context.cam = undefined; }
    this.workspace.publish();
  }
}
