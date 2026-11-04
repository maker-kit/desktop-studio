import type { IotClient, IotConnectOptions, IotEvent } from './IotClient';

// E2E 专用：不发网络、不回真实设备，按 method 末尾动作回一条成功响应。
export class FakeIotClient implements IotClient {
  private readonly listeners = new Set<(event: IotEvent) => void>();
  private nextId = 1;
  private connected = false;

  async connect(_options: IotConnectOptions): Promise<void> {
    this.connected = true;
    this.emit({ type: 'connection', state: 'connected' });
  }

  async disconnect(): Promise<void> {
    this.connected = false;
    this.emit({ type: 'connection', state: 'disconnected' });
  }

  async send(method: string, params: unknown): Promise<{ requestId: number }> {
    if (!this.connected) throw new Error('fake iot client is not connected');
    const requestId = this.nextId++;
    const action = method.split('.').at(-1) ?? method;
    // 下一个宏任务再回，保证调用方先登记 pending 条目。
    setTimeout(() => this.emit({ type: 'response', requestId, ok: true, result: { accepted: action, params } }), 0);
    return { requestId };
  }

  onEvent(listener: (event: IotEvent) => void): () => void {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  /** E2E 断线注入：模拟传输断开，服务层应进入退避重连。 */
  drop(reason = 'connection reset by peer'): void {
    this.connected = false;
    this.emit({ type: 'connection', state: 'disconnected', error: reason });
  }

  private emit(event: IotEvent): void {
    for (const listener of this.listeners) listener(event);
  }
}
