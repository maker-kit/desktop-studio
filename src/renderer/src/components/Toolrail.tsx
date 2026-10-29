import { t } from '../../../shell/i18n';
import { Icon } from '../lib/icons';
import type { Tool } from '../ui-types';
import { Button } from './ui';

interface ToolrailProps {
  onTool: (tool: Tool) => void;
  onImport: () => void;
  onSample: () => void;
  onFit: () => void;
  onProcessMode: () => void;
  onImageAdjust: () => void;
}

const TOOLS: Array<{ value: Tool; icon: string; label: string; title: string }> = [
  { value: 'select', icon: 'select', label: 'tools.select', title: 'tools.selectTitle' },
  { value: 'rect', icon: 'rect', label: 'tools.rect', title: 'tools.rectTitle' },
  { value: 'circle', icon: 'circle', label: 'tools.circle', title: 'tools.circleTitle' },
  { value: 'text', icon: 'text', label: 'tools.text', title: 'tools.textTitle' },
];

export function Toolrail({ onTool, onImport, onSample, onFit, onProcessMode, onImageAdjust }: ToolrailProps) {
  return (
    <aside className="toolrail">
      <div className="rail-group">
        {TOOLS.map((tool) => (
          <Button
            key={tool.value}
            variant="ghost"
            className="rail-btn"
            active={tool.value === 'select'}
            title={t(tool.title)}
            onClick={() => onTool(tool.value)}
            icon={<Icon name={tool.icon} />}
          >
            {t(tool.label)}
          </Button>
        ))}
      </div>
      <div className="rail-divider" />
      <Button variant="ghost" className="rail-btn" data-testid="rail-import" title={t('rail.importTitle')} onClick={onImport} icon={<Icon name="import" />}>
        {t('rail.import')}
      </Button>
      <Button variant="ghost" className="rail-btn" data-testid="rail-sample" title={t('rail.sampleTitle')} onClick={onSample} icon={<Icon name="spark" />}>
        {t('rail.sample')}
      </Button>
      <Button variant="ghost" className="rail-btn" data-testid="rail-process" title={t('process.title')} onClick={onProcessMode} icon={<Icon name="fit" />}>
        {t('rail.process')}
      </Button>
      <Button variant="ghost" className="rail-btn" data-testid="rail-image" title={t('image.title')} onClick={onImageAdjust} icon={<Icon name="spark" />}>
        {t('rail.image')}
      </Button>
      <div className="rail-spacer" />
      <Button variant="ghost" className="rail-btn" data-testid="rail-fit" title={t('rail.fitTitle')} onClick={onFit} icon={<Icon name="fit" />}>
        {t('rail.fit')}
      </Button>
    </aside>
  );
}
