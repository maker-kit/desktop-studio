import { t } from '../../../shell/i18n';
import type { ImageAdjustApi } from '../hooks/useImageAdjust';
import { Button, Dialog, Select, Slider, Switch } from './ui';

interface ImageAdjustPanelProps {
  api: ImageAdjustApi;
  onClose: () => void;
}

export function ImageAdjustPanel({ api, onClose }: ImageAdjustPanelProps) {
  const selected = api.selectedId ?? api.assets[0]?.id ?? '';
  const hasAssets = api.assets.length > 0;

  return (
    <div id="image-adjust-panel">
      <Dialog
        labelledBy="image-adjust-title"
        onKeyDown={(event) => {
          if (event.key === 'Escape') {
            event.preventDefault();
            onClose();
          }
        }}
      >
        <div className="dialog-form">
          <h3 id="image-adjust-title">{t('image.title')}</h3>
          {hasAssets ? (
            <>
              <label className="field">
                <span>{t('image.source')}</span>
                <Select value={selected} data-testid="image-asset" onChange={(event) => api.select(event.target.value)}>
                  {api.assets.map((asset) => (
                    <option key={asset.id} value={asset.id}>{asset.name}</option>
                  ))}
                </Select>
              </label>
              <Switch data-testid="image-invert" checked={Boolean(api.ops.invert)} onChange={api.setInvert} label={t('image.invert')} />
              <Switch data-testid="image-grayscale" checked={Boolean(api.ops.grayscale)} onChange={api.setGrayscale} label={t('image.grayscale')} />
              <label className="field">
                <span>{t('image.brightness')}: {api.ops.brightness ?? 0}</span>
                <Slider min={-100} max={100} step={1} value={api.ops.brightness ?? 0} onValueChange={api.setBrightness} data-testid="image-brightness" />
              </label>
              <label className="field">
                <span>{t('image.contrast')}: {api.ops.contrast ?? 0}</span>
                <Slider min={-100} max={100} step={1} value={api.ops.contrast ?? 0} onValueChange={api.setContrast} data-testid="image-contrast" />
              </label>
            </>
          ) : (
            <p className="dialog-empty">{t('image.noAssets')}</p>
          )}
          <div className="ui-dialog__actions">
            <Button variant="ghost" onClick={onClose}>{t('dialog.cancel')}</Button>
            <Button variant="secondary" disabled={!hasAssets || api.busy} onClick={api.reset}>{t('image.reset')}</Button>
            <Button
              variant="primary"
              disabled={!hasAssets || api.busy}
              data-testid="image-apply"
              onClick={() => void api.apply()}
            >
              {api.busy ? t('image.applying') : t('image.apply')}
            </Button>
          </div>
        </div>
      </Dialog>
    </div>
  );
}
