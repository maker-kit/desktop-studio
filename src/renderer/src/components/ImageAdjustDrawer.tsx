import { useEffect, useState } from 'react';
import type { SceneObject } from '../../../core/types';
import type { ImageAdjustOps } from '../../../core/imageOps';
import { t } from '../../../shell/i18n';
import { Button, Drawer, Slider, Switch } from './ui';

type SliderKey = 'sharpness' | 'saturation' | 'brightness' | 'contrast' | 'temperature' | 'tint' | 'opacity';

const SLIDERS: Array<{ key: SliderKey; min: number; max: number; fallback: number }> = [
  { key: 'sharpness', min: -100, max: 100, fallback: 0 },
  { key: 'saturation', min: -100, max: 100, fallback: 0 },
  { key: 'brightness', min: -100, max: 100, fallback: 0 },
  { key: 'contrast', min: -100, max: 100, fallback: 0 },
  { key: 'temperature', min: -100, max: 100, fallback: 0 },
  { key: 'tint', min: -100, max: 100, fallback: 0 },
  { key: 'opacity', min: 0, max: 100, fallback: 100 },
];

interface ImageAdjustDrawerProps {
  /** 当前选中的位图对象；无则提示先选中位图。 */
  object: SceneObject | null;
  onPreview: (id: string, ops: ImageAdjustOps) => void;
  onCancelPreview: (id: string) => void;
  onCommit: (id: string, ops: ImageAdjustOps) => void;
  onClose: () => void;
}

// 图像调节工作面（R9b/c）：绑定选中的位图对象；拖动实时预览，松手才提交一次（一次拖动 = 一步撤销）。
export function ImageAdjustDrawer({ object, onPreview, onCancelPreview, onCommit, onClose }: ImageAdjustDrawerProps) {
  const committed = object?.imageAdjust ?? {};
  const signature = `${object?.id}|${JSON.stringify(committed)}`;
  const [draft, setDraft] = useState<ImageAdjustOps>(committed);
  const [dragging, setDragging] = useState(false);
  useEffect(() => {
    setDraft(committed);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [signature]);

  if (!object) {
    return (
      <Drawer title={t('image.title')} closeLabel={t('dialog.cancel')} onClose={onClose} data-testid="image-drawer">
        <p className="dialog-empty" data-testid="image-needs-bitmap">{t('image.needsBitmap')}</p>
      </Drawer>
    );
  }

  const commit = (next: ImageAdjustOps) => {
    setDragging(false);
    if (JSON.stringify(next) !== JSON.stringify(committed)) onCommit(object.id, next);
  };
  const finishDrag = () => {
    if (dragging) commit(draft);
  };

  return (
    <Drawer
      title={t('image.title')}
      closeLabel={t('dialog.cancel')}
      onClose={() => {
        if (dragging) onCancelPreview(object.id);
        onClose();
      }}
      data-testid="image-drawer"
    >
      <Switch
        data-testid="image-invert"
        checked={Boolean(draft.invert)}
        label={t('image.invert')}
        onChange={(checked) => commit({ ...draft, invert: checked })}
      />
      <Switch
        data-testid="image-grayscale"
        checked={Boolean(draft.grayscale)}
        label={t('image.grayscale')}
        onChange={(checked) => commit({ ...draft, grayscale: checked })}
      />
      {SLIDERS.map((slider) => {
        const value = draft[slider.key] ?? slider.fallback;
        return (
          <label className="field" key={slider.key}>
            <span className="image-slider-label">
              {t(`image.${slider.key}`)}
              <strong data-testid={`image-${slider.key}-value`}>{value}</strong>
            </span>
            <Slider
              min={slider.min}
              max={slider.max}
              step={1}
              value={value}
              data-testid={`image-${slider.key}`}
              onValueChange={(next) => {
                const ops = { ...draft, [slider.key]: next };
                setDraft(ops);
                setDragging(true);
                onPreview(object.id, ops);
              }}
              onPointerUp={finishDrag}
              onKeyUp={finishDrag}
              onBlur={finishDrag}
            />
          </label>
        );
      })}
      <Button variant="secondary" block data-testid="image-reset" disabled={Object.keys(committed).length === 0} onClick={() => commit({})}>
        {t('image.reset')}
      </Button>
      <p className="image-note">{t('image.note')}</p>
    </Drawer>
  );
}
