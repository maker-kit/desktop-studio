import { mkdir, readFile, rename, writeFile } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { randomUUID, createHash } from 'node:crypto';
import { WorkspaceService } from './workspace/service.mjs';
import { AgentService } from './agent/service.mjs';
import { modelPreferences } from './agent/configuration.mjs';
import { failure } from './workspace/tasks.mjs';
import { workspaceRoot, electronRoot } from './native-runtime.mjs';
import { surfaceTarget } from './workspace/surfaces.mjs';
import { InkService } from './workspace/ink.mjs';
import { Connections } from './connections.mjs';
import { ApplicationLifecycle } from './lifecycle.mjs';

const palettes = new Set(['laser', 'gradient', 'lavender', 'tiffany', 'orange', 'apricot', 'yellow', 'cabernet', 'glacier', 'blue', 'teal', 'green', 'coral']);
export class Application {
  constructor({ native, storageRoot, emit = () => {}, renderInk, inspectImage, secureStore, fetchImpl, deviceTransport }) {
    Object.assign(this, { native, storageRoot, emit, renderInk, inspectImage, secureStore, fetchImpl, deviceTransport });
    this.sharedAssets = native.resourcesPath && join(native.resourcesPath, 'assets');
    this.settings = { dark: false, lightTheme: 'laser', darkTheme: 'laser', font: {
      path: this.sharedAssets ? join(this.sharedAssets, 'fonts/NotoSansCJKsc-Regular.otf')
        : resolve(workspaceRoot, 'maker-kit/maker-sdk/target/mobile/ios-simulator-arm64/assets/NotoSansCJKsc-Regular.otf'),
      postscriptName: 'NotoSansCJKsc-Regular', mime: 'font/otf' } };
  }
  async initialize() {
    await mkdir(this.storageRoot, { recursive: true, mode: 0o700 });
    try { const saved = JSON.parse(await readFile(join(this.storageRoot, 'settings.json'), 'utf8')); this.updatePreferences(saved); }
    catch (error) { if (error.code !== 'ENOENT' && !(error instanceof SyntaxError)) throw error; }
    if (!this.sharedAssets) {
      const developmentServices = JSON.parse(await readFile(resolve(electronRoot, 'config/development-services.json'), 'utf8'));
      this.settings.cloud = { ...developmentServices, ...this.settings.cloud };
    }
    this.workspace = new WorkspaceService({ native: this.native, storageRoot: this.storageRoot,
      examplesRoot: this.sharedAssets ? join(this.sharedAssets, 'examples') : resolve(electronRoot, '../example/proj'), settings: this.settings, emit: this.emit });
    this.workspace.ink = new InkService(this.workspace, this.renderInk);
    const catalog = this.sharedAssets ? join(this.sharedAssets, 'artwork/catalog.json') : resolve(electronRoot, '../qt/app/shell/assets/artwork/catalog.json');
    this.artworkCatalog = JSON.parse(await readFile(catalog, 'utf8'));
    this.agent = new AgentService({ native: this.native, workspace: this.workspace, storageRoot: this.storageRoot, emit: this.emit, settings: this.settings, fetchImpl: this.fetchImpl });
    if (this.settings.agentCredentialRef) {
      try {
        if (!this.secureStore) throw new Error('安全存储不可用');
        const saved = await this.secureStore('read', this.settings.agentCredentialRef);
        if (saved?.version !== 1 || saved.baseUrl !== this.settings.agent?.baseUrl || !saved.apiKey) throw new Error('连接凭据不可用');
        this.agent.configure({ ...this.settings.agent, apiKey: saved.apiKey }, { restored: true });
      } catch {
        this.agent.connectionError = '无法恢复已保存的模型连接，请在模型设置中重试保存；原配置仍保留。';
      }
    }
    this.workspace.agentBusy = () => Boolean(this.agent.active || this.agent.resetting);
    this.workspace.adoptConversation = (source, target) => this.agent.adopt(source, target);
    this.connections = new Connections(this, this.secureStore, this.fetchImpl, this.deviceTransport);
    this.lifecycle = new ApplicationLifecycle(this);
    await this.workspace.loadRecent();
  }
  updatePreferences(args, target = this.settings) {
    if (typeof args.dark === 'boolean') target.dark = args.dark;
    for (const key of ['lightTheme', 'darkTheme']) if (palettes.has(args[key])) target[key] = args[key];
    if (args.agent && typeof args.agent.baseUrl === 'string') target.agent = modelPreferences(args.agent);
    if (typeof args.agentCredentialRef === 'string' && /^[a-f0-9]{64}$/.test(args.agentCredentialRef)) target.agentCredentialRef = args.agentCredentialRef;
    if (args.cloud && typeof args.cloud === 'object') target.cloud = Object.fromEntries(['userMcp', 'communityMcp', 'iotOrigin', 'assetOrigin', 'sessionOnly'].filter(k => Object.hasOwn(args.cloud, k)).map(k => [k, args.cloud[k]]));
  }
  async saveSettings(value = this.settings) {
    const path = join(this.storageRoot, `.settings-${randomUUID()}.json`);
    const { font, ...settings } = value;
    await writeFile(path, JSON.stringify(settings), { mode: 0o600 }); await rename(path, join(this.storageRoot, 'settings.json'));
  }
  commitSettings(prepare) {
    const pending = (this.settingsPending || Promise.resolve()).catch(() => {}).then(async () => {
      const { patch, apply = () => {}, rollback = async () => {} } = await prepare();
      const next = structuredClone(this.settings); this.updatePreferences(patch, next);
      try { await this.saveSettings(next); }
      catch (error) { await rollback().catch(() => {}); throw error; }
      Object.assign(this.settings, next); apply();
      return this.publicSettings();
    });
    this.settingsPending = pending;
    return pending;
  }
  publicSettings() { const { font, agentCredentialRef, ...settings } = this.settings; return { ...settings, agent: { ...settings.agent, ...this.agent.publicConfiguration() } }; }
  requireScope(args) {
    if (typeof args.workspaceId !== 'string' || typeof args.epoch !== 'string' || !Number.isSafeInteger(args.expectedRevision))
      throw failure('invalid_arguments', '编辑请求缺少工程身份与版本');
    this.workspace.guard(this.workspace.current(), { id: args.workspaceId, epoch: args.epoch, revision: args.expectedRevision });
    if (this.agent.active || this.agent.resetting) throw failure('conflict', '请等待或停止当前 AI 回合');
  }
  async request(method, args = {}) {
    const w = this.workspace;
    if (method === 'app.closeState') return this.lifecycle.state();
    if (method === 'app.prepareClose') return this.lifecycle.prepare(args);
    if (this.lifecycle.prepared) throw failure('conflict', '应用正在关闭');
    if (/^(connections|account|device|community|camera)\./.test(method)) return this.connections.request(method, args);
    if (this.connections.busy && !['app.bootstrap', 'asset.read', 'cam.preview', 'cam.cancel', 'fdm.preview', 'fdm.cancel', 'agent.stop'].includes(method))
      throw failure('conflict', '账户、社区或设备操作尚未结束');
    switch (method) {
      case 'app.bootstrap': return { workspace: w.snapshot(), tabs: w.tabs(), settings: this.publicSettings(),
        examples: await w.examples(), recent: await w.recentEntries(), capabilities: w.capabilities, artwork: this.artworkCatalog, connections: this.connections.public() };
      case 'settings.update': return this.commitSettings(() => ({ patch: { dark: args.dark, lightTheme: args.lightTheme, darkTheme: args.darkTheme } }));
      case 'agent.configure': {
        await this.commitSettings(async () => {
          const next = this.agent.prepareConfiguration(args);
          let reference = this.settings.agentCredentialRef, created = false;
          if (!reference || !this.agent.config || next.baseUrl !== this.agent.config.baseUrl || next.apiKey !== this.agent.config.apiKey) {
            if (!this.secureStore) throw failure('unavailable', '模型连接未保存：系统安全存储不可用，请重试。');
            reference = createHash('sha256').update(`cavo-model-v1:${randomUUID()}`).digest('hex');
            try { await this.secureStore('write', reference, { version: 1, baseUrl: next.baseUrl, apiKey: next.apiKey }); }
            catch { throw failure('unavailable', '模型连接未保存：无法写入系统安全存储，原配置仍保留。'); }
            created = true;
          }
          return { patch: { agent: next, agentCredentialRef: reference }, apply: () => { this.agent.configure(next); this.agent.connectionError = null; },
            rollback: async () => { if (created) await this.secureStore('remove', reference); } };
        });
        return this.agent.publicConfiguration();
      }
      case 'agent.select': {
        await this.commitSettings(() => ({ patch: { agent: modelPreferences({ ...this.agent.publicConfiguration(), model: args.model, automatic: args.model === 'auto' }) },
          apply: () => this.agent.select(args.model) }));
        return this.agent.publicConfiguration();
      }
      case 'agent.models': return this.agent.models((next, isCurrent) => this.commitSettings(() => {
        if (!isCurrent()) throw failure('cancelled', '连接已变化，忽略旧模型列表');
        // A model selection saved while discovery was pending wins over its snapshot.
        next = { ...next, model: this.agent.publicConfiguration().model, automatic: this.agent.publicConfiguration().automatic };
        return { patch: { agent: next }, apply: () => this.agent.configure(next) };
      }), Object.hasOwn(args, 'baseUrl') ? args : undefined);
      case 'agent.send': return this.agent.send(args);
      case 'agent.stop': return this.agent.stop();
      case 'agent.newConversation': return this.agent.newConversation();
      case 'studio.startFromPrompt': {
        if (!String(args.text || '').trim()) throw failure('invalid_arguments', '请输入创作需求');
        await w.newProject();
        return { workspace: w.snapshot() };
      }
      case 'studio.new': return w.newProject();
      case 'studio.open': if (!args.hostPath) return null; return w.open(args.hostPath);
      case 'studio.openRecent': {
        const recent = w.recent.find(entry => entry.root === args.root);
        if (!recent) throw failure('permission_denied', '请使用系统选择器打开工程');
        return w.open(recent.root);
      }
      case 'studio.removeRecent':
        if (args.confirmed !== true) throw failure('invalid_arguments', '请确认移除最近工程记录');
        return w.removeRecent(args.root);
      case 'studio.relocate': return args.hostPath ? w.relocate(args.root, args.hostPath) : null;
      case 'studio.openExample': return w.openExample(args.id);
      case 'studio.switch': return w.switch(args.id);
      case 'studio.select': if (this.agent.active) return w.snapshot(); return w.select(args);
      case 'studio.view': if (this.agent.active) throw failure('conflict', '请先停止当前 AI 回合'); return w.view(args);
      case 'asset.read': return w.asset(args);
      case 'artwork.inkSource': this.requireScope(args); return w.ink.read(w.current(), args.id);
      case 'proposal.apply': return w.proposals.apply(args.id);
      case 'proposal.reject': return w.proposals.reject(args.id);
      case 'cam.cancel': this.operation?.abort(failure('cancelled', '加工预览已停止')); return { stopping: Boolean(this.operation) };
      case 'fdm.cancel': this.operation?.abort(failure('cancelled', '切片已停止')); return { stopping: Boolean(this.operation) };
      case 'fdm.preview': return w.fdm.preview(w.current(), args.jobId);
      case 'cam.preview': {
        const artifact = w.camService.artifact(w.current());
        if (args.artifactId && artifact.id !== args.artifactId) throw failure('conflict', '加工预览已变化');
        return artifact.preview;
      }
      case 'studio.import': return this.importArchive(args);
    }
    this.requireScope(args);
    if (method === 'studio.close') return this.close(args);
    if (method === 'fdm.dispatch' || method === 'fdm.start') {
      if (w.contextBusy(w.current()) || w.workflowLocked) throw failure('conflict', '当前工程正在执行操作');
      try { return await (method === 'fdm.dispatch' ? w.fdm.dispatch(w.current(), args) : w.fdm.start(w.current(), args)); }
      finally { w.publish(); }
    }
    // A labelled fixed sample for checking the print chain without a model connection.
    if (method === 'fdm.sample') return w.proposals.generate({ model: w.fdm.sample() }, w.snapshot(), new AbortController().signal);
    if (method === 'furniture.generate') return w.proposals.generate(args, w.snapshot(), new AbortController().signal);
    const controller = new AbortController();
    this.operation = controller;
    try { return await w.mutate(args, context => this.mutation(method, args, context, controller.signal)); }
    finally { if (this.operation === controller) this.operation = null; }
  }
  async mutation(method, args, context, signal) {
    const w = this.workspace, scope = context.snapshot();
    switch (method) {
      case 'studio.save': { const result = context.request('save'); await w.remember(context); return result; }
      case 'studio.rename': {
        const title = String(args.title || '').trim();
        if (!title || title.length > 160) throw failure('invalid_arguments', '作品名称应为 1–160 个字符');
        return context.apply([{ kind: 'setProjectTitle', title }]);
      }
      case 'studio.cover': {
        if (!args.hostPath) return null;
        const before = context.read(), bytes = await readFile(args.hostPath); signal.throwIfAborted(); context.assertRevision(before.revision);
        if (before.dirty || !before.headToken) throw failure('conflict', '请先保存当前工程，再选择与已保存内容对应的 PNG 封面');
        if (bytes.length > 16 * 1024 * 1024) throw failure('invalid_arguments', '封面超过 16 MiB');
        const result = await w.tasks.run(context.handle, 'startSetCover', { schemaVersion: 1, sourceRevision: before.revision, sourceHeadToken: before.headToken,
          capture: { kind: '2d', scope: 'completeArtwork' } }, bytes, { signal });
        context.read(); context.history.record(before, result, context.raw); return result;
      }
      case 'studio.undo': return context.history.replay(true);
      case 'studio.redo': return context.history.replay(false);
      case 'studio.check': return context.request('check');
      case 'studio.checkout': { const result = context.request('checkout'); context.checkout = result; return result; }
      case 'studio.refresh': return context.request('refresh', { workspaceBaseToken: args.workspaceBaseToken }, { history: true });
      case 'studio.export': if (!args.hostPath) return null;
        return w.tasks.run(context.handle, 'startExportArchive', { schemaVersion: 1, destination: args.hostPath }, undefined, { signal, consume: (_task, poll) => poll });
      case 'artwork.text': return w.artwork.text(context, args, { signal, scope });
      case 'artwork.image': if (!args.hostPath) return null;
        return w.artwork.image(context, { ...args, path: args.hostPath }, { signal, scope });
      case 'artwork.addPath': return w.artwork.addPath(context, args, { scope });
      case 'artwork.transform': return w.batchArtwork.apply(context, { ids: [args.id], action: 'transforms', transforms: [{ id: args.id, transform: args.transform }] });
      case 'artwork.batch': return w.batchArtwork.apply(context, args);
      case 'artwork.properties': return w.artwork.properties(context, args);
      case 'artwork.traceApply': return w.artwork.commitTrace(context, args);
      case 'artwork.pattern': {
        const pattern = this.artworkCatalog.patterns.find(p => p.key === args.key);
        if (!pattern) throw failure('invalid_arguments', '未找到图案');
        return w.artwork.addPath(context, { pathD: pattern.d, name: pattern.label, transform: args.transform || [.4, 0, 0, .4, 52, 52], mode: 'engraveFill', extensions: { cavoPattern: pattern.key } }, { scope });
      }
      case 'artwork.border': return context.apply([{ kind: 'setObjectBorder', id: args.id, border: args.border }]);
      case 'artwork.delete': {
        return w.batchArtwork.apply(context, { ...args, action: 'delete', ids: [args.id] });
      }
      case 'artwork.trace': return w.artwork.trace(context, args, { signal, scope });
      case 'artwork.ink': return w.ink.store(context, args, { signal, scope });
      case 'furniture.edit': return context.request('generateFurniture', args.design ? { design: args.design } : { params: args.params }, { history: true });
      case 'model.import': return w.models.import(context, args, signal);
      case 'model.delete': return w.models.delete(context, args);
      case 'model.transform': return context.apply([{ kind: 'set3dNodeTransform', id: args.id, localTransform: args.localTransform }]);
      case 'glass.setup': return w.glass.setup(context, args);
      case 'layout.addMaterial': return w.layout.addMaterial(context, args);
      case 'layout.lock': return w.layout.lock(context);
      case 'layout.unlock': return w.layout.unlock(context);
      case 'layout.clearPhoto': return w.layout.clearPhoto(context);
      case 'model.sample': {
        const before = context.read();
        const result = await w.tasks.run(context.handle, 'startSampleMeshPoints', { schemaVersion: 1, expectedRevision: before.revision,
          id: `points-${randomUUID()}`, sourceNodeId: args.nodeId, targetSpacingMm: args.targetSpacingMm,
          materialBoundsMm: args.materialBoundsMm, marginMm: args.marginMm }, undefined, { signal });
        context.read(); context.history.record(before, result, context.raw); context.cam = undefined;
        if (result.nodeId) context.selection = { nodeId: result.nodeId };
        return result;
      }
      case 'cam.generate': return w.generateCam(context, args, signal);
      case 'fdm.setup': return w.fdm.setup(context, args);
      case 'fdm.place': return w.fdm.place(context, args);
      case 'fdm.slice': return w.fdm.slice(context, signal);
      case 'cam.export': {
        if (!args.hostPath) return null;
        const artifact = w.camService.artifact(context);
        await writeFile(args.hostPath, JSON.stringify(artifact.plan, null, 2), { flag: 'wx', mode: 0o600 });
        return { exported: true };
      }
      default: throw failure('unavailable', `尚未接通的应用操作：${method}`);
    }
  }
  async close(args) {
    const w = this.workspace, context = w.current();
    if (args.confirmed !== true || w.contextBusy(context) || w.workflowLocked || this.agent.active || this.agent.resetting)
      throw failure('conflict', '请先确认关闭并结束当前操作');
    context.busy = true;
    try {
      await this.agent.releaseContext(context);
      w.proposals.invalidate(context, '工程已关闭，旧候选已过期');
      this.native.invoke('maker', 'releaseProject', context.handle);
      w.contexts.delete(context.id); w.activeId = [...w.contexts.keys()].at(-1) || null;
      return w.snapshot();
    } finally { context.busy = false; w.publish(); }
  }
  async importArchive(args) {
    if (!args.hostPath) return null;
    if (this.agent.active || this.workspace.hasWork()) throw failure('conflict', '请先结束当前操作');
    const root = join(this.storageRoot, 'projects', randomUUID());
    await this.workspace.tasks.run(0, 'startImportArchive', { schemaVersion: 1, archive: args.hostPath, root }, undefined, { consume: (_task, poll) => poll });
    return this.workspace.open(root);
  }
  async shutdown() { this.operation?.abort(failure('cancelled', '应用正在关闭')); this.connections.shutdown(); await this.agent.shutdown(); await this.workspace.shutdown(); }
}
