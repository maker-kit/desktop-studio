import { useState } from 'react';
import { t } from '../../../shell/i18n';
import { Button, Dialog, TextInput } from './ui';

interface IotSettingsDialogProps {
  settings: CavoIotSettings | null;
  onClose: () => void;
  onSave: (patch: Record<string, unknown>) => Promise<void>;
}

export function IotSettingsDialog({ settings, onClose, onSave }: IotSettingsDialogProps) {
  const [brokerUrl, setBrokerUrl] = useState(settings?.brokerUrl ?? '');
  const [appId, setAppId] = useState(settings?.appId ?? '');
  const [deviceId, setDeviceId] = useState(settings?.deviceId ?? '');
  const [cloudUrl, setCloudUrl] = useState(settings?.cloudUrl ?? '');
  const [ownerId, setOwnerId] = useState(settings?.ownerId ?? '');
  const [password, setPassword] = useState('');
  const [saving, setSaving] = useState(false);

  const save = async () => {
    setSaving(true);
    try {
      await onSave({
        brokerUrl,
        appId,
        deviceId,
        cloudUrl,
        ownerId,
        password: password || undefined,
      });
      onClose();
    } finally {
      setSaving(false);
    }
  };

  const field = (label: string, value: string, set: (v: string) => void, placeholder = '') => (
    <label className="iot-settings__field">
      <span>{label}</span>
      <TextInput size="md" value={value} placeholder={placeholder} onChange={(event) => set(event.currentTarget.value)} />
    </label>
  );

  return (
    <Dialog labelledBy="iot-settings-title">
      <h3 id="iot-settings-title" data-testid="iot-settings-title">
        {t('iot.settingsTitle')}
      </h3>
      {field(t('iot.brokerUrl'), brokerUrl, setBrokerUrl)}
      {field(t('iot.appId'), appId, setAppId)}
      {field(t('iot.deviceId'), deviceId, setDeviceId)}
      {field(t('iot.cloudUrl'), cloudUrl, setCloudUrl)}
      {field(t('iot.ownerId'), ownerId, setOwnerId)}
      <label className="iot-settings__field">
        <span>{t('iot.password')}</span>
        <TextInput
          size="md"
          type="password"
          value={password}
          placeholder={settings?.hasPassword ? t('iot.passwordHint') : ''}
          onChange={(event) => setPassword(event.currentTarget.value)}
        />
      </label>
      <div className="iot-settings__actions">
        <Button variant="secondary" onClick={onClose}>
          {t('iot.cancel')}
        </Button>
        <Button variant="primary" disabled={saving} data-testid="iot-settings-save" onClick={() => void save()}>
          {t('iot.save')}
        </Button>
      </div>
    </Dialog>
  );
}
