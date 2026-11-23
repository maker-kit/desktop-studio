import { AccountService } from './cloud/account.mjs';
import { AssetService } from './cloud/assets.mjs';
import { CommunityService } from './cloud/community.mjs';
import { DeviceSession } from './device/session.mjs';
import { failure } from './workspace/tasks.mjs';

export class Connections {
  constructor(application, secureStore, fetchImpl, transport) {
    this.app = application;
    this.account = new AccountService({ config: application.settings.cloud, secureStore, fetchImpl,
      changed: () => { if (this.account) application.emit({ type: 'account', payload: this.account.public() }); } });
    this.assets = new AssetService(this.account);
    this.community = new CommunityService({ account: this.account, assets: this.assets, workspace: application.workspace, storageRoot: application.storageRoot });
    this.device = new DeviceSession({ native: application.native, workspace: application.workspace, assets: this.assets, emit: application.emit, transport });
    this.requests = new Set(); this.busy = false;
  }
  public() { return { account: this.account.public(), device: this.device.public() }; }
  async request(method, args) {
    const app = this.app, w = app.workspace;
    if (method === 'connections.status') return this.public();
    if (method === 'device.start') return this.device.confirm(args);
    if (method === 'device.stop') return this.device.stop();
    if (method === 'device.sync') return this.device.retry();
    if (method === 'connections.cancel') { for (const request of this.requests) request.abort(failure('cancelled', '连接操作已停止')); return { stopping: true }; }
    if (method === 'community.list' || method === 'community.detail') return this.run(signal => method === 'community.list' ? this.community.list(args, signal) : this.community.detail(args.id, signal));
    if (w.workflowLocked || this.busy || this.account.busy || app.agent.active || [...w.contexts.values()].some(c => c.busy)) throw failure('conflict', '请先结束当前工程、连接或设备操作');
    this.busy = true;
    try {
      switch (method) {
        case 'account.configure': {
          this.device.disconnect(); const result = this.account.configure(args);
          app.settings.cloud = result.config; await app.saveSettings(); return result;
        }
        case 'account.login': this.device.disconnect(); return await this.run(signal => this.account.login(args, signal));
        case 'account.restore': this.device.disconnect(); return await this.run(signal => this.account.restore(signal));
        case 'account.logout': this.device.disconnect(); return await this.account.logout();
        case 'account.devices': return await this.run(signal => this.account.refresh(signal));
        case 'account.claim': await this.run(signal => this.account.access(args.deviceId, { pin: args.pin, claimToken: args.claimToken, claim: true }, signal)); return this.account.public();
        case 'device.connect': return this.device.connect(await this.run(signal => this.account.access(args.deviceId, {}, signal)));
        case 'device.disconnect': return this.device.disconnect();
        case 'device.prepare': app.requireScope(args); return await this.run(signal => this.device.prepare(w.current(), signal));
        case 'community.open': return await this.run(signal => this.community.open(args.id, signal));
        case 'community.publish': app.requireScope(args); return await this.run(signal => w.mutate(args, context => this.community.publish(context, args, signal), { signal }));
        default: throw failure('unavailable', '此账户或设备操作尚未接通');
      }
    } finally { this.busy = false; }
  }
  async run(action) { const controller = new AbortController(); this.requests.add(controller); try { return await action(controller.signal); } finally { this.requests.delete(controller); } }
  stop() { for (const request of this.requests) request.abort(failure('cancelled', '应用正在关闭')); }
  shutdown() { this.stop(); this.device.shutdown(); }
}
