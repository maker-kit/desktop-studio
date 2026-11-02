import type { LaserAttr, SceneState } from '../../../core/types';
import type { PreflightReport } from '../../../core/preflight';
import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { LayerList } from './LayerList';
import { LaserPanel } from './LaserPanel';
import { ParamOverview } from './ParamOverview';
import { Button, Select } from './ui';

export interface EmptyInspectorProps {
  scene: SceneState;
  layer: SceneState['layers'][number] | null;
  layerLaser: LaserAttr;
  materialId: string;
  onLayerTarget: (id: string) => void;
  onMaterial: (id: string) => void;
  onApplyLaser: (attr: LaserAttr) => void;
  onToggleLayer: (id: string) => void;
  onAction: (action: string) => void;
  preflight: PreflightReport;
  onSelectObjects: (ids: string[]) => void;
}

export function EmptyInspector(props: EmptyInspectorProps) {
  const { scene, layer } = props;
  return (
    <>
      <ParamOverview scene={scene} report={props.preflight} onSelect={props.onSelectObjects} />
      <div className="empty-state">
        <div className="empty-orb"><Icon name="spark" /></div>
        <h3>{t('empty.title')}</h3>
        <p>{t('empty.body')}</p>
        <div className="quick-grid">
          <Button variant="secondary" size="sm" onClick={() => props.onAction('import')} icon={<Icon name="import" />}>
            {t('rail.import')}
          </Button>
          <Button variant="secondary" size="sm" onClick={() => props.onAction('add-rect')} icon={<Icon name="rect" />}>
            {t('names.rectangle')}
          </Button>
          <Button variant="secondary" size="sm" onClick={() => props.onAction('add-circle')} icon={<Icon name="circle" />}>
            {t('tools.circle')}
          </Button>
          <Button variant="secondary" size="sm" onClick={() => props.onAction('sample')} icon={<Icon name="spark" />}>
            {t('empty.demo')}
          </Button>
        </div>
      </div>
      <div className="section">
        <div className="section-title"><span>{t('canvas.title')}</span><span className="section-meta">mm</span></div>
        <div className="kv"><span>{t('canvas.width')}</span><strong>{scene.canvas.width} mm</strong></div>
        <div className="kv"><span>{t('canvas.height')}</span><strong>{scene.canvas.height} mm</strong></div>
        <div className="kv"><span>{t('canvas.mode')}</span><strong>{scene.canvas.mode}</strong></div>
      </div>
      <div className="section">
        <div className="section-title">
          <span>{t('layers.title')}</span>
          <span className="section-meta">{scene.layers.length}</span>
        </div>
        <LayerList scene={scene} onToggle={props.onToggleLayer} />
      </div>
      {layer ? (
        <div className="section">
          <div className="section-title">
            <span>{t('layers.layerLaser')}</span>
            <span className="section-meta">{layer.name}</span>
          </div>
          <label className="field">
            <span>{t('layers.layer')}</span>
            <Select data-layer-target value={layer.id} onChange={(event) => props.onLayerTarget(event.target.value)}>
              {scene.layers.map((item) => (
                <option key={item.id} value={item.id}>{item.name}</option>
              ))}
            </Select>
          </label>
          <LaserPanel
            scope="layer"
            attr={props.layerLaser}
            materialId={props.materialId}
            onApply={props.onApplyLaser}
            onMaterial={props.onMaterial}
          />
        </div>
      ) : null}
    </>
  );
}
