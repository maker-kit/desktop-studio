import { t } from '../../../shell/i18n';
import { LANGUAGES, type ThemeChoice } from '../../../shell/preference';
import { Icon } from '../lib/icons';
import { Button, IconButton, Select } from './ui';

interface TitlebarProps {
  documentName: string | null;
  dirty: boolean;
  onHome: () => void;
  onSaveAs: () => void;
  language: string;
  themeChoice: ThemeChoice;
  canUndo: boolean;
  canRedo: boolean;
  onOpen: () => void;
  onSave: () => void;
  onUndo: () => void;
  onRedo: () => void;
  onLanguage: (language: string) => void;
  onTheme: (theme: ThemeChoice) => void;
}

export function Titlebar(props: TitlebarProps) {
  return (
    <header className="titlebar">
      <div className="titlebar-drag">
        <IconButton data-testid="toolbar-home" label={t('home.back')} onClick={props.onHome} icon={<Icon name="home" />} />
        <div className="brand">
          <span className="brand-mark">C</span>
          <span className="brand-name">Cavo</span>
        </div>
        <div className="file-name">
          <span id="file-title" data-testid="file-title">{props.documentName ?? t('app.untitledName')}</span>
          {props.dirty ? <span className="file-dirty" data-testid="file-dirty" title={t('unsaved.marker')}>●</span> : null}
          <span className="file-dot" />
          <span className="muted">MVP</span>
        </div>
      </div>
      <div className="titlebar-actions">
        <Button variant="ghost" data-testid="toolbar-open" title={t('toolbar.openTitle')} onClick={props.onOpen} icon={<Icon name="folder" />}>
          {t('toolbar.open')}
        </Button>
        <Button variant="ghost" data-testid="toolbar-save" title={t('toolbar.saveTitle')} onClick={props.onSave} icon={<Icon name="save" />}>
          {t('toolbar.save')}
        </Button>
        <Button variant="ghost" data-testid="toolbar-save-as" title={t('toolbar.saveAsTitle')} onClick={props.onSaveAs}>
          {t('toolbar.saveAs')}
        </Button>
        <span className="tb-divider" />
        <IconButton
          data-testid="toolbar-undo"
          label={t('toolbar.undoTitle')}
          disabled={!props.canUndo}
          onClick={props.onUndo}
          icon={<Icon name="undo" />}
        />
        <IconButton
          data-testid="toolbar-redo"
          label={t('toolbar.redoTitle')}
          disabled={!props.canRedo}
          onClick={props.onRedo}
          icon={<Icon name="redo" />}
        />
        <span className="tb-divider" />
        <span className="tb-divider" />
        <Select
          size="sm"
          data-testid="pref-lang"
          aria-label={t('toolbar.languageAria')}
          value={props.language}
          onChange={(event) => props.onLanguage(event.target.value)}
        >
          {LANGUAGES.map((language) => (
            <option key={language.value} value={language.value}>{language.label}</option>
          ))}
        </Select>
        <Select
          size="sm"
          data-testid="pref-theme"
          aria-label={t('toolbar.themeAria')}
          value={props.themeChoice}
          onChange={(event) => props.onTheme(event.target.value as ThemeChoice)}
        >
          <option value="auto">{t('theme.auto')}</option>
          <option value="light">{t('theme.light')}</option>
          <option value="dark">{t('theme.dark')}</option>
        </Select>
      </div>
    </header>
  );
}
