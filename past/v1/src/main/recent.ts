import fs from 'node:fs/promises';
import path from 'node:path';

// 最近打开的工程（R12）：存 userData/recent.json。只存路径与时间，不存工程内容。

export interface RecentEntry {
  path: string;
  name: string;
  openedAt: string;
}

export interface RecentView extends RecentEntry {
  exists: boolean;
}

export const RECENT_LIMIT = 10;

async function readEntries(file: string): Promise<RecentEntry[]> {
  try {
    const parsed = JSON.parse(await fs.readFile(file, 'utf8')) as { entries?: unknown };
    if (!Array.isArray(parsed.entries)) return [];
    return parsed.entries.filter(
      (entry): entry is RecentEntry =>
        Boolean(entry) && typeof (entry as RecentEntry).path === 'string' && typeof (entry as RecentEntry).openedAt === 'string',
    );
  } catch {
    return [];
  }
}

async function writeEntries(file: string, entries: RecentEntry[]): Promise<void> {
  await fs.mkdir(path.dirname(file), { recursive: true });
  const temp = `${file}.tmp`;
  await fs.writeFile(temp, `${JSON.stringify({ version: 1, entries }, null, 2)}\n`, 'utf8');
  await fs.rename(temp, file);
}

export async function addRecent(file: string, filePath: string, now = new Date()): Promise<RecentEntry[]> {
  const entries = (await readEntries(file)).filter((entry) => entry.path !== filePath);
  entries.unshift({ path: filePath, name: path.basename(filePath), openedAt: now.toISOString() });
  const trimmed = entries.slice(0, RECENT_LIMIT);
  await writeEntries(file, trimmed);
  return trimmed;
}

export async function removeRecent(file: string, filePath: string): Promise<RecentEntry[]> {
  const entries = (await readEntries(file)).filter((entry) => entry.path !== filePath);
  await writeEntries(file, entries);
  return entries;
}

export async function listRecent(file: string): Promise<RecentView[]> {
  const entries = await readEntries(file);
  return Promise.all(
    entries.map(async (entry) => {
      let exists = true;
      try {
        await fs.access(entry.path);
      } catch {
        exists = false;
      }
      return { ...entry, exists };
    }),
  );
}
