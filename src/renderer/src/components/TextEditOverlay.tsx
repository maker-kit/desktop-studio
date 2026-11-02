import { useEffect, useRef, useState } from 'react';
import type { SceneState } from '../../../core/types';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { t } from '../../../shell/i18n';
import type { TextEditingState } from '../hooks/useTextEditing';

interface TextEditOverlayProps {
  editing: TextEditingState;
  scene: SceneState;
  renderer: PixiRenderer;
  onCommit: (content: string) => void;
  onCancel: () => void;
}

// 原地编辑文字：输入框贴在文字对象上。Enter 完成，Shift+Enter 换行，Esc 取消，点别处即完成。
export function TextEditOverlay({ editing, scene, renderer, onCommit, onCancel }: TextEditOverlayProps) {
  const [value, setValue] = useState(editing.content);
  const ref = useRef<HTMLTextAreaElement | null>(null);
  const doneRef = useRef(false);

  useEffect(() => {
    ref.current?.focus();
    ref.current?.select();
  }, []);

  const object = scene.objects.get(editing.id);
  if (!object) return null;
  const bounds = renderer.objectWorldBounds(object);
  const topLeft = renderer.worldToClient({ x: bounds.x, y: bounds.y });
  const bottomRight = renderer.worldToClient({ x: bounds.x + bounds.width, y: bounds.y + bounds.height });
  const finish = (commit: boolean) => {
    if (doneRef.current) return;
    doneRef.current = true;
    if (commit) onCommit(value);
    else onCancel();
  };

  return (
    <textarea
      ref={ref}
      className="text-edit-overlay"
      data-testid="text-edit"
      aria-label={t('text.editInline')}
      value={value}
      rows={Math.max(1, value.split('\n').length)}
      style={{
        left: topLeft.x,
        top: topLeft.y,
        minWidth: Math.max(160, bottomRight.x - topLeft.x),
        minHeight: Math.max(32, bottomRight.y - topLeft.y),
      }}
      onChange={(event) => setValue(event.target.value)}
      onBlur={() => finish(true)}
      onKeyDown={(event) => {
        event.stopPropagation();
        if (event.nativeEvent.isComposing) return;
        if (event.key === 'Escape') {
          event.preventDefault();
          finish(false);
        } else if (event.key === 'Enter' && !event.shiftKey) {
          event.preventDefault();
          finish(true);
        }
      }}
    />
  );
}
