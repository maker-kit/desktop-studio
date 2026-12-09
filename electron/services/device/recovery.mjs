import { closeSync, fsyncSync, openSync, readFileSync, renameSync, unlinkSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { randomUUID } from 'node:crypto';
import { failure } from '../workspace/tasks.mjs';

const id = value => typeof value === 'string' && /^[A-Za-z0-9._:-]{1,128}$/.test(value);
const hash = value => typeof value === 'string' && /^(sha256:)?[a-f0-9]{64}$/.test(value);

// No credentials, URLs or job contents. Persist before a device side effect;
// restart can observe the original job, but never resume its command sequence.
export class JobRecovery {
  constructor(storageRoot) { this.path = join(storageRoot, 'device-job.json'); }
  load() {
    let bytes;
    try { bytes = readFileSync(this.path); } catch (error) { if (error.code === 'ENOENT') return null; throw error; }
    if (bytes.length > 32768) throw failure('failed', '设备作业恢复记录过大，已阻止新作业');
    let value;
    try { value = JSON.parse(bytes); } catch { throw failure('failed', '设备作业恢复记录损坏，已阻止新作业'); }
    const o = value.owner;
    if (value.version !== 1 || !o || !id(o.id) || !id(o.deviceId) || !id(o.runtime) || !hash(o.planHash) || !hash(o.hash)
      || !Number.isSafeInteger(o.size) || o.size <= 0 || !o.frozen || !id(o.frozen.id) || !id(o.frozen.epoch) || !Number.isSafeInteger(o.frozen.revision)
      || !o.project || typeof o.project.root !== 'string' || !o.project.root.startsWith('/') || !id(o.principal?.appId) || !id(o.principal?.userId)
      || !hash(o.principal.accountKey) || (o.jobId && !id(o.jobId)) || typeof o.terminal !== 'boolean' || (o.abandoned !== undefined && typeof o.abandoned !== 'boolean')
      || (o.authorityHash !== undefined && !hash(o.authorityHash))
      || !Array.isArray(value.retired) || value.retired.length > 256 || value.retired.some(r => !id(r)) || (value.observedRuntime && !id(value.observedRuntime)))
      throw failure('failed', '设备作业恢复记录无效，已阻止新作业');
    return value;
  }
  save(owner, runtime, retired) {
    if (!owner) return;
    const fields = ['id', 'frozen', 'artifactId', 'planHash', 'authorityHash', 'hash', 'size', 'deviceId', 'runtime', 'jobId', 'stage', 'step', 'uploaded', 'stepFailed', 'project', 'principal', 'scope', 'startSent', 'cancelSent', 'downloadSent', 'abandoned'];
    const safe = Object.fromEntries(fields.filter(key => owner[key] !== undefined).map(key => [key, owner[key]]));
    const bytes = JSON.stringify({ version: 1, owner: { ...safe, terminal: owner.terminal === true }, observedRuntime: runtime, retired: [...retired] });
    if (bytes === this.previous) return;
    const pending = `${this.path}.${randomUUID()}.tmp`;
    let fd;
    try {
      fd = openSync(pending, 'wx', 0o600);
      writeFileSync(fd, bytes);
      fsyncSync(fd); closeSync(fd); fd = undefined; renameSync(pending, this.path);
      const parent = openSync(dirname(this.path), 'r'); try { fsyncSync(parent); } finally { closeSync(parent); }
      this.previous = bytes;
    } finally { if (fd !== undefined) closeSync(fd); try { unlinkSync(pending); } catch (error) { if (error.code !== 'ENOENT') throw error; } }
  }
}
