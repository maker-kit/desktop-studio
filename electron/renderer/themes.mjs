export const palettes = {
  laser: { name: '蓝紫激光', light: '#4E57BD', dark: '#9CAFFF', button: '#6C8CFF', brand: '#6C8CFF', ink: '#141827', soft: '#EFF0FF', softDark: '#293249', fill: 'linear-gradient(90deg,#6C8CFF,#B18CFF)' },
  gradient: { name: '蓝紫红激光', light: '#4E57BD', dark: '#9CAFFF', button: '#6C8CFF', brand: '#6C8CFF', ink: '#141827', soft: '#EFF0FF', softDark: '#293249', fill: 'linear-gradient(90deg,#6C8CFF,#B18CFF 55%,#FB7185)' },
  lavender: { name: '柔紫', light: '#7250B2', dark: '#B18CFF', button: '#B18CFF', brand: '#B18CFF', ink: '#241735', soft: '#F3EEFC', softDark: '#322B43' },
  tiffany: { name: '蒂芙尼蓝', light: '#146E69', dark: '#91E1D9', button: '#81D8D0', brand: '#81D8D0', ink: '#173F3C', soft: '#E5F7F4', softDark: '#203E3C' },
  orange: { name: '亮暖橙', light: '#A8431B', dark: '#FFB58F', button: '#F28B61', brand: '#F28B61', ink: '#252A26', soft: '#FFF0E8', softDark: '#483126' },
  apricot: { name: '透亮杏橙', light: '#994216', dark: '#FFD0B6', button: '#F4A078', brand: '#F4A078', ink: '#252A26', soft: '#FFF3E9', softDark: '#443129' },
  yellow: { name: '琥珀黄', light: '#786008', dark: '#EBD16C', button: '#E5BE3A', brand: '#E5BE3A', ink: '#252A26', soft: '#FBF3D8', softDark: '#38321D' },
  cabernet: { name: '赤霞珠红', light: '#75313E', dark: '#E6ABB6', button: '#7A3B42', buttonDark: '#D28D9A', ink: '#fff', inkDark: '#2A171D', soft: '#F6ECEE', softDark: '#3E2B30' },
  glacier: { name: '冰川蓝', light: '#276678', dark: '#72D7FF', button: '#4A9DB0', buttonDark: '#72D7FF', ink: '#04212A', inkDark: '#061016', soft: 'rgba(74,157,176,.14)', softDark: 'rgba(114,215,255,.14)' },
  blue: { name: '清蓝', light: '#3366EE', dark: '#8BAAFF', button: '#3366EE', ink: '#fff', soft: '#EDF2FF', softDark: '#2A3758' },
  teal: { name: '湖青', light: '#087E8B', dark: '#61C9D2', button: '#087E8B', ink: '#fff', soft: '#E7F4F5', softDark: '#213F46' },
  green: { name: '松绿', light: '#16784B', dark: '#72CDA1', button: '#16784B', ink: '#fff', soft: '#EAF5EE', softDark: '#263E32' },
  coral: { name: '莓红', light: '#C44458', dark: '#FF95A6', button: '#C44458', ink: '#fff', soft: '#FCEEF1', softDark: '#492E38' }
};

export function applyTheme(settings = {}) {
  const name = palettes[settings.theme] ? settings.theme : 'laser', palette = palettes[name], dark = Boolean(settings.dark);
  const root = document.documentElement; root.dataset.mode = dark ? 'dark' : 'light'; root.dataset.theme = name;
  const values = { brand: palette.brand || (dark ? palette.dark : palette.light), accent: dark ? palette.dark : palette.light, primary: dark && palette.buttonDark ? palette.buttonDark : palette.button,
    'primary-ink': dark && palette.inkDark ? palette.inkDark : palette.ink, 'accent-soft': dark ? palette.softDark : palette.soft,
    'primary-fill': palette.fill || (dark && palette.buttonDark ? palette.buttonDark : palette.button) };
  for (const [key, value] of Object.entries(values)) root.style.setProperty(`--${key}`, value);
}
