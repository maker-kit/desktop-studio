import { createHash } from 'node:crypto';
import { FixedDeviceTransport } from './cloud.mjs';

export class CameraTransport extends FixedDeviceTransport {
  constructor(cloud, bytes) { super(); this.cloud = cloud; this.bytes = bytes; this.cameraSequence = this.cameraSeq = 0; this.cameraRuntime = 'camera-runtime-1'; }
  connectCamera(id) { this.cameraId = id; }
  sendCamera(method, params) {
    const id = ++this.cameraSequence; this.sent.push({ id, method, params, channel: 'camera' });
    queueMicrotask(() => {
      this.session.receive({ type: 'response', request_id: id, response: { ok: { accepted: method.split('.').at(-1) } } }, 'camera');
      if (method === 'device.camera.get_status') this.camera('idle');
    });
    if (method === 'device.camera.capture') this.request = params;
    return id;
  }
  calibration() {
    return { calibration_id: 'bed-main-v1-cal', mode: 'device_rectified', status: 'valid', workspace_id: 'bed-main',
      workspace: { width_mm: 500, height_mm: 300, origin: 'device_profile', axes: 'device_profile' }, pixel_to_workspace_mm: [1,0,0,0,1,0,0,0,1],
      calibration_asset_id: null, valid_for: { device_id: 'simulated-1', camera_id: this.cameraId, device_config_revision: 'sim-config-v1' }, measured_error_mm: 0 };
  }
  camera(phase, extra = {}) {
    let image = null;
    if (phase === 'ready') {
      this.cloud.objects.set(this.request.image_id, this.bytes);
      image = { image_id: this.request.image_id, content_type: 'image/jpeg', width_px: 500, height_px: 300, size_bytes: this.bytes.length,
        sha256: createHash('sha256').update(this.bytes).digest('hex'), captured_at: new Date().toISOString(), clock_quality: 'unsynchronized' };
    }
    const params = { device_id: 'simulated-1', camera_id: this.cameraId, runtime_id: this.cameraRuntime, device_seq: ++this.cameraSeq,
      capture_id: this.request?.capture_id, phase, image, calibration: this.calibration(), placement_revision: 'placement-1', simulated: true, ...extra };
    this.last = params; this.session.receive({ type: 'event', method: 'device.camera.state', params }, 'camera'); return params;
  }
}
