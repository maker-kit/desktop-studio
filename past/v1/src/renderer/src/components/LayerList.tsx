import type { SceneState } from '../../../core/types';
import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { IconButton } from './ui';

interface LayerListProps {
  scene: SceneState;
  onToggle: (id: string) => void;
}

export function LayerList({ scene, onToggle }: LayerListProps) {
  return (
    <>
      {scene.layers.map((layer) => {
        const count = [...scene.objects.values()].filter((object) => object.layerId === layer.id).length;
        return (
          <div className="layer-row" key={layer.id}>
            <IconButton
              size="sm"
              className={`layer-eye${layer.visible ? ' on' : ''}`}
              label={t('layers.toggleVisibility')}
              onClick={() => onToggle(layer.id)}
              icon={<Icon name={layer.visible ? 'eye' : 'eyeoff'} />}
            />
            <span className="layer-dot" />
            <span className="layer-name">{layer.name}</span>
            <span className="layer-count">{count}</span>
          </div>
        );
      })}
    </>
  );
}
