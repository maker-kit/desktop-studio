import { randomUUID } from 'node:crypto';
import { isDeepStrictEqual } from 'node:util';
import { failure } from '../workspace/tasks.mjs';
import { cameraBinding, photoCalibration, validId } from './calibration.mjs';
import { photoObject } from '../workspace/layout.mjs';

export class CameraSession {
  constructor({ device, workspace, assets, inspectImage }) {
    Object.assign(this, { device, workspace, assets, inspectImage }); this.cameras = []; this.pending = new Map(); this.retired = new Set(); this.seq = -1;
    this.authorityEpoch = randomUUID();
    workspace.layout.authority = photo => this.isCurrent(photo);
    workspace.layout.invalidateAuthority = () => { this.authorityEpoch = randomUUID(); };
  }
  public() { return { cameras: this.cameras, connected: Boolean(this.haveState), cameraId: this.binding?.camera_id || '',
    available: Boolean(this.haveState && this.state?.available !== false), phase: this.state?.phase || 'unavailable',
    capture: this.active ? { id: this.active.id, phase: this.active.phase, message: this.active.message || '', unknown: this.active.phase === 'unknown' } : null }; }
  publish() { this.device.publish(); }
  async list(signal) {
    if (!this.device.deviceId) throw failure('unavailable', '请先连接主设备');
    const value = await this.assets.ticket(`/v1/devices/${encodeURIComponent(this.device.deviceId)}/cameras`, undefined, signal, 'GET');
    if (!Array.isArray(value.cameras) || value.cameras.length > 64) throw failure('failed', '云端相机列表无效');
    this.cameras = value.cameras.map(value => cameraBinding(value, this.device.deviceId)); this.publish(); return this.public();
  }
  connect(id) {
    if (this.active && !this.active.terminal) throw failure('conflict', '原拍摄尚无权威终态，请先同步状态');
    const binding = this.cameras.find(b => b.camera_id === id && b.device_id === this.device.deviceId);
    if (!binding) throw failure('permission_denied', '请选择当前主设备的云端相机绑定');
    this.disconnected(); this.binding = binding; this.retired.clear(); this.runtime = ''; this.seq = -1; this.pending.clear();
    this.device.transport.connectCamera(binding.camera_id); this.transportReady = true; return this.sync();
  }
  send(method, params = {}) {
    const id = this.device.transport.sendCamera(method, params);
    if (!Number.isSafeInteger(id) || this.pending.has(id)) throw failure('failed', '相机请求标识无效');
    this.pending.set(id, method); return id;
  }
  sync() {
    if (!this.binding) throw failure('unavailable', '请先连接云端绑定的相机');
    if (!this.transportReady) { this.device.transport.connectCamera(this.binding.camera_id); this.transportReady = true; this.pending.clear(); }
    this.haveState = false; this.send('device.camera.get_status'); this.publish(); return this.public();
  }
  disconnected() {
    this.haveState = false; this.transportReady = false; this.pending.clear();
    if (this.active && !this.active.terminal) { this.active.phase = 'unknown'; this.active.message = '相机连接中断，拍摄终态未知'; this.active.reject?.(failure('unavailable', this.active.message)); }
    this.workspace.layout.invalidatePhotos(); this.publish();
  }
  reset() { this.disconnected(); this.binding = null; this.cameras = []; this.state = null; this.pending.clear(); this.publish(); }
  receive(message) {
    if (message.type === 'response' || message.type === 'failed') {
      const method = this.pending.get(message.request_id); if (!method) return; this.pending.delete(message.request_id);
      if (message.type === 'failed' || !message.response?.ok) { this.haveState = false; this.disconnected(); }
      // ACK confirms neither a photo nor cancellation.
      return;
    }
    if (message.type !== 'event' || message.method !== 'device.camera.state' || !this.binding) return;
    const p = message.params || {}, runtime = p.runtime_id;
    if (p.camera_id !== this.binding.camera_id || p.device_id !== this.binding.device_id || !validId(runtime)
      || !Number.isSafeInteger(p.device_seq) || p.device_seq < 0 || this.retired.has(runtime)
      || !['idle', 'capturing', 'uploading', 'ready', 'failed', 'cancelled'].includes(p.phase)) return;
    if (runtime !== this.runtime) {
      if (this.runtime) { this.retired.add(this.runtime); this.workspace.layout.invalidatePhotos(); }
      this.runtime = runtime; this.seq = -1;
      if (this.active && !this.active.terminal && this.active.runtime !== runtime) {
        this.active.phase = 'unknown'; this.active.message = '相机运行时已更换，未重放拍摄'; this.active.reject?.(failure('conflict', this.active.message));
      }
    }
    if (p.device_seq < this.seq || (p.device_seq === this.seq && this.haveState)) return;
    this.seq = p.device_seq; this.haveState = true; this.state = structuredClone(p);
    const active = this.active;
    if (active && p.capture_id === active.id && runtime === active.runtime && p.device_seq > active.afterSeq) {
      active.phase = p.phase;
      if (['ready', 'failed', 'cancelled'].includes(p.phase)) {
        active.terminal = true; active.outcome = structuredClone(p); active.resolve?.(active.outcome);
      }
    }
    const invalidPhoto = [...this.workspace.contexts.values()].some(context => {
      const photo = photoObject(context)?.extensions.cavoPhotoContext;
      return photo?.authority_epoch === this.authorityEpoch && !this.isCurrent(photo);
    });
    if (invalidPhoto) this.workspace.layout.invalidatePhotos();
    this.workspace.publish(); this.publish();
  }
  isCurrent(photo) {
    if (photo.authority_epoch !== this.authorityEpoch || !this.haveState || !this.binding || photo.device_id !== this.device.deviceId || photo.camera_runtime_id !== this.runtime
      || photo.camera_id !== this.binding.camera_id || photo.binding_revision !== this.binding.binding_revision || this.state.placement_revision !== photo.placement_revision
      || !isDeepStrictEqual(this.state.calibration, photo.calibration)) return false;
    try { photoCalibration(photo, this.binding, { unit: 'mm' }); return true; } catch { return false; }
  }
  cancel() {
    const active = this.active;
    if (active && !active.terminal && !active.cancelSent) { active.cancelSent = true; this.send('device.camera.cancel', { capture_id: active.id }); }
    return { stopping: Boolean(active && !active.terminal) };
  }
  wait(active, signal) {
    return new Promise((resolve, reject) => {
      let drain, reason;
      const finish = (error, value) => { clearTimeout(timer); clearTimeout(drain); signal?.removeEventListener('abort', abort); active.resolve = active.reject = null; error ? reject(error) : resolve(value); };
      const abort = () => {
        if (reason) return;
        reason = signal?.aborted ? failure('cancelled', '已请求停止拍摄，等待相机终态') : failure('timeout', '相机拍摄超时');
        try { this.cancel(); } catch { /* Keep unknown until authority arrives. */ }
        drain = setTimeout(() => { active.phase = 'unknown'; active.message = '相机停止尚无权威终态，请同步状态；未重放拍摄'; finish(failure('unavailable', active.message)); this.publish(); }, 10000);
      };
      const timer = setTimeout(abort, 45000);
      active.resolve = value => finish(reason || null, value); active.reject = error => finish(error);
      signal?.addEventListener('abort', abort, { once: true }); if (signal?.aborted) abort();
      if (active.outcome) active.resolve(active.outcome);
    });
  }
  async capture(context, signal) {
    if (this.active && !this.active.terminal) throw failure('conflict', '原拍摄尚无权威终态，请先同步状态');
    if (this.device.connection !== 'connected' || !this.haveState || this.state.available === false) throw failure('unavailable', '主设备与相机权威快照尚未就绪');
    if (context.view.mode === 'surface' || context.raw.scene.space3d?.nodes?.length) throw failure('unavailable', '设备照片定位仅用于二维毫米工作区');
    const frozen = { id: context.id, epoch: context.epoch, revision: context.raw.revision }, before = context.read();
    const active = { id: `cap-${randomUUID()}`, runtime: this.runtime, afterSeq: this.seq, phase: 'ticket', running: true };
    this.active = active; this.publish(); let imported;
    try {
      const ticket = await this.assets.uploadTicket('image/jpeg', signal);
      if (!Number.isFinite(Date.parse(ticket.expires_at)) || Date.parse(ticket.expires_at) <= Date.now()
        || !Object.entries(ticket.headers).some(([name, value]) => name.toLowerCase() === 'content-type' && value === 'image/jpeg')) throw failure('failed', '相机上传票据缺少有效期限或 JPEG 请求头');
      this.workspace.guard(context, frozen); signal?.throwIfAborted();
      active.imageId = ticket.object_key; active.phase = 'capturing';
      this.send('device.camera.capture', { capture_id: active.id, device_id: this.binding.device_id, workspace_id: this.binding.profile.workspace_id,
        image_id: active.imageId, upload: { url: ticket.url, method: ticket.method, headers: ticket.headers, expires_at: ticket.expires_at } });
      active.sent = true; this.publish();
      const outcome = await this.wait(active, signal);
      if (outcome.phase !== 'ready') throw failure(outcome.phase === 'cancelled' ? 'cancelled' : 'failed', outcome.phase === 'cancelled' ? '相机已确认取消' : '相机报告拍摄失败');
      const image = outcome.image || {}, transform = photoCalibration(outcome, this.binding, context.raw.scene.canvas), caps = this.binding.capabilities;
      if (image.image_id !== active.imageId || image.content_type !== 'image/jpeg' || !Number.isSafeInteger(image.width_px) || !Number.isSafeInteger(image.height_px)
        || image.width_px <= 0 || image.height_px <= 0 || image.width_px > caps.max_width_px || image.height_px > caps.max_height_px
        || image.size_bytes > 16 * 1024 * 1024 || !['synchronized', 'unsynchronized'].includes(image.clock_quality) || !Number.isFinite(Date.parse(image.captured_at))) throw failure('conflict', '相机图像元数据与冻结捕获不一致');
      active.phase = 'registering'; this.publish();
      const metadata = { capture_id: active.id, image_id: image.image_id, camera_id: outcome.camera_id, device_id: outcome.device_id,
        workspace_id: outcome.calibration.workspace_id, content_type: image.content_type, width_px: image.width_px, height_px: image.height_px,
        size_bytes: image.size_bytes, sha256: image.sha256, captured_at: image.captured_at, clock_quality: image.clock_quality,
        calibration: outcome.calibration, placement_revision: outcome.placement_revision, simulated: outcome.simulated === true };
      const registered = await this.assets.ticket('/v1/photos/complete', metadata, signal);
      if (registered.status !== 'ready' || Object.entries(metadata).some(([key, value]) => !isDeepStrictEqual(registered[key], value))) throw failure('conflict', '云端照片登记与权威捕获不一致');
      active.phase = 'downloading'; this.publish();
      const bytes = await this.assets.download({ url: `cavo-object:${image.image_id}`, sha256: image.sha256, size_bytes: image.size_bytes }, signal);
      if (bytes[0] !== 0xff || bytes[1] !== 0xd8) throw failure('failed', '照片不是有效 JPEG');
      if (!this.inspectImage) throw failure('unavailable', '图像解码检查当前不可用');
      const decoded = await this.inspectImage(bytes, signal);
      if (decoded.width !== image.width_px || decoded.height !== image.height_px) throw failure('conflict', '实际 JPEG 尺寸与权威照片元数据不一致');
      this.workspace.guard(context, frozen); signal?.throwIfAborted();
      const photo = { ...metadata, authority_epoch: this.authorityEpoch, camera_runtime_id: this.runtime, binding_revision: this.binding.binding_revision, received_at: new Date().toISOString() };
      if (!this.isCurrent(photo)) throw failure('conflict', '下载期间标定、摆放或相机运行时已变化');
      active.phase = 'importing'; this.publish();
      imported = await this.workspace.tasks.run(context.handle, 'startImportAsset', { schemaVersion: 1, expectedRevision: frozen.revision,
        name: `${active.id}.jpg`, mime: 'image/jpeg', purpose: 'source-image' }, bytes, { signal });
      context.read(); signal?.throwIfAborted();
      if (!this.isCurrent(photo)) throw failure('conflict', '导入期间照片权威状态已失效，请重新拍照');
      this.authorityEpoch = photo.authority_epoch = randomUUID();
      const previous = photoObject(context), object = { id: `photo-${randomUUID()}`, layerId: 'layer-default', kind: 'image', name: photo.simulated ? '模拟定位样本' : '设备定位照片',
        assetHash: imported.assetHash, widthMm: image.width_px, heightMm: image.height_px, transform, output: false, laser: null,
        adjustments: { cropNormalized: null, brightness: 0, contrast: 0, gamma: 1, grayscale: false, invert: false }, extensions: { cavoPhotoContext: photo } };
      context.apply([...(previous ? [{ kind: 'deleteObjects', ids: [previous.id] }] : []), { kind: 'addObject', object }], { before, assets: [imported] });
      this.workspace.layout.invalidatePhotos({ all: true, freshCapture: true }); active.phase = 'applied'; this.publish(); return { captureId: active.id, photoId: object.id };
    } catch (error) {
      if (imported) await this.workspace.artwork.rollback(context, [imported]);
      if (!active.sent) active.terminal = true;
      if (active.phase !== 'unknown') { active.phase = error.code === 'cancelled' ? 'cancelled' : 'error'; active.message = error.message; }
      this.publish(); throw error;
    } finally { active.running = false; }
  }
}
