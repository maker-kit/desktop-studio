export interface AgentEvent {
  type: 'status' | 'tool' | 'message' | 'done' | 'error';
  payload: unknown;
}

export interface IAgentHost {
  createSession(): string;
  submit(handle: string, goal: string): void;
  pollEvents(handle: string): AgentEvent[];
  dispose(handle: string): void;
}

export class StubAgentHost implements IAgentHost {
  private sessions = new Map<string, AgentEvent[]>();

  createSession(): string {
    const handle = `agent_${Math.random().toString(36).slice(2, 10)}`;
    this.sessions.set(handle, [{ type: 'status', payload: { state: 'ready', stub: true } }]);
    return handle;
  }

  submit(handle: string, goal: string): void {
    const events = this.sessions.get(handle);
    if (!events) return;
    events.push({ type: 'message', payload: { goal, stub: true } });
    events.push({ type: 'done', payload: { ok: true, stub: true } });
  }

  pollEvents(handle: string): AgentEvent[] {
    const events = this.sessions.get(handle) ?? [];
    this.sessions.set(handle, []);
    return events;
  }

  dispose(handle: string): void {
    this.sessions.delete(handle);
  }
}
