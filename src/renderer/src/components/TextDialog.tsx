import { useEffect, useRef, useState, type FormEvent } from 'react';
import { t } from '../../../shell/i18n';
import { fontFileName } from '../lib/format';
import type { TextDialogInitial, TextDialogValue } from '../ui-types';
import { Button, Dialog, NumberInput, Select, TextInput } from './ui';

interface TextDialogProps {
  initial: TextDialogInitial;
  fontPaths: string[];
  onCancel: () => void;
  onConfirm: (value: TextDialogValue) => void;
}

export function TextDialog({ initial, fontPaths, onCancel, onConfirm }: TextDialogProps) {
  const [content, setContent] = useState(initial.content);
  const [size, setSize] = useState(String(initial.size));
  const [lineHeight, setLineHeight] = useState(String(initial.lineHeight ?? 1.2));
  const [fontPath, setFontPath] = useState(() => {
    if (initial.fontPath && fontPaths.includes(initial.fontPath)) return initial.fontPath;
    return fontPaths[0] ?? '';
  });
  const inputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    inputRef.current?.focus();
    inputRef.current?.select();
  }, []);

  const submit = (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    const parsedSize = Number(size);
    const parsedLineHeight = Number(lineHeight);
    onConfirm({
      content,
      size: Number.isFinite(parsedSize) ? Math.max(4, parsedSize) : 36,
      lineHeight: Number.isFinite(parsedLineHeight) ? Math.max(0.6, parsedLineHeight) : 1.2,
      fontPath: fontPath || undefined,
    });
  };

  return (
    <div id="text-dialog">
      <Dialog
        labelledBy="text-dialog-title"
        onKeyDown={(event) => {
          if (event.key === 'Escape') {
            event.preventDefault();
            onCancel();
          }
        }}
      >
        <form className="dialog-form" onSubmit={submit}>
          <h3 id="text-dialog-title">{t('dialog.title')}</h3>
          <TextInput
            ref={inputRef}
            id="text-dialog-input"
            data-testid="text-dialog-input"
            value={content}
            maxLength={64}
            autoComplete="off"
            onChange={(event) => setContent(event.target.value)}
          />
          <label className="field">
            <span>{t('dialog.font')}</span>
            <Select id="text-dialog-font" value={fontPath} onChange={(event) => setFontPath(event.target.value)}>
              {fontPaths.length > 0
                ? fontPaths.map((path) => <option key={path} value={path}>{fontFileName(path)}</option>)
                : <option value="">{t('dialog.autoFont')}</option>}
            </Select>
          </label>
          <div className="field-grid two">
            <label className="field">
              <span>{t('dialog.size')}</span>
              <NumberInput id="text-dialog-size" min="4" max="400" step="1" value={size} onValueChange={setSize} />
            </label>
            <label className="field">
              <span>{t('dialog.lineHeight')}</span>
              <NumberInput id="text-dialog-line-height" min="0.6" max="4" step="0.1" value={lineHeight} onValueChange={setLineHeight} />
            </label>
          </div>
          <div className="ui-dialog__actions">
            <Button variant="ghost" onClick={onCancel}>{t('dialog.cancel')}</Button>
            <Button variant="primary" type="submit" data-testid="text-dialog-confirm">{t('dialog.create')}</Button>
          </div>
        </form>
      </Dialog>
    </div>
  );
}
