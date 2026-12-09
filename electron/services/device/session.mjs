import { randomUUID } from 'node:crypto';
import { setTimeout as delay } from 'node:timers/promises';
import { failure } from '../workspace/tasks.mjs';
import { NativeDeviceTransport } from './transport.mjs';
import { JobRecovery } from './recovery.mjs';

const activePhases = new Set(['downloading', 'loading', 'running', 'paused']);
const preparationSteps = { uploading: 0, synchronizing: 1, awaiting_acceptance: 1, awaiting_downloaded: 1,
  awaiting_loaded: 2, awaiting_homed: 3, preflight: 4, ready: 5, awaiting_running: 5, running: 5 };
const terminal = new Set(['finished', 'failed', 'cancelled']);
const validId = value => typeof value === 'string' && /^[A-Za-z0-9._:-]{1,128}$/.test(value);
export class DeviceSession {
  constructor({ native, workspace, assets, storageRoot, emit = () => {}, transport, now = Date.now }) {
    Object.assign(this, { workspace, assets, emit, now });
    this.transport = transport || new NativeDeviceTransport(native, (message, channel) => this.receive(message, channel), channel => channel === 'camera' ? this.camera?.disconnected() : this.disconnected());
    this.connection = 'disconnected'; this.pending = new Map(); this.retired = new Set(); this.runtime = ''; this.jobSeq = this.positionSeq = -1;
    this.recovery = new JobRecovery(storageRoot);
    try {
      const saved = this.recovery.load();
      if (saved && !saved.owner.terminal && !saved.owner.abandoned) {
        this.owner = { ...saved.owner, recovered: true, observationOnly: true, stage: 'unknown', message: saved.owner.jobId
          ? '上次进程未确认作业终态；恢复原账户与 Electron 身份后仅观察，不重放命令'
          : '上次下载缺少作业身份回执，现有设备状态不能按产物 hash 关联，归属保持未知' };
        this.deviceId = this.owner.deviceId; this.runtime = saved.observedRuntime || '';
        this.retired = new Set(saved.retired); this.workspace.setWorkflowLock(true);
      }
    } catch (error) { this.recoveryError = error.message; this.workspace.setWorkflowLock(true); }
    this.timer = setInterval(() => this.tick(), 100); this.timer.unref?.();
  }
  public() {
    return { connection: this.connection, syncError: this.syncError || '', deviceId: this.deviceId || '', deviceName: this.access?.deviceId === this.deviceId ? this.access?.deviceName : undefined, runtimeId: this.runtime, recoveryError: this.recoveryError,
      recoveryRequired: Boolean(this.owner?.recovered && !this.owner.terminal && !this.owner.abandoned), job: this.job, position: this.position, camera: this.camera?.public(),
      preparation: this.owner ? { id: this.owner.id, stage: this.owner.stage, projectId: this.owner.frozen.id, revision: this.owner.frozen.revision,
        scope: this.owner.scope, step: this.owner.step, uploaded: this.owner.uploaded === true, stepFailed: this.owner.stepFailed === true,
        planHash: this.owner.planHash, artifactHash: this.owner.hash, sizeBytes: this.owner.size, jobId: this.owner.jobId || '', runtimeId: this.owner.runtime,
        message: this.owner.message || '', projectTitle: this.owner.project?.title, recovered: Boolean(this.owner.recovered), canStop: this.canStopRecovered(), canAbandon: this.canAbandon(), canStart: this.canStart(), startSent: Boolean(this.owner.startSent), cancelSent: Boolean(this.owner.cancelSent), locked: !this.owner.terminal && !this.owner.abandoned } : null };
  }
  persist() {
    if (this.recoveryError) throw failure('unavailable', this.recoveryError);
    try { this.recovery.save(this.owner, this.runtime, this.retired); }
    catch { this.recoveryError = '设备作业归属记录无法持久保存；已阻止新命令，请保留当前进程并检查应用数据目录'; this.unknown(this.recoveryError); throw failure('unavailable', this.recoveryError); }
  }
  publish() { try { this.persist(); } catch { this.workspace.setWorkflowLock(true); } this.emit({ type: 'device', payload: this.public() }); }
  recover(access) {
    const owner = this.owner, principal = access.principal;
    if (this.recoveryError) throw failure('unavailable', this.recoveryError);
    if (!owner?.recovered || owner.terminal || owner.abandoned || access.deviceId !== owner.deviceId || !principal
      || ['appId', 'userId', 'accountKey'].some(key => principal[key] !== owner.principal[key]))
      throw failure('permission_denied', '恢复需要原账户、服务配置与已保存的独立 Electron App 身份');
    this.transport.close(); this.pending.clear(); this.access = access;
    this.jobSeq = this.positionSeq = -1; this.job = this.position = null; this.haveJob = this.havePosition = false;
    this.transport.connect(access); return this.sync();
  }
  connect(access) {
    if (this.owner && !this.owner.terminal && !this.owner.abandoned) throw failure('conflict', '原作业尚无权威终态，不能切换设备');
    this.camera?.reset();
    this.transport.close(); this.pending.clear(); this.retired.clear(); this.runtime = ''; this.jobSeq = this.positionSeq = -1; this.job = this.position = null;
    this.access = access; this.deviceId = access.deviceId; this.connection = 'connecting'; this.publish();
    try { this.transport.connect(access); this.sync(); } catch (error) { this.connection = 'disconnected'; this.publish(); throw error; }
    return this.public();
  }
  send(method, params = {}) {
    this.persist();
    const id = this.transport.send(method, params);
    if (!Number.isSafeInteger(id) || this.pending.has(id)) throw failure('failed', 'IoT 请求标识无效');
    this.pending.set(id, { method, deadline: this.now() + 15000 }); return id;
  }
  sync() {
    if (!this.access) throw failure('unavailable', '请先连接账户设备');
    this.haveJob = this.havePosition = false; this.syncError = ''; this.connection = 'recovering'; this.syncDeadline = this.now() + 15000;
    this.send('device.device.get_status'); this.publish(); return this.public();
  }
  retry() {
    if (!this.access) throw failure('unavailable', '没有可恢复的 Electron 设备连接');
    if (this.connection === 'disconnected') { this.camera?.disconnected(); this.transport.connect(this.access); }
    return this.sync();
  }
  disconnected() {
    if (this.connection === 'recovering') this.syncError = '收到两份快照前原生通道已断开';
    this.connection = 'disconnected'; this.haveJob = this.havePosition = false; this.camera?.disconnected(); this.unknown('连接中断，尚未收到作业终态'); this.publish(); }
  unknown(message, failed = false) {
    if (failed && this.owner && !this.owner.terminal) this.owner.stepFailed = true;
    if (this.owner && !this.owner.terminal && !this.owner.abandoned) { this.owner.stage = 'unknown'; this.owner.observationOnly = true; this.owner.message = message; this.owner.deadline = null; this.workspace.setWorkflowLock(true); }
  }
  transition(stage) {
    if (Object.hasOwn(preparationSteps, stage)) this.owner.step = preparationSteps[stage];
    this.owner.stage = stage; this.owner.deadline = ['ready', 'running', 'unknown'].includes(stage) ? null : this.now() + 15000; }
  tick() {
    let changed = false;
    for (const [id, request] of this.pending) if (request.deadline < this.now()) { this.pending.delete(id); if (request.method !== 'device.device.get_status' || this.connection !== 'connected') this.unknown('设备响应超时，作业状态未知；请同步状态'); changed = true; }
    if (this.syncDeadline && this.connection === 'recovering' && this.syncDeadline < this.now()) { this.connection = 'disconnected'; this.syncDeadline = null;
      const missing = [!this.haveJob && '作业', !this.havePosition && '位置'].filter(Boolean).join('、');
      this.syncError = `等待同一运行时的${missing}快照超时`;
      this.unknown('设备快照超时，状态未知'); changed = true; }
    if (this.owner?.deadline && this.owner.deadline < this.now()) { this.unknown('等待权威设备状态超时；未重放任何命令'); changed = true; }
    if (changed) this.publish();
  }
  accept(params, position) {
    const runtime = params.runtime_id, seq = params.device_seq;
    if (!validId(runtime) || !Number.isSafeInteger(seq) || seq < 0 || this.retired.has(runtime)) return false;
    if (runtime !== this.runtime) {
      if (this.runtime) this.retired.add(this.runtime);
      this.runtime = runtime; this.jobSeq = this.positionSeq = -1; this.haveJob = this.havePosition = false; this.job = this.position = null;
      if (this.owner && runtime !== this.owner.runtime) this.unknown('设备运行时已更换，原作业归属无法确认');
    }
    const key = position ? 'positionSeq' : 'jobSeq', have = position ? 'havePosition' : 'haveJob';
    if (seq < this[key] || (seq === this[key] && this[have])) return false;
    this[key] = seq; this[have] = true;
    if (this.haveJob && this.havePosition) { this.connection = 'connected'; this.syncDeadline = null; this.syncError = ''; }
    return true;
  }
  receive(message, channel = 'main') {
    if (channel === 'camera') { this.camera?.receive(message); return; }
    try {
      if (message.type === 'failed' || message.type === 'response') {
        const pending = this.pending.get(message.request_id); if (!pending) return;
        this.pending.delete(message.request_id);
        if (message.type === 'failed' || message.response?.err || !message.response?.ok) {
          if (pending.method === 'device.device.get_status' && this.connection === 'recovering') {
            const reason = message.response?.err?.message;
            this.syncError = message.type === 'failed' ? '未收到状态请求应答' :
              reason === 'observer capacity reached' ? '设备观察者席位已满' : '设备拒绝状态请求';
            if (message.type === 'response') {
              this.connection = 'disconnected';
              this.syncDeadline = null;
            }
          }
          this.unknown('设备拒绝请求或响应未确认，请同步权威状态', Boolean(message.response?.err)); this.publish(); return;
        }
        if (pending.method === 'device.job.download' && this.owner?.stage === 'awaiting_acceptance' && !this.owner.observationOnly) {
          const value = message.response.ok;
          if (value.accepted !== 'download' || !validId(value.job_id)) { this.unknown('下载响应缺少明确作业身份'); this.publish(); return; }
          this.owner.jobId = value.job_id; this.transition('awaiting_downloaded'); this.advance();
        }
        // Every other ACK confirms acceptance only. It never means loaded,
        // homed, running, cancelled or finished.
        this.publish(); return;
      }
      if (message.type !== 'event') return;
      const p = message.params || {};
      if (['device.job.state', 'job.state'].includes(message.method)) {
        if (!['empty', 'downloading', 'downloaded', 'loading', 'loaded', 'running', 'paused', 'finished', 'failed', 'cancelled'].includes(p.phase) || !this.accept(p, false)) return;
        this.job = { runtime_id: p.runtime_id, device_seq: p.device_seq, job_id: p.job_id || '', phase: p.phase, simulated: p.simulated === true,
          ...(typeof p.reason === 'string' ? { reason: p.reason } : {}),
          ...(Object.hasOwn(p, 'readiness') ? { readiness: {
            readySeq: typeof p.readiness?.ready_seq === 'string' && /^[1-9][0-9]{0,19}$/.test(p.readiness.ready_seq) ? p.readiness.ready_seq : null
          } } : {}) };
        const progress = p.progress;
        if (progress?.mode === 'determinate' && Number.isFinite(progress.percent) && progress.percent >= 0 && progress.percent <= 100) this.job.progress = { mode: 'determinate', percent: progress.percent };
        if (Number.isSafeInteger(progress?.bytes_received) && progress.bytes_received >= 0) this.job.bytesReceived = progress.bytes_received;
        if (Number.isSafeInteger(progress?.bytes_total) && progress.bytes_total >= 0) this.job.bytesTotal = progress.bytes_total;
      } else if (message.method === 'device.jog.position') {
        if (!this.accept(p, true)) return;
        this.position = { runtime_id: p.runtime_id, device_seq: p.device_seq, homing: ['homed', 'failed', 'homing', 'unhomed'].includes(p.homing) ? p.homing : 'unknown' };
      } else return;
      this.advance(); this.publish();
    } catch { this.unknown('设备事件处理未完成，未重放命令'); this.publish(); }
  }
  identityValid({ allowRuntimeChange = false } = {}) {
    const owner = this.owner; if (!owner) return false;
    try {
      const context = this.workspace.current(), artifact = this.workspace.camService.dispatchArtifact(context);
      this.workspace.guard(context, owner.frozen);
      return owner.deviceId === this.deviceId && (allowRuntimeChange || owner.runtime === this.runtime) && artifact.id === owner.artifactId && artifact.plan.planHash === owner.planHash
        && artifact.authorityHash === owner.authorityHash
        && artifact.jobMetadata.sizeBytes === owner.size && artifact.jobMetadata.sha256 === owner.hash;
    } catch { return false; }
  }
  canStart() {
    const o = this.owner;
    return Boolean(o && !o.terminal && o.stage === 'ready' && !o.observationOnly && !o.cancelRequested && !o.startSent && this.connection === 'connected'
      && this.haveJob && this.havePosition && this.job?.job_id === o.jobId && this.job.phase === 'loaded' && this.job.simulated === true && this.position?.homing === 'homed'
      && (!this.job.readiness || this.job.readiness.readySeq) && this.positionSeq > o.homeAfterSeq && this.identityValid());
  }
  canStopRecovered() {
    const o = this.owner;
    return Boolean(o?.recovered && !o.terminal && !o.cancelSent && !this.recoveryError && o.jobId && o.deviceId === this.deviceId
      && o.runtime === this.runtime && this.connection === 'connected' && this.haveJob && this.havePosition && this.job?.job_id === o.jobId);
  }
  canAbandon() {
    const o = this.owner;
    return Boolean(o && !o.recovered && !o.terminal && !o.abandoned && o.stage === 'unknown' && !o.startSent && !this.recoveryError
      && this.connection === 'connected' && this.haveJob && this.havePosition && this.runtime && o.runtime !== this.runtime
      && this.job?.simulated === true && this.position?.homing !== 'homing'
      && ['empty', 'downloaded', 'loaded', 'finished', 'failed', 'cancelled'].includes(this.job.phase) && this.identityValid({ allowRuntimeChange: true }));
  }
  abandon(args) {
    if (!this.canAbandon() || args.confirmed !== true || args.preparationId !== this.owner.id || args.runtimeId !== this.runtime
      || args.jobSequence !== this.jobSeq || args.positionSequence !== this.positionSeq)
      throw failure('conflict', '工程、产物或新运行时快照已变化，未放弃旧准备');
    this.owner.stage = 'abandoned'; this.owner.abandoned = true; this.owner.deadline = null;
    this.owner.message = '用户已放弃本地旧准备；原作业终态仍未知，未接管设备作业';
    try { this.persist(); } catch (error) { this.owner.abandoned = false; this.owner.stage = 'unknown'; throw error; }
    this.workspace.setWorkflowLock(false); this.publish(); return this.public();
  }
  async prepare(context, signal, authorization) {
    if (authorization?.preparationMotionConfirmed !== true) throw failure('permission_denied', '请先确认准备阶段可进行虚拟回零');
    if (authorization.deviceId !== this.deviceId || authorization.runtimeId !== this.runtime)
      throw failure('conflict', '设备或运行实例已变化，请重新确认准备');
    if (this.owner && !this.owner.terminal && !this.owner.abandoned) throw failure('conflict', '原作业尚未结束，不能重复准备');
    if (this.connection !== 'connected' || !this.haveJob || !this.havePosition) throw failure('unavailable', '请先取得同一运行时的作业与位置快照');
    if (activePhases.has(this.job.phase) || this.position?.homing === 'homing') throw failure('conflict', '设备已有活动作业');
    const artifact = this.workspace.camService.dispatchArtifact(context);
    if (authorization.planHash !== artifact.plan.planHash) throw failure('conflict', '加工计划已变化，请重新确认准备');
    if (this.job.simulated !== true)
      throw failure('permission_denied', '当前 SDK 作业仅支持 cavo-virtual-c-v1 虚拟设备，尚无物理机型契约');
    if (!this.access?.principal) throw failure('unavailable', '设备连接缺少持久归属身份');
    const owner = { id: randomUUID(), frozen: { ...artifact.frozen }, artifactId: artifact.id, planHash: artifact.plan.planHash, authorityHash: artifact.authorityHash,
      scope: { target: artifact.target, coordinateSpace: artifact.jobMetadata.coordinateSpace, unit: artifact.jobMetadata.unit,
        profile: structuredClone(artifact.jobMetadata.profile), ...(artifact.jobMetadata.surfaceBindingId ? { surfaceBindingId: artifact.jobMetadata.surfaceBindingId } : {}) },
      project: { root: context.root, title: context.raw.projectTitle || '未命名作品', headToken: context.raw.headToken }, principal: this.access.principal,
      hash: artifact.jobMetadata.sha256, size: artifact.job.length, deviceId: this.deviceId, runtime: this.runtime, stage: 'uploading', step: 0 };
    this.owner = owner; this.workspace.setWorkflowLock(true); this.publish();
    try {
      const uploaded = await this.assets.upload(artifact.job, artifact.jobMetadata.mime, { kind: 'job', signal });
      if (uploaded.sha256 !== owner.hash || uploaded.size_bytes !== owner.size) throw failure('conflict', '上传产物与冻结 SDK 作业不一致');
      owner.uploaded = true;
      this.transition('synchronizing'); this.publish();
      const ticket = await this.assets.downloadTicket(uploaded, signal);
      this.assets.signed(ticket, 'GET');
      if (!this.identityValid()) throw failure('conflict', '工程、计划或设备归属已变化');
      this.sync();
      const deadline = this.now() + 15000;
      while (this.connection === 'recovering' && this.now() < deadline) { signal?.throwIfAborted(); await delay(10); }
      if (this.connection !== 'connected' || !this.identityValid() || activePhases.has(this.job.phase) || this.position?.homing === 'homing' || this.job.simulated !== true)
        throw failure('conflict', '下发前快照未通过工程、运行时或虚拟设备核验');
      signal?.throwIfAborted(); this.transition('awaiting_acceptance'); owner.downloadSent = true;
      this.send('device.job.download', { file_url: ticket.url }); this.publish(); return this.public();
    } catch (error) {
      if (owner.downloadSent) this.unknown('下载请求状态未确认；请同步设备，不能重新准备');
      else { owner.stage = 'preparation_failed'; owner.terminal = true; owner.message = error.message; this.workspace.setWorkflowLock(false); }
      this.publish(); throw error;
    }
  }
  advance() {
    const o = this.owner;
    if (!o || o.terminal || o.abandoned || !o.jobId || o.runtime !== this.runtime) return;
    if (this.job?.job_id === o.jobId && terminal.has(this.job.phase) && (!o.recovered || (this.connection === 'connected' && this.haveJob && this.havePosition))) {
      this.workspace.layout.invalidatePhotos();
      if (this.job.phase === 'finished' && o.startSent) o.step = 6;
      o.stage = this.job.phase; o.terminal = true; o.deadline = null; o.message = this.job.reason || ''; this.workspace.setWorkflowLock(false); return;
    }
    if (o.observationOnly) return;
    if (!this.identityValid()) { this.unknown('工程、计划或作业归属已变化'); return; }
    if (this.job?.job_id && this.job.job_id !== o.jobId) {
      // The real device may acknowledge a download before its first state event; only the previous job's terminal snapshot can still be current then.
      if (o.stage === 'awaiting_downloaded' && terminal.has(this.job.phase)) return;
      this.unknown('权威设备作业与当前准备的作业不一致'); return;
    }
    if (this.connection !== 'connected') return;
    if (this.job?.job_id === o.jobId && this.job.simulated !== true) {
      this.unknown('设备未确认虚拟作业身份，已停止推进准备');
      return;
    }
    if (o.stage === 'ready' && (this.job?.phase !== 'loaded' || this.position?.homing !== 'homed')) {
      this.unknown('设备状态已变化，启动确认失效');
      return;
    }
    if (o.cancelRequested && !o.cancelSent) { o.cancelSent = true; this.transition('awaiting_cancelled'); this.send('device.job.cancel', { job_id: o.jobId }); return; }
    if (this.job?.job_id !== o.jobId) return;
    if (o.stage === 'awaiting_downloaded' && this.job.phase === 'downloaded') { this.transition('awaiting_loaded'); this.send('device.job.load', { job_id: o.jobId }); }
    else if (o.stage === 'awaiting_loaded' && this.job.phase === 'loaded') { o.homeAfterSeq = Math.max(this.jobSeq, this.positionSeq); this.transition('awaiting_homed'); this.send('device.device.home'); }
    else if (o.stage === 'awaiting_homed' && this.positionSeq > o.homeAfterSeq) {
      if (this.position?.homing === 'failed') this.unknown('设备报告回零失败；没有启动作业', true);
      else if (this.position?.homing === 'homed' && this.job.phase === 'loaded') {
        this.transition('preflight'); this.publish();
        if (!this.identityValid() || this.recoveryError) this.unknown('加工预检未通过，请检查工程和作业归属', true);
      }
    } else if (o.stage === 'awaiting_running' && this.job.phase === 'running') this.transition('running');
    if (o.stage === 'preflight' && this.job.phase === 'loaded' && (!this.job.readiness || this.job.readiness.readySeq)) this.transition('ready');
  }
  confirm(input) {
    if (input.confirmed !== true || input.preparationId !== this.owner?.id || input.jobId !== this.owner?.jobId || !this.canStart()) throw failure('conflict', '启动确认已过期，请检查工程、设备、作业和回零状态');
    this.owner.startSent = true; this.transition('awaiting_running');
    const guard = this.job.readiness ? { runtime_id: this.runtime, ready_seq: this.job.readiness.readySeq } : {};
    try { this.send('device.job.start', { job_id: this.owner.jobId, ...guard }); } catch (error) { this.unknown('启动命令未确认；等待权威设备状态'); throw error; }
    finally { this.publish(); }
    return this.public();
  }
  stop() {
    if (!this.owner || this.owner.terminal || this.owner.abandoned) return this.public();
    if (this.owner.observationOnly) {
      if (!this.canStopRecovered()) throw failure('conflict', '作业归属未知，请先同步权威状态；未向其他作业发送停止');
      this.owner.cancelRequested = this.owner.cancelSent = true; this.transition('awaiting_cancelled');
      try { this.send('device.job.cancel', { job_id: this.owner.jobId }); }
      catch (error) { this.unknown('停止命令未确认，请同步权威终态'); throw error; }
      finally { this.publish(); }
      return this.public();
    }
    this.owner.cancelRequested = true;
    this.advance(); this.publish(); return this.public();
  }
  disconnect() {
    if (this.owner && !this.owner.terminal && !this.owner.abandoned) throw failure('conflict', '请先等待作业权威终态');
    this.camera?.reset(); this.transport.close(); this.pending.clear(); this.connection = 'disconnected'; this.syncError = ''; this.access = null; this.job = this.position = null; this.publish(); return this.public();
  }
  shutdown() { clearInterval(this.timer); this.disconnected(); this.transport.close(); }
}
