import { createHash, randomUUID } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { mkdir, readFile, rm, writeFile } from 'node:fs/promises';
import { dirname, join, resolve } from 'node:path';
import { setTimeout as delay } from 'node:timers/promises';
import { decodeMesh, transform } from '../../renderer/geometry.mjs';
import { electronRoot } from '../native-runtime.mjs';
import { failure } from '../workspace/tasks.mjs';
import { parseGcode } from './gcode.mjs';
import { VirtualPrinter } from './printer.mjs';
import { defaultAssignments, digests, place, printableParts, printModelKind, readSetup, setupEdits, setupIssues, updateSetup } from './setup.mjs';
export { printModelKind };
import { PrusaSlicer } from './slicer.mjs';
import { buildModel } from './solids.mjs';
import { build3mf } from './threemf.mjs';

const sha256 = bytes => createHash('sha256').update(bytes).digest('hex');

// FDM print jobs: a contract of their own, separate from laser CAM and IoT jobs.
// The SDK project owns parts, placement and filament setup; a job is the sliced
// G-code bound to the project revision and the digests it was sliced from.
export class FdmService {
  constructor(workspace) {
    this.workspace = workspace;
    this.config = JSON.parse(readFileSync(resolve(electronRoot, 'config/fdm.json'), 'utf8'));
    this.slicer = new PrusaSlicer(this.config, workspace.storageRoot, workspace.native.resourcesPath);
    this.printer = new VirtualPrinter({ ...this.config.virtualPrinter, model: this.config.printer.id, slots: this.config.slots.length,
      spool: join(workspace.storageRoot, 'fdm', 'virtual-printer') });
  }
  snapshot(context) {
    const config = this.config, setup = readSetup(context.raw.scene, config);
    if (!setup.parts.length) return null;
    const state = context.fdm || {}, job = state.job, current = digests(setup, config);
    const stale = Boolean(job) && (job.modelDigest !== current.modelDigest || job.configDigest !== current.configDigest);
    const issues = [...setupIssues(setup, config), ...(job && !stale ? this.jobIssues(job, setup) : [])];
    return {
      printer: { id: config.printer.id, label: config.printer.label, bedMm: config.printer.bedMm, heightMm: config.printer.heightMm },
      engine: { id: config.engine.id, version: config.engine.version }, process: config.process.label, vase: Boolean(setup.vase),
      materials: config.materials.map(({ id, label }) => ({ id, label })), slots: setup.slots, generated: Boolean(setup.source),
      parts: setup.parts.map(({ nodeId, name, color, slot, boundsMm }) => ({ nodeId, name, color, slot, boundsMm })),
      issues, slicing: state.slicing || null, device: this.printer.info(),
      job: job ? { id: job.id, vase: job.vase, stale, revision: job.revision, sha256: job.sha256, size: job.size, createdAt: job.createdAt, stats: job.stats } : null,
      receipt: job && state.receipt?.jobId === job.id ? state.receipt : null,
      canDispatch: Boolean(job) && !stale && !issues.length
    };
  }
  jobIssues(job, setup) {
    const issues = [], { stats } = job, [bedX, bedY] = this.config.printer.bedMm, { min, max } = stats.boundsMm;
    if (stats.printerModel !== this.config.printer.id) issues.push({ code: 'printer_mismatch', message: `作业机型 ${stats.printerModel || '未知'} 与目标机型 ${this.config.printer.id} 不一致` });
    if (min[0] < 0 || min[1] < 0 || max[0] > bedX || max[1] > bedY || max[2] > this.config.printer.heightMm)
      issues.push({ code: 'job_out_of_bed', message: '切片后的挤出路径（含换料塔）超出设备边界，请调整摆放后重新切片' });
    for (const part of setup.parts) if (part.slot !== null && !(stats.tools.find(used => used.tool === part.slot)?.modelExtrusionMm > 0))
      issues.push({ code: 'slot_not_extruded', message: `槽 ${part.slot + 1} 在作业中没有模型挤出，部件“${part.name}”不会被打印`, target: { nodeId: part.nodeId, slot: part.slot } });
    return issues;
  }
  // The design grammar the assistant reads before generating a print model.
  get grammar() {
    return { call: 'mako__furniture__generate {expected_revision, scope:"whole_project", params:{print_model:{title, parts}}}', unit: 'mm', axes: 'Z up; lowest point is moved to z=0 on the print bed',
      printability: 'flat bottom; avoid overhangs steeper than 45 degrees; every part must touch another part; max 300 mm per axis',
      parts: { count: '1-8', fields: { name: 'unique', color: '#RRGGBB design colour', solids: '1-24 solids, overlapping allowed' },
        rule: 'one part per filament: regions the user must assign to different filament slots are separate parts' },
      solids: {
        revolve: { profile: '[[radius,z],...] 2-64 points listed bottom to top; closed to the axis automatically', center: '[x,y] optional' },
        box: { center: '[x,y,z]', size: '[x,y,z]', rotate_z_deg: 'optional' },
        prism: { outline: '[[x,y],...] 3-64 points', z: '[bottom,top]' },
        fin: { profile: '[[radial,z],...] closed polygon in a vertical plane through the axis', thickness: 'mm', angles_deg: '[...] one plate per angle', center: '[x,y] optional' } },
      example: this.sample() };
  }
  sample() { return JSON.parse(readFileSync(resolve(electronRoot, 'config/fdm-sample.json'), 'utf8')); }
  setup(context, args) { return updateSetup(context, this.config, args); }
  place(context, args) { return place(context, this.config, args); }
  // Builds the model-authored parts inside a candidate project.
  async generate(context, spec, signal) {
    const model = buildModel(spec);
    const imported = await this.workspace.models.import(context, { name: `${model.title}.glb`, mode: 'strict' }, signal, model.glb);
    const nodes = printableParts(context.raw.scene), parts = model.parts.map(part => {
      const node = nodes.find(candidate => candidate.name === part.name);
      if (!node) throw failure('failed', `SDK 导入结果缺少部件“${part.name}”`);
      return { ...node, color: part.color };
    });
    context.apply(setupEdits(context.raw.scene, { ...defaultAssignments(parts, this.config.slots),
      source: { kind: 'cavo-fdm-solids-v1', sourceAssetHash: imported.sourceAssetHash, request: { title: model.title, parts: spec.parts } } }));
    place(context, this.config, {});
    return { generator: 'fdm-solids', title: model.title, partCount: parts.length, sizeMm: model.sizeMm.map(value => Math.round(value * 10) / 10),
      parts: model.parts.map(({ name, color }) => ({ name, color })) };
  }
  async slice(context, signal) {
    const config = this.config, state = context.fdm ||= {}, setup = readSetup(context.raw.scene, config), issues = setupIssues(setup, config);
    if (issues.length) throw failure('invalid_arguments', `预检未通过：${issues[0].message}`, { issues });
    const frozen = { revision: context.raw.revision, ...digests(setup, config) }, id = randomUUID(), directory = join(this.workspace.storageRoot, 'fdm', 'jobs', id);
    const progress = (percent, message) => { state.slicing = { percent, message }; this.workspace.publish(); };
    await mkdir(directory, { recursive: true });
    try {
      progress(0, '读取工程网格');
      const parts = [];
      for (const part of setup.parts) {
        const mesh = decodeMesh(await this.workspace.asset({ hash: part.assetHash })); signal?.throwIfAborted();
        const positions = new Float32Array(mesh.positions.length);
        for (let i = 0; i < positions.length; i += 3) positions.set(transform(part.world, mesh.positions.subarray(i, i + 3)).slice(0, 3), i);
        parts.push({ positions, indices: mesh.indices, extruder: part.slot + 1 });
      }
      const input = join(directory, 'model.3mf'), output = join(directory, 'job.gcode');
      const profile = material => config.materials.find(item => item.id === material)?.profile;
      await writeFile(input, build3mf(parts), { mode: 0o600 });
      await this.slicer.slice({ input, output, vase: setup.vase, signal, onProgress: step => progress(step.percent, step.message),
        materials: setup.slots.map((slot, index) => profile(slot.material) || profile(config.slots[index].material)), colors: setup.slots.map(slot => slot.color) });
      const bytes = await readFile(output), { stats, preview } = parseGcode(bytes.toString('utf8'));
      context.assertRevision(frozen.revision);
      if (state.job) await rm(dirname(state.job.path), { recursive: true, force: true });
      state.job = { id, vase: Boolean(setup.vase), ...frozen, path: output, sha256: sha256(bytes), size: bytes.length, stats, preview, createdAt: new Date().toISOString() };
      state.receipt = null;
      return { jobId: id, sha256: state.job.sha256, size: bytes.length };
    } catch (error) { await rm(directory, { recursive: true, force: true }); throw error; }
    finally { state.slicing = null; }
  }
  preview(context, jobId) {
    const job = context.fdm?.job;
    if (!job || job.id !== jobId) throw failure('conflict', '打印作业已变化，请重新切片');
    return job.preview;
  }
  currentJob(context, jobId) {
    const snapshot = this.snapshot(context), job = context.fdm?.job;
    if (!job || job.id !== jobId) throw failure('conflict', '打印作业已变化，请重新切片');
    if (snapshot.job.stale) throw failure('conflict', '摆放或耗材已变化，旧作业不能下发，请重新切片');
    if (snapshot.issues.length) throw failure('invalid_arguments', `预检未通过：${snapshot.issues[0].message}`, { issues: snapshot.issues });
    return job;
  }
  async dispatch(context, args) {
    const job = this.currentJob(context, args.jobId);
    if (args.deviceId !== this.printer.id) throw failure('invalid_arguments', '请选择可用的打印设备');
    const bytes = await readFile(job.path), digest = sha256(bytes);
    if (digest !== job.sha256 || bytes.length !== job.size) throw failure('conflict', '作业文件与切片结果不一致，请重新切片');
    const response = await fetch(`${await this.printer.listen()}/jobs/${job.id}`, { method: 'PUT', headers: { 'content-type': 'text/x.gcode', 'x-job-sha256': digest }, body: bytes });
    const receipt = await response.json();
    if (!response.ok) throw failure('failed', `打印机拒收作业：${receipt.error}`);
    if (receipt.jobId !== job.id || receipt.sha256 !== job.sha256 || receipt.receivedBytes !== job.size) throw failure('failed', '打印机回执与下发的作业不一致');
    context.fdm.receipt = receipt; return receipt;
  }
  async start(context, args) {
    const job = this.currentJob(context, args.jobId), receipt = context.fdm.receipt;
    if (args.confirmed !== true || !receipt || receipt.jobId !== job.id || receipt.receiptId !== args.receiptId) throw failure('conflict', '请先下发作业并确认回执');
    const response = await fetch(`${await this.printer.listen()}/jobs/${job.id}/start`, { method: 'POST', headers: { 'x-receipt-id': receipt.receiptId } });
    const result = await response.json();
    if (!response.ok) throw failure('failed', `打印机未启动：${result.error}`);
    context.fdm.receipt = result; void this.follow(context, job.id);
    return result;
  }
  // Mirrors the printer's own job state into the workspace until it ends.
  async follow(context, jobId) {
    const receiptId = context.fdm?.receipt?.receiptId;
    const active = () => this.printer.origin && context.fdm?.receipt?.jobId === jobId &&
      context.fdm.receipt.receiptId === receiptId && context.fdm.receipt.state === 'printing';
    let failures = 0;
    while (active()) {
      await delay(500);
      if (!active()) return;
      try {
        const response = await fetch(`${this.printer.origin}/jobs/${jobId}`, { signal: AbortSignal.timeout(3000) });
        if (!response.ok) return;
        const receipt = await response.json();
        if (!active()) return;
        context.fdm.receipt = receipt;
        this.workspace.publish();
        failures = 0;
      } catch {
        if (++failures >= 4) return;
      }
    }
  }

  async shutdown() { await this.printer.close(); }
}
