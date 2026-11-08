import { useEffect, useMemo, useRef, useState } from 'react';
import type { SceneState } from '../../../core/types';
import { transformPoint } from '../../../core/geometry';
import type { PixiRenderer } from '../../../render/pixiRenderer';
import { t } from '../../../shell/i18n';
import type { TextEditingState } from '../hooks/useTextEditing';
import { loadEditFont, type EditFont } from '../lib/editFont';

interface TextEditOverlayProps {
  editing: TextEditingState;
  scene: SceneState;
  renderer: PixiRenderer;
  onCommit: (content: string) => void;
  onCancel: () => void;
}

/**
 * 原地编辑文字（所见即所得）：编辑框用与画布相同的字体文件、字号、行距，
 * 第一行基线对齐画布文字的基线；编辑期间画布上的这段文字隐藏，由编辑框接替显示。
 * Enter 完成，Shift+Enter 换行，Esc 取消，点别处即完成。
 */
export function TextEditOverlay({ editing, scene, renderer, onCommit, onCancel }: TextEditOverlayProps) {
  const [value, setValue] = useState(editing.content);
  const [font, setFont] = useState<EditFont | null>(null);
  const ref = useRef<HTMLTextAreaElement | null>(null);
  const doneRef = useRef(false);
  const object = scene.objects.get(editing.id);
  const meta = object?.text;

  useEffect(() => {
    if (!meta) return;
    let alive = true;
    void loadEditFont(meta.fontPath).then((loaded) => alive && setFont(loaded));
    return () => {
      alive = false;
    };
  }, [meta]);

  // 字体就绪后才隐藏画布文字并聚焦，避免中间闪一下空白。
  useEffect(() => {
    if (!font) return;
    renderer.setHidden([editing.id]);
    ref.current?.focus();
    ref.current?.select();
    return () => renderer.setHidden([]);
  }, [editing.id, font, renderer]);

  const layout = useMemo(() => {
    if (!object || !meta || !font) return null;
    const { transform } = object;
    // 局部 (0,0) 是第一行左端的基线（textToFragment 用 opentype 在 y=0 画第一行）。
    const origin = renderer.worldToClient(transformPoint({ x: 0, y: 0 }, transform));
    const unit = renderer.worldToClient(transformPoint({ x: 0, y: 1 }, { ...transform, rotation: 0, scaleX: 1 }));
    const pxPerUnit = Math.hypot(unit.x - origin.x, unit.y - origin.y) || 1;
    const fontPx = meta.size * pxPerUnit;
    const linePx = meta.size * Math.max(0.5, meta.lineHeight ?? 1.2) * pxPerUnit;
    // CSS 行盒里基线的位置：半行距 + 上伸部。
    const baseline = (linePx - (font.ascent + font.descent) * fontPx) / 2 + font.ascent * fontPx;
    const ratioX = transform.scaleY !== 0 ? transform.scaleX / transform.scaleY : 1;
    return { origin, fontPx, linePx, baseline, ratioX, rotation: transform.rotation };
  }, [font, meta, object, renderer]);

  const width = useMemo(() => {
    if (!layout || !font) return 0;
    const context = document.createElement('canvas').getContext('2d');
    if (!context) return 200;
    context.font = `${layout.fontPx}px ${font.family}`;
    const widest = Math.max(...value.split('\n').map((line) => context.measureText(line || ' ').width));
    return Math.ceil(widest + layout.fontPx * 0.6);
  }, [font, layout, value]);

  if (!object || !layout || !font) return null;
  const finish = (commit: boolean) => {
    if (doneRef.current) return;
    doneRef.current = true;
    if (commit) onCommit(value);
    else onCancel();
  };
  const lines = Math.max(1, value.split('\n').length);

  return (
    <textarea
      ref={ref}
      className="text-edit-overlay"
      data-testid="text-edit"
      aria-label={t('text.editInline')}
      value={value}
      wrap="off"
      spellCheck={false}
      style={{
        left: layout.origin.x,
        top: layout.origin.y - layout.baseline,
        width,
        height: Math.ceil(lines * layout.linePx),
        fontFamily: font.family,
        fontSize: `${layout.fontPx}px`,
        lineHeight: `${layout.linePx}px`,
        transformOrigin: `0 ${layout.baseline}px`,
        transform: `rotate(${layout.rotation}deg) scaleX(${layout.ratioX})`,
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
