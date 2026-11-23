import { failure } from '../workspace/tasks.mjs';

export class NativeDeviceTransport {
  constructor(native, receive, failed) { Object.assign(this, { native, receive, failed }); }
  connect(access) {
    this.close();
    try {
      this.app = this.native.invoke('iot', 'create', 0, access.config).handle;
      this.handle = this.native.invoke('iot', 'connect', this.app, { role: 'device', id: access.deviceId }).handle;
      this.timer = setInterval(() => this.poll(), 25);
    } catch { this.close(); throw failure('unavailable', 'IoT 原生连接失败，请检查授权与 Broker'); }
  }
  send(method, params) {
    if (!this.app || !this.handle) throw failure('unavailable', '设备尚未连接');
    try { return this.native.invoke('iot', 'send', this.app, params, undefined, `${this.handle}\n${method}`).handle; }
    catch { throw failure('unavailable', 'IoT 请求未被原生通道接受'); }
  }
  connectCamera(cameraId) {
    if (!this.app || !this.handle) throw failure('unavailable', '请先连接主设备');
    this.closeCamera();
    this.cameraHandle = this.native.invoke('iot', 'connect', this.app, { role: 'device', id: cameraId }).handle;
  }
  sendCamera(method, params) {
    if (!this.app || !this.cameraHandle) throw failure('unavailable', '相机端点尚未连接');
    return this.native.invoke('iot', 'send', this.app, params, undefined, `${this.cameraHandle}\n${method}`).handle;
  }
  closeCamera() {
    if (this.app && this.cameraHandle) this.native.invoke('iot', 'close', this.app, {}, undefined, String(this.cameraHandle));
    this.cameraHandle = null;
  }
  poll() {
    for (const [channel, handle] of [['main', this.handle], ['camera', this.cameraHandle]]) {
      if (!handle) continue;
      try { for (let i = 0; i < 64; i++) { const result = this.native.invoke('iot', 'recv', this.app, {}, undefined, String(handle)); if (!result.value) break; this.receive(result.value, channel); } }
      catch { if (channel === 'main') { clearInterval(this.timer); this.timer = null; } else { try { this.closeCamera(); } catch { this.cameraHandle = null; } } this.failed(channel); }
    }
  }
  close() {
    clearInterval(this.timer); this.timer = null;
    if (this.app) {
      try { this.closeCamera(); if (this.handle) this.native.invoke('iot', 'close', this.app, {}, undefined, String(this.handle)); }
      finally { this.native.invoke('iot', 'release', this.app); this.app = null; this.handle = null; }
    }
  }
}
