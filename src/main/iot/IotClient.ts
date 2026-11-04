// IotClient 是主进程的传输适配器接口；业务代码只依赖它，不直接接触 napi 插件。

export interface IotConnectOptions {
  brokerUrl: string;
  appId: string;
  password: string;
  deviceId: string;
}

export type IotConnectionState = 'connecting' | 'connected' | 'disconnected';

export type IotEvent =
  | { type: 'connection'; state: IotConnectionState; error?: string }
  | { type: 'response'; requestId: number; ok: boolean; result: unknown }
  | { type: 'failed'; requestId: number; reason: string }
  | { type: 'event'; method: string; params: unknown };

export interface IotClient {
  connect(options: IotConnectOptions): Promise<void>;
  disconnect(): Promise<void>;
  send(method: string, params: unknown): Promise<{ requestId: number }>;
  onEvent(listener: (event: IotEvent) => void): () => void;
}

// 作业文件链路的云侧接缝：预签名上传 → PUT → 预签名下载。测试用 Fake 实现。
export interface CloudFiles {
  upload(bytes: Uint8Array, contentType: string): Promise<{ url: string; objectKey: string }>;
}
