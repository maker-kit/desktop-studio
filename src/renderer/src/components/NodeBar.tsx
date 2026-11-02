import { t } from '../../../shell/i18n';
import type { NodeEditApi } from '../hooks/useNodeEdit';
import { CommitNumberInput } from './CommitInput';
import { Button, NumberInput } from './ui';

export function NodeBar({ node }: { node: NodeEditApi }) {
  return (
    <div id="node-bar" className="node-bar" hidden={!node.active} data-testid="node-bar">
      <span className="node-bar-title">{t('nodes.title')}</span>
      <label className="node-bar-field">
        <span>X</span>
        <CommitNumberInput
          size="sm"
          step={0.1}
          testId="node-x"
          label={t('nodes.x')}
          disabled={!node.selectedPoint}
          value={node.selectedPoint?.x ?? 0}
          onCommit={(x) => node.selectedPoint && node.moveSelectedTo({ x, y: node.selectedPoint.y })}
        />
      </label>
      <label className="node-bar-field">
        <span>Y</span>
        <CommitNumberInput
          size="sm"
          step={0.1}
          testId="node-y"
          label={t('nodes.y')}
          disabled={!node.selectedPoint}
          value={node.selectedPoint?.y ?? 0}
          onCommit={(y) => node.selectedPoint && node.moveSelectedTo({ x: node.selectedPoint.x, y })}
        />
      </label>
      <Button variant="ghost" size="sm" data-testid="node-insert" onClick={() => node.action('node-insert')}>
        {t('nodes.insert')}
      </Button>
      <Button variant="ghost" size="sm" data-testid="node-delete" onClick={() => node.action('node-delete')}>
        {t('nodes.delete')}
      </Button>
      <Button variant="ghost" size="sm" data-testid="node-break" onClick={() => node.action('node-break')}>
        {t('nodes.break')}
      </Button>
      <Button variant="ghost" size="sm" data-testid="node-cut" onClick={() => node.action('node-cut')}>
        {t('nodes.cut')}
      </Button>
      <span className="node-bar-group" data-testid="node-align">
        <span className="node-bar-label">{t('nodes.align')}</span>
        <Button variant="ghost" size="sm" data-testid="node-align-left" onClick={() => node.action('node-align-left')}>{t('nodes.alignLeft')}</Button>
        <Button variant="ghost" size="sm" data-testid="node-align-center-x" onClick={() => node.action('node-align-center-x')}>{t('nodes.alignCenterX')}</Button>
        <Button variant="ghost" size="sm" data-testid="node-align-right" onClick={() => node.action('node-align-right')}>{t('nodes.alignRight')}</Button>
        <Button variant="ghost" size="sm" data-testid="node-align-top" onClick={() => node.action('node-align-top')}>{t('nodes.alignTop')}</Button>
        <Button variant="ghost" size="sm" data-testid="node-align-center-y" onClick={() => node.action('node-align-center-y')}>{t('nodes.alignCenterY')}</Button>
        <Button variant="ghost" size="sm" data-testid="node-align-bottom" onClick={() => node.action('node-align-bottom')}>{t('nodes.alignBottom')}</Button>
      </span>
      <label className="node-bar-field">
        <span>{t('nodes.tolerance')}</span>
        <NumberInput
          id="node-tolerance"
          size="sm"
          step="0.1"
          min="0.1"
          value={node.tolerance}
          onValueChange={(value) => node.setTolerance(Number(value))}
        />
      </label>
      <Button variant="ghost" size="sm" data-testid="node-simplify" onClick={() => node.action('node-simplify')}>
        {t('nodes.simplify')}
      </Button>
      <Button variant="ghost" size="sm" data-testid="node-exit" onClick={() => node.action('node-exit')}>
        {t('nodes.exit')}
      </Button>
    </div>
  );
}
