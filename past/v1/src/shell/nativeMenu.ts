import { t } from './i18n';

export interface NativeMenuLabels extends Record<string, string> {
  app: string;
  about: string;
  services: string;
  hide: string;
  hideOthers: string;
  showAll: string;
  quit: string;
  edit: string;
  undo: string;
  redo: string;
  cut: string;
  copy: string;
  paste: string;
  selectAll: string;
  view: string;
  reload: string;
  devTools: string;
  resetZoom: string;
  zoomIn: string;
  zoomOut: string;
  fullscreen: string;
  window: string;
  minimize: string;
  zoom: string;
  close: string;
  front: string;
  help: string;
}

export function menuLabels(): NativeMenuLabels {
  return {
    app: t('menu.app'),
    about: t('menu.about'),
    services: t('menu.services'),
    hide: t('menu.hide'),
    hideOthers: t('menu.hideOthers'),
    showAll: t('menu.showAll'),
    quit: t('menu.quit'),
    edit: t('menu.edit'),
    undo: t('menu.undo'),
    redo: t('menu.redo'),
    cut: t('menu.cut'),
    copy: t('menu.copy'),
    paste: t('menu.paste'),
    selectAll: t('menu.selectAll'),
    view: t('menu.view'),
    reload: t('menu.reload'),
    devTools: t('menu.devTools'),
    resetZoom: t('menu.resetZoom'),
    zoomIn: t('menu.zoomIn'),
    zoomOut: t('menu.zoomOut'),
    fullscreen: t('menu.fullscreen'),
    window: t('menu.window'),
    minimize: t('menu.minimize'),
    zoom: t('menu.zoom'),
    close: t('menu.close'),
    front: t('menu.front'),
    help: t('menu.help'),
  };
}

export function syncNativeMenu(): void {
  window.cavoNative?.setMenu?.(menuLabels());
}
