import { readFile } from 'node:fs/promises';
import { join } from 'node:path';
import { workspaceRoot } from '../../services/native-runtime.mjs';
import { cloudFixture } from './cloud.mjs';
import { CameraTransport } from './camera.mjs';

// Used only by the internal --cavo-smoke launch, never a normal application run.
export async function smokeConnections() {
  const cloud = cloudFixture(), bytes = await readFile(join(workspaceRoot, 'iot-kit/sdk/device-sdk/c/fixtures/camera/bed-main-v1.jpg'));
  class AutomaticCamera extends CameraTransport {
    sendCamera(method, params) {
      const id = super.sendCamera(method, params);
      if (method === 'device.camera.capture') setTimeout(() => { this.camera('uploading'); this.camera('ready'); }, 10);
      return id;
    }
  }
  return { fetchImpl: cloud.fetchImpl, deviceTransport: new AutomaticCamera(cloud, bytes) };
}
