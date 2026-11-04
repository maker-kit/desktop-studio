// 设备结果/错误 → 展示文案，纯函数。

export function messageOf(error: unknown): string {
  if (error instanceof Error) return error.message;
  return String(error);
}

export function summarize(result: unknown): string {
  if (result && typeof result === 'object') {
    const record = result as Record<string, unknown>;
    if ('accepted' in record) return String(record.accepted);
    if ('message' in record) return String(record.message);
    const keys = Object.keys(record);
    if (keys.length > 0) return keys.join('、');
  }
  return result === undefined || result === null ? 'ok' : String(result);
}
