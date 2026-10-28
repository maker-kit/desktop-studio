import { t } from '../../../shell/i18n';
import type { NodeEditApi } from '../hooks/useNodeEdit';
import { Button, NumberInput } from './ui';

export function NodeBar({ node }: { node: NodeEditApi }) {
  return (
    <div id="node-bar" className="node-bar" hidden={!node.active} data-testid="node-bar">
      <span className="node-bar-title">{t('nodes.title')}</span>
      <Button variant="ghost" size="sm" data-testid="node-insert" onClick={() => node.action('node-insert')}>
        {t('nodes.insert')}
      </Button>
      <Button variant="ghost" size="sm" data-testid="node-delete" onClick={() => node.action('node-delete')}>
        {t('nodes.delete')}
      </Button>
      <Button variant="ghost" size="sm" data-testid="node-break" onClick={() => node.action('node-break')}>
        {t('nodes.break')}
      </Button>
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
