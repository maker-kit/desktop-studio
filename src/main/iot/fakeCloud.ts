import type { CloudFiles } from './IotClient';

// E2E 专用：不发网络，直接回一个占位 URL。
export class FakeCloudFiles implements CloudFiles {
  async upload(): Promise<{ url: string; objectKey: string }> {
    await new Promise((resolve) => setTimeout(resolve, 10));
    return { url: 'file:///tmp/fake-job.nc', objectKey: 'fake-object-key' };
  }
}
