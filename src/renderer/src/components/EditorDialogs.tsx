import type { SceneState } from '../../../core/types';
import type { MaterialTestParams } from '../../../core/materialTest';
import type { RadialArrayParams, SquareArrayParams } from '../../../core/arrayUtils';
import type { ImageAdjustApi } from '../hooks/useImageAdjust';
import type { PreflightConfirmApi } from '../hooks/usePreflightConfirm';
import type { TextDialogApi } from '../hooks/useTextDialog';
import type { UnsavedPromptApi } from '../hooks/useUnsavedPrompt';
import type { TextDialogValue } from '../ui-types';
import { ArrayDialog, type ArrayKind } from './ArrayDialog';
import { ImageAdjustPanel } from './ImageAdjustPanel';
import { MaterialTestDialog } from './MaterialTestDialog';
import { PreflightConfirm } from './PreflightConfirm';
import { ProcessModeDialog } from './ProcessModeDialog';
import { TextDialog } from './TextDialog';
import { UnsavedDialog } from './UnsavedDialog';

interface EditorDialogsProps {
  scene: SceneState;
  fontPaths: string[];
  textDialog: TextDialogApi;
  onConfirmText: (value: TextDialogValue) => void;
  materialTestOpen: boolean;
  onCloseMaterialTest: () => void;
  onInsertMaterialTest: (params: MaterialTestParams) => void;
  arrayKind: ArrayKind | null;
  onCloseArray: () => void;
  onApplySquare: (params: SquareArrayParams) => void;
  onApplyRadial: (params: RadialArrayParams) => void;
  processOpen: boolean;
  onCloseProcess: () => void;
  onApplyBatch: (params: SquareArrayParams) => void;
  unsaved: UnsavedPromptApi;
  preflightConfirm: PreflightConfirmApi;
  imageOpen: boolean;
  imageAdjust: ImageAdjustApi;
  onCloseImage: () => void;
}

// 编辑器的模态层：只负责“哪个对话框此刻打开”，不含业务逻辑。
export function EditorDialogs(props: EditorDialogsProps) {
  return (
    <>
      {props.textDialog.initial ? (
        <TextDialog
          initial={props.textDialog.initial}
          fontPaths={props.fontPaths}
          onCancel={() => props.textDialog.close(null)}
          onConfirm={props.onConfirmText}
        />
      ) : null}
      {props.materialTestOpen ? (
        <MaterialTestDialog
          onCancel={props.onCloseMaterialTest}
          onApply={(params) => {
            props.onCloseMaterialTest();
            props.onInsertMaterialTest(params);
          }}
        />
      ) : null}
      {props.arrayKind ? (
        <ArrayDialog
          initialKind={props.arrayKind}
          onCancel={props.onCloseArray}
          onApplySquare={props.onApplySquare}
          onApplyRadial={props.onApplyRadial}
        />
      ) : null}
      {props.processOpen ? (
        <ProcessModeDialog onCancel={props.onCloseProcess} onPlanar={props.onCloseProcess} onBatch={props.onApplyBatch} />
      ) : null}
      {props.unsaved.open ? <UnsavedDialog onResolve={props.unsaved.resolve} /> : null}
      {props.preflightConfirm.issues ? (
        <PreflightConfirm scene={props.scene} issues={props.preflightConfirm.issues} onResolve={props.preflightConfirm.resolve} />
      ) : null}
      {props.imageOpen ? <ImageAdjustPanel api={props.imageAdjust} onClose={props.onCloseImage} /> : null}
    </>
  );
}
