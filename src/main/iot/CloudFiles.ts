import type { CloudFiles } from './IotClient';

export class CloudError extends Error {
  constructor(
    message: string,
    readonly code: string,
    readonly status?: number,
  ) {
    super(message);
    this.name = 'CloudError';
  }
}

interface CloudFilesOptions {
  cloudUrl: () => string;
  ownerId: () => string;
  fetchImpl?: typeof fetch;
}

// 云文件客户端：只做 presign upload → PUT → presign download，不解析 payload 语义。
export class HttpCloudFiles implements CloudFiles {
  constructor(private readonly options: CloudFilesOptions) {}

  async upload(bytes: Uint8Array, contentType: string): Promise<{ url: string; objectKey: string }> {
    const upload = await this.json<{ object_key: string; method: string; url: string; headers?: Record<string, string> }>(
      '/v1/files/uploads',
      { content_type: contentType },
    );

    const fetchImpl = this.options.fetchImpl ?? globalThis.fetch;
    const put = await fetchImpl(upload.url, {
      method: upload.method || 'PUT',
      headers: upload.headers ?? {},
      body: Buffer.from(bytes),
    });
    if (!put.ok) {
      throw new CloudError(`object store upload failed (HTTP ${put.status})`, 'upload_failed', put.status);
    }

    const download = await this.json<{ url: string }>('/v1/files/downloads', { object_key: upload.object_key });
    return { url: download.url, objectKey: upload.object_key };
  }

  private async json<T>(pathname: string, body: unknown): Promise<T> {
    const base = this.options.cloudUrl().replace(/\/+$/, '');
    const owner = this.options.ownerId();
    const fetchImpl = this.options.fetchImpl ?? globalThis.fetch;
    const response = await fetchImpl(`${base}${pathname}`, {
      method: 'POST',
      headers: { 'content-type': 'application/json', 'x-iot-owner-id': owner },
      body: JSON.stringify(body),
    });
    const text = await response.text();
    let data: unknown;
    try {
      data = text ? JSON.parse(text) : {};
    } catch {
      data = {};
    }
    if (!response.ok) {
      const err = (data as { error?: { code?: string; message?: string } }).error;
      throw new CloudError(
        err?.message || `cloud request failed (HTTP ${response.status})`,
        err?.code || 'cloud_error',
        response.status,
      );
    }
    return data as T;
  }
}
