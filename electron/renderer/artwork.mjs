import { assetBytes } from './geometry.mjs';

const paths = new Map();
const filters = new Map();
function imageFilter(adjustment = {}) {
  const key = JSON.stringify(adjustment);
  if (filters.has(key)) return filters.get(key);
  if (!adjustment.brightness && !adjustment.contrast && (!adjustment.gamma || adjustment.gamma === 1) && !adjustment.grayscale && !adjustment.invert) return 'none';
  const ns = 'http://www.w3.org/2000/svg', node = (name, attrs = {}) => { const element = document.createElementNS(ns, name); for (const [k, v] of Object.entries(attrs)) element.setAttribute(k, v); return element; };
  let svg = document.getElementById('cavo-image-filters');
  if (!svg) { svg = node('svg', { id: 'cavo-image-filters', width: 0, height: 0, 'aria-hidden': 'true', style: 'position:absolute;pointer-events:none' }); document.body.append(svg); }
  const id = `image-adjust-${filters.size}`, filter = node('filter', { id, 'color-interpolation-filters': 'sRGB', x: '0%', y: '0%', width: '100%', height: '100%' });
  if (adjustment.grayscale) filter.append(node('feColorMatrix', { type: 'saturate', values: '0' }));
  const transfer = attrs => { const stage = node('feComponentTransfer'); for (const channel of ['R', 'G', 'B']) stage.append(node(`feFunc${channel}`, attrs)); filter.append(stage); };
  if (adjustment.brightness) transfer({ type: 'linear', slope: 1, intercept: adjustment.brightness });
  if (adjustment.contrast) transfer({ type: 'linear', slope: 1 + adjustment.contrast, intercept: -.5 * adjustment.contrast });
  if (adjustment.gamma && adjustment.gamma !== 1) transfer({ type: 'gamma', amplitude: 1, exponent: 1 / adjustment.gamma, offset: 0 });
  if (adjustment.invert) transfer({ type: 'linear', slope: -1, intercept: 1 });
  svg.append(filter); const value = `url(#${id})`; filters.set(key, value); return value;
}
export function objectPath(object) {
  const source = object.kind === 'text' ? object.outlineD : object.d || object.pathData;
  if (!source) return null;
  if (!paths.has(source)) paths.set(source, new Path2D(source));
  return paths.get(source);
}
export const objectTransform = object => object.transform?.length === 6 ? object.transform : [1, 0, 0, 1, 0, 0];

export class AssetCache {
  constructor(request, changed, failed) { this.request = request; this.changed = changed; this.failed = failed; this.images = new Map(); this.bytes = new Map(); this.byteSizes = new Map(); }
  activate(source = {}) { const key = source.proposalId || source.id || ''; if (key !== this.sourceKey) { this.dispose(); this.sourceKey = key; } }
  key(hash, source) { return `${source?.proposalId || source?.id || ''}:${hash}`; }
  async read(hash, source = {}) {
    const key = this.key(hash, source);
    if (!this.bytes.has(key)) {
      const pending = this.request('asset.read', { hash, id: source.id, proposalId: source.proposalId }).then(assetBytes).then(bytes => {
        if (bytes.byteLength > 256 * 1024 * 1024) throw new Error('资产超过 256 MiB 显示缓存上限');
        if (this.bytes.get(key) === pending) {
          this.byteSizes.set(key, bytes.byteLength);
          let size = [...this.byteSizes.values()].reduce((sum, value) => sum + value, 0);
          for (const [old, length] of this.byteSizes) if (size > 256 * 1024 * 1024 && old !== key) { this.bytes.delete(old); this.byteSizes.delete(old); size -= length; }
        }
        return bytes;
      });
      this.bytes.set(key, pending);
      pending.catch(() => { if (this.bytes.get(key) === pending) { this.bytes.delete(key); this.byteSizes.delete(key); } });
    }
    return this.bytes.get(key);
  }
  image(hash, source = {}) {
    const key = this.key(hash, source), cached = this.images.get(key);
    if (cached) return cached.bitmap;
    const entry = { bitmap: null }; this.images.set(key, entry);
    this.read(hash, source).then(bytes => createImageBitmap(new Blob([bytes]))).then(bitmap => {
      if (this.images.get(key) !== entry) { bitmap.close(); return; }
      const used = [...this.images.values()].reduce((sum, value) => sum + (value.bitmap ? value.bitmap.width * value.bitmap.height * 4 : 0), 0);
      if (used + bitmap.width * bitmap.height * 4 > 128 * 1024 * 1024) { bitmap.close(); throw new Error('图片超过 128 MiB 解码显示缓存上限'); }
      entry.bitmap = bitmap; this.changed();
    }).catch(error => { if (this.images.get(key) === entry) { entry.error = error; this.failed?.(error); } });
    return null;
  }
  imageVersion(hash, source = {}) { return this.images.get(this.key(hash, source))?.bitmap ? 1 : 0; }
  dispose() { for (const value of this.images.values()) value.bitmap?.close(); this.images.clear(); this.bytes.clear(); this.byteSizes.clear(); }
}

