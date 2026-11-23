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
  poll() {
    try {
      for (let i = 0; i < 64; i++) { const result = this.native.invoke('iot', 'recv', this.app, {}, undefined, String(this.handle)); if (!result.value) break; this.receive(result.value); }
    } catch { clearInterval(this.timer); this.timer = null; this.failed(); }
  }
  close() {
    clearInterval(this.timer); this.timer = null;
    if (this.app) {
      try { if (this.handle) this.native.invoke('iot', 'close', this.app, {}, undefined, String(this.handle)); }
      finally { this.native.invoke('iot', 'release', this.app); this.app = null; this.handle = null; }
    }
  }
}
