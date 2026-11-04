import http from 'node:http';
import { afterEach, describe, expect, it } from 'vitest';
import { CloudError, HttpCloudFiles } from './CloudFiles';

function startServer(handler: http.RequestListener): Promise<{ base: string; close: () => Promise<void> }> {
  const server = http.createServer(handler);
  return new Promise((resolve) => {
    server.listen(0, '127.0.0.1', () => {
      const address = server.address();
      const port = typeof address === 'object' && address ? address.port : 0;
      resolve({
        base: `http://127.0.0.1:${port}`,
        close: () => new Promise<void>((done) => server.close(() => done())),
      });
    });
  });
}

const servers: Array<() => Promise<void>> = [];
afterEach(async () => {
  for (const close of servers.splice(0)) await close();
});

describe('HttpCloudFiles', () => {
  it('presigns upload, PUTs the bytes, then presigns download', async () => {
    const seen: string[] = [];
    const ownerHeader: string[] = [];
    const server = await startServer((req, res) => {
      if (req.url?.startsWith('/v1/')) ownerHeader.push(req.headers['x-iot-owner-id'] as string);
      seen.push(`${req.method} ${req.url}`);
      if (req.url === '/v1/files/uploads') {
        res.writeHead(200, { 'content-type': 'application/json' });
        res.end(JSON.stringify({ object_key: 'k', method: 'PUT', url: `${req.headers.host ? 'http://' + req.headers.host : ''}/put`, headers: { 'content-type': 'text/plain' } }));
      } else if (req.url === '/put' && req.method === 'PUT') {
        res.writeHead(200);
        res.end();
      } else if (req.url === '/v1/files/downloads') {
        res.writeHead(200, { 'content-type': 'application/json' });
        res.end(JSON.stringify({ url: '/get' }));
      } else {
        res.writeHead(404);
        res.end();
      }
    });
    servers.push(server.close);

    const cloud = new HttpCloudFiles({ cloudUrl: () => server.base, ownerId: () => 'demo-owner' });
    const result = await cloud.upload(new Uint8Array([1, 2, 3]), 'text/plain');
    expect(result.objectKey).toBe('k');
    expect(seen).toContain('POST /v1/files/uploads');
    expect(seen).toContain('PUT /put');
    expect(seen).toContain('POST /v1/files/downloads');
    expect(ownerHeader.every((value) => value === 'demo-owner')).toBe(true);
  });

  it('maps a non-2xx cloud response to a CloudError', async () => {
    const server = await startServer((_req, res) => {
      res.writeHead(403, { 'content-type': 'application/json' });
      res.end(JSON.stringify({ error: { code: 'forbidden', message: 'denied' } }));
    });
    servers.push(server.close);
    const cloud = new HttpCloudFiles({ cloudUrl: () => server.base, ownerId: () => 'demo-owner' });
    await expect(cloud.upload(new Uint8Array([1]), 'text/plain')).rejects.toMatchObject({ code: 'forbidden' });
    await expect(cloud.upload(new Uint8Array([1]), 'text/plain')).rejects.toBeInstanceOf(CloudError);
  });
});
