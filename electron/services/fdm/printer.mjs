import { createHash, randomUUID } from 'node:crypto';
import { mkdir, writeFile } from 'node:fs/promises';
import { createServer } from 'node:http';
import { join } from 'node:path';
import { parseGcode } from './gcode.mjs';

// A simulated FDM printer, not a real machine: it accepts a job over loopback
// HTTP, checks the bytes it actually received and answers with a receipt.
// Receiving a job and starting a print are separate requests. A started job
// advances through its own layer count over printSeconds; that progress is a
// clock-driven simulation, not a measurement of any machine.
export class VirtualPrinter {
  constructor({ id, label, model, slots, spool, printSeconds = 20 }) { Object.assign(this, { id, label, model, slots, spool, printMs: printSeconds * 1000 }); this.jobs = new Map(); }
  async listen() {
    if (this.origin) return this.origin;
    this.server = createServer((request, response) => this.handle(request).then(([status, body]) => {
      response.writeHead(status, { 'content-type': 'application/json' }).end(JSON.stringify(body));
    }, error => response.writeHead(500, { 'content-type': 'application/json' }).end(JSON.stringify({ error: error.message }))));
    await new Promise((done, fail) => { this.server.once('error', fail); this.server.listen(0, '127.0.0.1', done); });
    return this.origin = `http://127.0.0.1:${this.server.address().port}`;
  }
  info() { return { id: this.id, label: this.label, model: this.model, slots: this.slots, virtual: true }; }
  async handle(request) {
    const [, resource, jobId, action] = new URL(request.url, 'http://printer').pathname.split('/');
    if (request.method === 'GET' && resource === 'info') return [200, this.info()];
    if (resource !== 'jobs' || !/^[a-f0-9-]{36}$/.test(jobId || '')) return [404, { error: '未知的打印机接口' }];
    if (request.method === 'PUT' && !action) {
      const chunks = []; let size = 0;
      for await (const chunk of request) { size += chunk.length; if (size > 256 << 20) return [413, { error: '作业超过 256 MiB' }]; chunks.push(chunk); }
      const bytes = Buffer.concat(chunks), sha256 = createHash('sha256').update(bytes).digest('hex');
      if (size !== Number(request.headers['content-length'])) return [400, { error: '收到的字节数与声明不一致' }];
      if (sha256 !== request.headers['x-job-sha256']) return [422, { error: '收到的作业摘要与声明不一致', sha256 }];
      const { stats } = parseGcode(bytes.toString('utf8'));
      if (stats.printerModel !== this.model) return [422, { error: `作业机型为 ${stats.printerModel || '未知'}，本机为 ${this.model}` }];
      if (stats.tools.some(used => used.tool >= this.slots)) return [422, { error: `作业使用了本机没有的工具槽` }];
      await mkdir(this.spool, { recursive: true }); await writeFile(join(this.spool, `${jobId}.gcode`), bytes, { mode: 0o600 });
      const receipt = { receiptId: randomUUID(), jobId, deviceId: this.id, virtual: true, state: 'received', receivedBytes: size, sha256,
        printerModel: stats.printerModel, layers: stats.layers, tools: stats.tools.map(used => used.tool), receivedAt: new Date().toISOString() };
      this.jobs.set(jobId, receipt); return [201, receipt];
    }
    const job = this.jobs.get(jobId);
    if (!job) return [404, { error: '打印机没有收到该作业' }];
    if (job.state === 'printing') {
      const fraction = Math.min(1, (Date.now() - Date.parse(job.startedAt)) / this.printMs);
      job.progress = { percent: Math.floor(fraction * 100), layer: Math.max(1, Math.ceil(fraction * job.layers)), simulated: true };
      if (fraction >= 1) Object.assign(job, { state: 'finished', finishedAt: new Date().toISOString() });
    }
    if (request.method === 'GET' && !action) return [200, job];
    if (request.method === 'POST' && action === 'start') {
      if (request.headers['x-receipt-id'] !== job.receiptId) return [409, { error: '回执与打印机收到的作业不一致' }];
      if (job.state !== 'received') return [409, { error: '该作业已经启动过' }];
      Object.assign(job, { state: 'printing', startedAt: new Date().toISOString(), progress: { percent: 0, layer: 1, simulated: true } }); return [200, job];
    }
    return [405, { error: '不支持的打印机操作' }];
  }
  async close() { if (this.server) await new Promise(done => this.server.close(done)); this.server = this.origin = null; }
}
