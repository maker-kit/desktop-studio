import { useEffect, useState } from 'react';
import { formatNumber } from '../lib/format';
import { NumberInput, TextInput } from './ui';

interface TextInputProps {
  value: string;
  onCommit: (value: string) => void;
  dataField?: string;
}

export function CommitTextInput({ value, onCommit, dataField }: TextInputProps) {
  const [draft, setDraft] = useState(value);
  useEffect(() => setDraft(value), [value]);
  const commit = () => {
    if (draft === value) return;
    onCommit(draft);
  };
  return (
    <TextInput
      data-field={dataField}
      value={draft}
      onChange={(event) => setDraft(event.target.value)}
      onBlur={commit}
      onKeyDown={(event) => {
        if (event.key === 'Enter') {
          event.preventDefault();
          commit();
        }
      }}
    />
  );
}

interface NumberCommitProps {
  value: number;
  onCommit: (value: number) => void;
  step?: number;
  dataTransform?: string;
  disabled?: boolean;
  size?: 'sm' | 'md';
  testId?: string;
  label?: string;
}

export function CommitNumberInput({ value, onCommit, step = 1, dataTransform, disabled, size, testId, label }: NumberCommitProps) {
  const [draft, setDraft] = useState(formatNumber(value));
  useEffect(() => setDraft(formatNumber(value)), [value]);
  const commit = () => {
    const parsed = Number(draft);
    if (!Number.isFinite(parsed)) {
      setDraft(formatNumber(value));
      return;
    }
    // 未改动的显示值不提交：显示保留 2 位小数，按数值比较会把 98.654 误改成 98.65。
    if (draft === formatNumber(value) || parsed === value) return;
    onCommit(parsed);
  };
  return (
    <NumberInput
      step={step}
      size={size}
      disabled={disabled}
      aria-label={label}
      data-testid={testId}
      data-transform={dataTransform}
      value={draft}
      onValueChange={setDraft}
      onBlur={commit}
      onKeyDown={(event) => {
        if (event.key === 'Enter') {
          event.preventDefault();
          commit();
        }
      }}
    />
  );
}
