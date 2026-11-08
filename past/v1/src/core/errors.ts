export class CavoError extends Error {
  constructor(
    public readonly key: string,
    public readonly vars?: Record<string, unknown>,
    message?: string,
  ) {
    super(message ?? key);
    this.name = 'CavoError';
  }
}
