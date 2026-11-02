import type { MouseEvent, ReactNode, RefObject } from 'react';
import type { SceneState } from '../../../core/types';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { t } from '../../../shell/i18n';
import type { NodeEditApi } from '../hooks/useNodeEdit';
import { canvasSizeLabel } from '../lib/format';
import { CanvasHud } from './CanvasHud';
import { CanvasStage } from './CanvasStage';
import { NodeBar } from './NodeBar';
import type { ToastMessage } from '../ui-types';
import { Toast } from './ui';

interface StageProps {
  renderer: PixiRenderer;
  hostRef: RefObject<HTMLDivElement | null>;
  scene: SceneState;
  previewActive: boolean;
  node: NodeEditApi;
  toast: ToastMessage | null;
  onReady: () => void;
  onFit: () => void;
  onZoomIn: () => void;
  onZoomOut: () => void;
  onContextMenu?: (event: MouseEvent) => void;
  /** 画布上方的对象上下文栏（R7）；节点模式时由 NodeBar 取代。 */
  contextBar?: ReactNode;
  /** 左侧覆盖式抽屉（应用中心等）。 */
  drawer?: ReactNode;
}

export function Stage(props: StageProps) {
  const sizeLabel = canvasSizeLabel(props.scene.canvas);
  return (
    <main className="stage">
      <div className="stage-bar">
        <div className="crumbs">
          <span className="crumb active">{t('stage.design')}</span>
          <span className="crumb">{t('stage.laserPreview')}</span>
        </div>
        <div className="stage-meta">
          <span id="preview-badge" className={`pill${props.previewActive ? ' active' : ''}`}>
            {props.previewActive ? t('status.laserPreview') : props.scene.canvas.mode}
          </span>
          <span className="muted" id="stage-size">{sizeLabel}</span>
        </div>
      </div>
      <CanvasStage renderer={props.renderer} hostRef={props.hostRef} onReady={props.onReady} onContextMenu={props.onContextMenu} />
      <CanvasHud
        sizeLabel={sizeLabel}
        onZoomIn={props.onZoomIn}
        onZoomOut={props.onZoomOut}
        onFit={props.onFit}
      />
      {props.drawer}
      {props.node.active ? null : props.contextBar}
      <NodeBar node={props.node} />
      <Toast toast={props.toast} />
    </main>
  );
}
