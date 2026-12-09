import { readFile } from 'node:fs/promises';
import { join } from 'node:path';
import { workspaceRoot } from '../../services/native-runtime.mjs';
import { cloudFixture } from './cloud.mjs';
import { CameraTransport } from './camera.mjs';
import { modelFixture } from './model.mjs';
import { createHash } from 'node:crypto';

// Used only by the internal --cavo-smoke launch, never a normal application run.
export async function smokeConnections() {
  const cloud = cloudFixture(), bytes = await readFile(join(workspaceRoot, 'iot-kit/sdk/device-sdk/c/fixtures/camera/bed-main-v1.jpg'));
  const model = modelFixture({ appearance: true }), owner = createHash('sha256').update('local-test-user').digest('hex');
  const key = `owners/${owner}/${'e'.repeat(32)}`, coverKey = `owners/${owner}/${'d'.repeat(32)}`;
  const cover = await readFile(new URL('../../../example/proj/open-tray/thumbnails/cover.png', import.meta.url));
  cloud.objects.set(key, model); cloud.objects.set(coverKey, cover);
  const artifact = (key, bytes, kind, mime_type) => ({ kind, mime_type, url: `cavo-object:${key}`, sha256: createHash('sha256').update(bytes).digest('hex'), size_bytes: bytes.length });
  cloud.publications.set('ui-model', { work_id: 'ui-model', title: '社区模型素材验收', support: 'asset', artifacts: [artifact(key, model, 'model', 'model/gltf-binary'), artifact(coverKey, cover, 'thumbnail', 'image/png')] });
  class AutomaticCamera extends CameraTransport {
    send(method, params) {
      const id = super.send(method, params);
      queueMicrotask(() => {
        if (method === 'device.job.download') {
          const jobId = `ui-job-${this.jobCount = (this.jobCount || 0) + 1}`;
          // Publish the new authoritative identity before acknowledging it;
          // the previous job's terminal snapshot must not describe this job.
          this.job('downloading', jobId);
          this.ack(id, { accepted: 'download', job_id: jobId }); this.job('downloaded', jobId);
        }
        if (method === 'device.job.load') {
          this.ack(id, { accepted: 'load' });
          this.job('loading');
          if (this.jobCount === 3) this.job('failed', this.jobId, { reason: '模拟装载失败' });
          else this.job('loaded');
        }
        if (method === 'device.device.home') { this.ack(id, { accepted: 'home' }); this.position('homed'); }
        if (method === 'device.job.start') {
          this.ack(id, { accepted: 'start' }); this.job('running', this.jobId, { progress: { mode: 'determinate', percent: 23 } });
          const jobId = this.jobId;
          const finish = setTimeout(() => {
            if (!this.closed && this.jobId === jobId && this.phase === 'running') this.job('finished', jobId, { progress: { mode: 'determinate', percent: 100 } });
          }, 800);
          finish.unref?.();
        }
        if (method === 'device.job.cancel') { this.ack(id, { accepted: 'cancel' }); this.job('cancelled'); }
      });
      return id;
    }
    sendCamera(method, params) {
      const id = super.sendCamera(method, params);
      if (method === 'device.camera.capture') setTimeout(() => { this.camera('uploading'); this.camera('ready'); }, 10);
      return id;
    }
  }
  return { fetchImpl: (input, options) => {
    const url = new URL(input);
    // Hidden fixtures never send account credentials to the developer's service.
    if (url.origin === 'http://127.0.0.1:8081') return cloud.fetchImpl('https://cloud.invalid/user', options);
    if (url.origin === 'http://127.0.0.1:8082') return cloud.fetchImpl('https://cloud.invalid/community', options);
    if (url.origin === 'http://127.0.0.1:8080') return cloud.fetchImpl(new URL(url.pathname, 'https://cloud.invalid'), options);
    if (url.hostname === '127.0.0.1' && url.pathname.startsWith('/v1/')) return fetch(input, options);
    return cloud.fetchImpl(input, options);
  }, deviceTransport: new AutomaticCamera(cloud, bytes) };
}
