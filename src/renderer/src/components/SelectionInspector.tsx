import type { LaserAttr, LaserMode, SceneObject, SceneState } from '../../../core/types';
import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import { CommitNumberInput, CommitTextInput } from './CommitInput';
import { LaserPanel } from './LaserPanel';
import { Button, Select } from './ui';

type TransformField = 'x' | 'y' | 'scaleX' | 'scaleY' | 'rotation';

export interface SelectionInspectorProps {
  scene: SceneState;
  objects: SceneObject[];
  objectLaser: LaserAttr;
  materialId: string;
  onApplyLaser: (attr: LaserAttr) => void;
  onMaterial: (id: string) => void;
  onAction: (action: string) => void;
  onName: (id: string, name: string) => void;
  onLayerId: (id: string, layerId: string) => void;
  onTransform: (id: string, field: TransformField, value: number) => void;
}

function modeLabel(mode: LaserMode): string {
  if (mode === 'cut') return t('laser.tabCut');
  if (mode === 'engrave-line') return t('laser.tabLine');
  if (mode === 'raster') return t('laser.tabRaster');
  if (mode === 'depth') return t('laser.depth25');
  return t('laser.tabFill');
}

export function SelectionInspector(props: SelectionInspectorProps) {
  const { scene, objects } = props;
  const first = objects[0];
  const single = objects.length === 1;
  const shapeLabel = single
    ? first.name
    : t(objects.length === 1 ? 'selection.shapesOne' : 'selection.shapesMany', { count: objects.length });

  return (
    <>
      <div className="selection-card">
        <div className="selection-swatch" />
        <div>
          <div className="eyebrow">{t('selection.title')}</div>
          <div className="selection-name">{shapeLabel}</div>
        </div>
      </div>
      {single ? (
        <>
          <div className="section">
            <div className="section-title">
              <span>{t('selection.object')}</span>
              <span className="section-meta">{first.layerId}</span>
            </div>
            <label className="field">
              <span>{t('selection.name')}</span>
              <CommitTextInput value={first.name} dataField="name" onCommit={(value) => props.onName(first.id, value)} />
            </label>
            {first.text ? (
              <div className="kv">
                <span>{t('text.meta')}</span>
                <strong>{first.text.content.replace(/\n/g, ' / ')} · {first.text.size}mm</strong>
              </div>
            ) : null}
            <div className="field-grid two">
              <label className="field">
                <span>X</span>
                <CommitNumberInput value={first.transform.x} dataTransform="x" onCommit={(value) => props.onTransform(first.id, 'x', value)} />
              </label>
              <label className="field">
                <span>Y</span>
                <CommitNumberInput value={first.transform.y} dataTransform="y" onCommit={(value) => props.onTransform(first.id, 'y', value)} />
              </label>
            </div>
            <div className="field-grid two">
              <label className="field">
                <span>{t('selection.scaleX')}</span>
                <CommitNumberInput value={first.transform.scaleX} step={0.1} dataTransform="scaleX" onCommit={(value) => props.onTransform(first.id, 'scaleX', value)} />
              </label>
              <label className="field">
                <span>{t('selection.scaleY')}</span>
                <CommitNumberInput value={first.transform.scaleY} step={0.1} dataTransform="scaleY" onCommit={(value) => props.onTransform(first.id, 'scaleY', value)} />
              </label>
            </div>
            <div className="field-grid two">
              <label className="field">
                <span>{t('selection.rotation')}</span>
                <CommitNumberInput value={first.transform.rotation} dataTransform="rotation" onCommit={(value) => props.onTransform(first.id, 'rotation', value)} />
              </label>
              <label className="field">
                <span>{t('layers.layer')}</span>
                <Select data-field="layerId" value={first.layerId} onChange={(event) => props.onLayerId(first.id, event.target.value)}>
                  {scene.layers.map((layer) => (
                    <option key={layer.id} value={layer.id}>{layer.name}</option>
                  ))}
                </Select>
              </label>
            </div>
          </div>
          <div className="section">
            <div className="section-title">
              <span>{t('selection.laser')}</span>
              <span className="section-meta">{t('selection.meta', { mode: modeLabel(props.objectLaser.mode) })}</span>
            </div>
            <LaserPanel
              scope="object"
              attr={props.objectLaser}
              materialId={props.materialId}
              onApply={props.onApplyLaser}
              onMaterial={props.onMaterial}
            />
            {first.text ? (
              <Button variant="secondary" block className="section-action" data-testid="action-edit-text" onClick={() => props.onAction('edit-text')}>
                {t('text.edit')}
              </Button>
            ) : null}
            <Button variant="secondary" block className="section-action" data-testid="action-node-edit" onClick={() => props.onAction('toggle-node-edit')}>
              {t('nodes.enter')}
            </Button>
          </div>
        </>
      ) : null}
      <div className="section">
        <div className="section-title">
          <span>{t('selection.edit')}</span>
          <span className="section-meta">{t('selection.commands')}</span>
        </div>
        <div className="action-grid">
          <Button variant="secondary" size="sm" data-testid="action-union" disabled={objects.length < 2} onClick={() => props.onAction('boolean-union')}>{t('selection.union')}</Button>
          <Button variant="secondary" size="sm" disabled={objects.length < 2} onClick={() => props.onAction('boolean-intersect')}>{t('selection.intersect')}</Button>
          <Button variant="secondary" size="sm" disabled={objects.length < 2} onClick={() => props.onAction('boolean-difference')}>{t('selection.subtract')}</Button>
          <Button variant="secondary" size="sm" onClick={() => props.onAction('offset-out')}>{t('selection.offsetOut')}</Button>
          <Button variant="secondary" size="sm" onClick={() => props.onAction('offset-in')}>{t('selection.offsetIn')}</Button>
          <Button variant="secondary" size="sm" data-testid="action-duplicate" onClick={() => props.onAction('duplicate')}>{t('selection.duplicate')}</Button>
          <Button variant="secondary" size="sm" disabled={objects.length < 1} onClick={() => props.onAction('align-left')}>{t('selection.alignLeft')}</Button>
          <Button variant="secondary" size="sm" onClick={() => props.onAction('align-center-x')}>{t('selection.centerX')}</Button>
          <Button variant="secondary" size="sm" onClick={() => props.onAction('align-top')}>{t('selection.alignTop')}</Button>
          <Button variant="secondary" size="sm" disabled={objects.length < 3} onClick={() => props.onAction('distribute-x')}>{t('selection.distributeX')}</Button>
          <Button variant="secondary" size="sm" data-testid="action-array" disabled={objects.length < 1} onClick={() => props.onAction('array-open')}>{t('selection.array')}</Button>
          <Button variant="secondary" size="sm" data-testid="action-measure" onClick={() => props.onAction('measure-toggle')}>{t('selection.measure')}</Button>
        </div>
      </div>
      <div className="section">
        <div className="section-title">
          <span>{t('selection.actions')}</span>
          <span className="section-meta">{t('selection.destructive')}</span>
        </div>
        <Button variant="ghost" block className="danger-btn" onClick={() => props.onAction('delete')} icon={<Icon name="trash" />}>
          {t('selection.delete')}
        </Button>
      </div>
    </>
  );
}
