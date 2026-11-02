import type { MouseEvent, ReactNode, RefObject } from 'react';
import type { SceneState } from '../../../core/types';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { t } from '../../../shell/i18n';
import type { NodeEditApi } from '../hooks/useNodeEdit';
import { canvasSizeLabel } from '../lib/format';
import { ZoomControls } from './ZoomControls';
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
  // 画布区不放浮层：上下文栏 / 节点栏 / 缩放都在画布上方这条固定高度的栏里，选中与否画布不跳动。
  const tools = props.node.active ? <NodeBar node={props.node} /> : props.contextBar;
  return (
    <main className="stage">
      <div className="stage-bar">
        <div className="stage-tools" data-testid="stage-tools">
          {tools ?? (
            <div className="crumbs">
              <span className="crumb active">{t('stage.design')}</span>
              <span className="crumb">{t('stage.laserPreview')}</span>
            </div>
          )}
        </div>
        <div className="stage-meta">
          {/* 选中对象时让位给工具栏；预览中始终显示 */}
          {!tools || props.previewActive ? (
            <span id="preview-badge" className={`pill${props.previewActive ? ' active' : ''}`}>
              {props.previewActive ? t('status.laserPreview') : props.scene.canvas.mode}
            </span>
          ) : null}
          <span className="muted" id="stage-size">{sizeLabel}</span>
          <ZoomControls onZoomIn={props.onZoomIn} onZoomOut={props.onZoomOut} onFit={props.onFit} />
        </div>
      </div>
      <CanvasStage renderer={props.renderer} hostRef={props.hostRef} onReady={props.onReady} onContextMenu={props.onContextMenu} />
      {props.drawer}
      <Toast toast={props.toast} />
    </main>
  );
}