export function paintArtwork(context, objects, { scale = 1, assets, source, alpha = 1, pathColor = '#c66b48', textColor = '#24786e' } = {}) {
  for (const object of objects) {
    context.save();
    context.transform(...objectTransform(object));
    context.globalAlpha = alpha * (object.output === false ? 0.48 : 1);
    const kind = object.kind;
    if (kind === 'image') {
      const image = assets?.image(object.assetHash, source);
      if (image) {
        const adjustment = object.adjustments || {};
        context.filter = imageFilter(adjustment);
        const crop = adjustment.cropNormalized;
        if (crop) {
          const [x, y, width, height] = Array.isArray(crop) ? crop : [crop.x, crop.y, crop.width, crop.height];
          context.drawImage(image, x * image.width, y * image.height, width * image.width, height * image.height, 0, 0, object.widthMm, object.heightMm);
        } else context.drawImage(image, 0, 0, object.widthMm, object.heightMm);
      }
    } else {
      const path = objectPath(object);
      if (path) {
        context.fillStyle = kind === 'text' ? textColor : pathColor;
        context.strokeStyle = context.fillStyle;
        context.lineWidth = Math.max(0.08, 1.15 / scale);
        const fill = kind === 'text' || object.laser?.mode === 'engraveFill' || object.extensions?.pattern?.fill === 'solid';
        if (fill) context.fill(path, object.fillRule === 'evenodd' ? 'evenodd' : 'nonzero');
        else context.stroke(path);
      }
    }
    const border = object.border?.pathD || object.border?.d;
    if (border) {
      context.filter = 'none'; context.lineWidth = Math.max(0.08, 1.15 / scale); context.strokeStyle = pathColor;
      context.stroke(new Path2D(border));
    }
    context.restore();
  }
}

export function artworkTexture(objects, bounds, assets, source) {
  const min = bounds?.min, max = bounds?.max;
  if (!min || !max || max[0] <= min[0] || max[1] <= min[1]) return null;
  const canvas = document.createElement('canvas');
  const factor = 2048 / Math.max(max[0] - min[0], max[1] - min[1]);
  canvas.width = Math.max(1, Math.ceil((max[0] - min[0]) * factor));
  canvas.height = Math.max(1, Math.ceil((max[1] - min[1]) * factor));
  const context = canvas.getContext('2d');
  context.setTransform(factor, 0, 0, factor, -min[0] * factor, -min[1] * factor);
  paintArtwork(context, objects, { scale: factor, assets, source });
  return canvas;
}

export function surfaceObjects(scene, surface) {
  const ids = new Set(surface?.objectIds || []);
  return (scene.objects || []).filter(object => ids.has(object.id));
}
