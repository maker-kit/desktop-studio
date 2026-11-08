import fs from 'node:fs';
import { createRequire } from 'node:module';
import path from 'node:path';
import type { IotClient, IotConnectOptions, IotEvent } from './IotClient';

const require = createRequire(import.meta.url);

interface IotBridgeNative {
  new (): {
    subscribe(callback: (err: unknown, eventJson: string) => void): void;
    connect(options: IotConnectOptions): Promise<void>;
    send(method: string, paramsJson: string): Promise<number>;
    disconnect(): Promise<void>;
  };
}

export interface NativeBridge {
  subscribe(callback: (err: unknown, eventJson: string) => void): void;
  connect(options: IotConnectOptions): Promise<void>;
  send(method: string, paramsJson: string): Promise<number>;
  disconnect(): Promise<void>;
}

function findBindingPath(): string {
  const bases = [
    // 开发态：仓库根 native/iot-bridge/
    path.resolve(__dirname, '../../native/iot-bridge'),
    // 打包态：resources/native/iot-bridge/（打包分发仍待审批，路径先留位）
    path.join(process.resourcesPath ?? '', 'native', 'iot-bridge'),
  ];
  for (const base of bases) {
    let files: string[];
    try {
      files = fs.readdirSync(base);
    } catch {
      continue;
    }
    const binding = files.find((name) => /^iot-bridge\..+\.node$/.test(name));
    if (binding) return path.join(base, binding);
  }
  throw new Error('iot-bridge native module not found; run `npm run build:iot` first');
}

// 唯一 require .node 的文件：插件加载与事件 JSON 反序列化都收敛在这里。
export class NativeIotClient implements IotClient {
  private readonly bridge: NativeBridge;
  private readonly listeners = new Set<(event: IotEvent) => void>();
  private commandQueue: Promise<void> = Promise.resolve();

  constructor(bridge?: NativeBridge) {
    if (bridge) {
      this.bridge = bridge;
    } else {
      const bindingPath = findBindingPath();
      const module = require(bindingPath) as { IotBridge?: IotBridgeNative };
      const Ctor = module.IotBridge;
      if (typeof Ctor !== 'function') {
        throw new Error(`iot-bridge module at ${bindingPath} has no IotBridge export`);
      }
      this.bridge = new Ctor();
    }
    // napi ThreadsafeFunction（CalleeHandled）按 Node 约定回调 (err, value)。
    this.bridge.subscribe((err, json) => {
      if (err) return;
      let event: IotEvent;
      try {
        event = JSON.parse(json) as IotEvent;
      } catch {
        return;
      }
      for (const listener of this.listeners) listener(event);
    });
  }

  async connect(options: IotConnectOptions): Promise<void> {
    await this.enqueue(() => this.bridge.connect(options));
  }

  async disconnect(): Promise<void> {
    await this.enqueue(() => this.bridge.disconnect());
  }

  async send(method: string, params: unknown): Promise<{ requestId: number }> {
    const requestId = await this.enqueue(() => this.bridge.send(method, JSON.stringify(params)));
    return { requestId };
  }

  onEvent(listener: (event: IotEvent) => void): () => void {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  private enqueue<T>(command: () => Promise<T>): Promise<T> {
    const next = this.commandQueue.then(command, command);
    this.commandQueue = next.then(() => undefined, () => undefined);
    return next;
  }
}
