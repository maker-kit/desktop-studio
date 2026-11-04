import fs from 'node:fs/promises';
import path from 'node:path';

export interface IotSettings {
  brokerUrl: string;
  appId: string;
  deviceId: string;
  cloudUrl: string;
  ownerId: string;
}

export interface IotSettingsPatch {
  brokerUrl?: string;
  appId?: string;
  deviceId?: string;
  cloudUrl?: string;
  ownerId?: string;
  /** 只写：留空/缺省表示保留原密码。 */
  password?: string;
}

export interface IotSettingsPublic extends IotSettings {
  hasPassword: boolean;
}

export interface IotSecrets {
  encrypt(plain: string): string;
  decrypt(cipher: string): string;
}

interface Stored {
  settings?: Partial<IotSettings>;
  password?: string;
}

function defaults(): IotSettings {
  return {
    brokerUrl: process.env.CAVO_IOT_BROKER_URL ?? 'mqtt://127.0.0.1:1883',
    appId: process.env.CAVO_IOT_APP_ID ?? 'B',
    deviceId: process.env.CAVO_IOT_DEVICE_ID ?? 'A',
    cloudUrl: process.env.CAVO_IOT_CLOUD_URL ?? 'http://127.0.0.1:8080',
    ownerId: process.env.CAVO_IOT_OWNER_ID ?? 'demo-owner',
  };
}

// 设置存储：userData/iot.json；密码经 safeStorage（或注入的 secrets）加密，只写不读回 renderer。
export class IotSettingsStore {
  private settings: IotSettings = defaults();
  private passwordCipher: string | null = null;

  constructor(
    private readonly filePath: string,
    private readonly secrets: IotSecrets,
  ) {}

  async load(): Promise<void> {
    try {
      const raw = await fs.readFile(this.filePath, 'utf8');
      const parsed = JSON.parse(raw) as Stored;
      this.settings = { ...defaults(), ...(parsed.settings ?? {}) };
      this.passwordCipher = typeof parsed.password === 'string' ? parsed.password : null;
    } catch {
      this.settings = defaults();
      this.passwordCipher = null;
    }
  }

  current(): IotSettings {
    return { ...this.settings };
  }

  hasPassword(): boolean {
    return this.passwordCipher != null || Boolean(process.env.CAVO_IOT_APP_PASSWORD);
  }

  /** 明文密码只留在主进程；无存储/无环境密码时返回 null。 */
  password(): string | null {
    if (this.passwordCipher) {
      try {
        return this.secrets.decrypt(this.passwordCipher);
      } catch {
        return null;
      }
    }
    return process.env.CAVO_IOT_APP_PASSWORD ?? null;
  }

  publicInfo(): IotSettingsPublic {
    return { ...this.settings, hasPassword: this.hasPassword() };
  }

  async update(patch: IotSettingsPatch): Promise<IotSettings> {
    const next: IotSettings = {
      brokerUrl: patch.brokerUrl ?? this.settings.brokerUrl,
      appId: patch.appId ?? this.settings.appId,
      deviceId: patch.deviceId ?? this.settings.deviceId,
      cloudUrl: patch.cloudUrl ?? this.settings.cloudUrl,
      ownerId: patch.ownerId ?? this.settings.ownerId,
    };
    if (patch.password !== undefined && patch.password !== '') {
      this.passwordCipher = this.secrets.encrypt(patch.password);
    }
    this.settings = next;
    await this.persist();
    return next;
  }

  private async persist(): Promise<void> {
    const stored: Stored = { settings: this.settings };
    if (this.passwordCipher) stored.password = this.passwordCipher;
    await fs.mkdir(path.dirname(this.filePath), { recursive: true });
    await fs.writeFile(this.filePath, JSON.stringify(stored), 'utf8');
  }
}
