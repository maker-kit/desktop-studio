// 应用中心（R11）工具注册表：纯数据。action 走 App.handleAction；未实现项置灰。
// 生成器类（参数化/场景化，依赖内容与模板）不在本期。

export type AppGroup = 'efficiency' | 'generator';

export interface AppEntry {
  key: string;
  group: AppGroup;
  /** i18n key：名称。 */
  label: string;
  /** i18n key：一句话说明（悬停卡片）。 */
  desc: string;
  icon: string;
  action: string;
  disabled?: boolean;
}

export const APPS: AppEntry[] = [
  { key: 'square-array', group: 'efficiency', label: 'apps.squareArray', desc: 'apps.squareArrayDesc', icon: 'rect', action: 'array-open' },
  { key: 'radial-array', group: 'efficiency', label: 'apps.radialArray', desc: 'apps.radialArrayDesc', icon: 'circle', action: 'array-radial-open' },
  { key: 'measure', group: 'efficiency', label: 'apps.measure', desc: 'apps.measureDesc', icon: 'fit', action: 'measure-toggle' },
  { key: 'material-test', group: 'efficiency', label: 'apps.materialTest', desc: 'apps.materialTestDesc', icon: 'spark', action: 'material-test-open' },
  { key: 'snap-fit', group: 'efficiency', label: 'apps.snapFit', desc: 'apps.snapFitDesc', icon: 'cube', action: 'app-snap-fit', disabled: true },
  { key: 'nesting', group: 'efficiency', label: 'apps.nesting', desc: 'apps.nestingDesc', icon: 'cube', action: 'app-nesting', disabled: true },
  { key: 'batch-fill', group: 'efficiency', label: 'apps.batchFill', desc: 'apps.batchFillDesc', icon: 'cube', action: 'app-batch-fill', disabled: true },
  { key: 'variable', group: 'efficiency', label: 'apps.variable', desc: 'apps.variableDesc', icon: 'cube', action: 'app-variable', disabled: true },
  { key: 'barcode', group: 'generator', label: 'apps.barcode', desc: 'apps.barcodeDesc', icon: 'code', action: 'app-barcode', disabled: true },
];

export const RECENT_APPS_LIMIT = 5;

/** 按名称过滤（调用方传入已翻译的名称）。 */
export function filterApps(apps: AppEntry[], query: string, label: (entry: AppEntry) => string): AppEntry[] {
  const needle = query.trim().toLowerCase();
  if (!needle) return apps;
  return apps.filter((entry) => label(entry).toLowerCase().includes(needle));
}

/** 记一次使用：置顶、去重、截断。 */
export function pushRecent(recent: string[], key: string): string[] {
  return [key, ...recent.filter((item) => item !== key)].slice(0, RECENT_APPS_LIMIT);
}
