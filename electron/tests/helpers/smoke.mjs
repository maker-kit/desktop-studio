import { readFile } from 'node:fs/promises';
import { join } from 'node:path';
import { workspaceRoot } from '../../services/native-runtime.mjs';
import { cloudFixture } from './cloud.mjs';
import { CameraTransport } from './camera.mjs';

// Used only by the internal --cavo-smoke launch, never a normal application run.
export async function smokeConnections() {
  const cloud = cloudFixture(), bytes = await readFile(join(workspaceRoot, 'iot-kit/sdk/device-sdk/c/fixtures/camera/bed-main-v1.jpg'));
  class AutomaticCamera extends CameraTransport {
    send(method, params) {
      const id = super.send(method, params);
      queueMicrotask(() => {
        if (method === 'device.job.download') { this.ack(id, { accepted: 'download', job_id: 'ui-job-1' }); this.job('downloaded', 'ui-job-1'); }
        if (method === 'device.job.load') { this.ack(id, { accepted: 'load' }); this.job('loaded'); }
        if (method === 'device.device.home') { this.ack(id, { accepted: 'home' }); this.position('homed'); }
        if (method === 'device.job.start') { this.ack(id, { accepted: 'start' }); this.job('running', this.jobId, { progress: { mode: 'determinate', percent: 23 } }); }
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
  return { fetchImpl: cloud.fetchImpl, deviceTransport: new AutomaticCamera(cloud, bytes) };
}
