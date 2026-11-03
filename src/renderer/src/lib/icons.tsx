import type { ReactNode } from 'react';

const ICONS: Record<string, ReactNode> = {
  select: <path d="M5 3l14 8-6 1.6L10 19 5 3z" />,
  rect: <rect x="4" y="5" width="16" height="14" rx="2" />,
  circle: <circle cx="12" cy="12" r="7" />,
  text: <path d="M5 5h14M12 5v14M8 19h8" />,
  import: <path d="M12 3v12m0 0l-4-4m4 4l4-4M4 17v3h16v-3" />,
  spark: (
    <>
      <path d="M12 3l1.7 5.3L19 10l-5.3 1.7L12 17l-1.7-5.3L5 10l5.3-1.7L12 3z" />
      <path d="M19 16l.7 2.3L22 19l-2.3.7L19 22l-.7-2.3L16 19l2.3-.7L19 16z" />
    </>
  ),
  undo: <path d="M9 7H5V3M5 7a8 8 0 1 1-1.5 8" />,
  redo: <path d="M15 7h4V3M19 7a8 8 0 1 0 1.5 8" />,
  folder: <path d="M3 7h7l2 2h9v10H3V7z" />,
  save: (
    <>
      <path d="M5 4h11l3 3v13H5V4z" />
      <path d="M8 4v5h7V4M8 20v-6h8v6" />
    </>
  ),
  play: <path d="M8 5l11 7-11 7V5z" />,
  code: <path d="M8 6l-4 6 4 6M16 6l4 6-4 6" />,
  fit: <path d="M8 3H3v5M16 3h5v5M8 21H3v-5M16 21h5v-5" />,
  flipH: <path d="M12 3v18M9 7l-5 5 5 5V7zM15 7l5 5-5 5V7z" />,
  flipV: <path d="M3 12h18M7 9l5-5 5 5H7zM7 15l5 5 5-5H7z" />,
  offsetOut: <path d="M8 8h8v8H8zM4 4h16v16H4z" strokeDasharray="2 2" />,
  offsetIn: <path d="M4 4h16v16H4zM9 9h6v6H9z" strokeDasharray="2 2" />,
  nodes: <path d="M5 19L12 5l7 14M4 18h2v2H4zM11 4h2v2h-2zM18 18h2v2h-2z" />,
  pen: <path d="M4 20l4-1 11-11-3-3L5 16l-1 4zM14 6l3 3" />,
  link: <path d="M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1" />,
  home: <path d="M4 11l8-7 8 7v9h-5v-6H9v6H4v-9z" />,
  image: (
    <>
      <rect x="3" y="4" width="18" height="16" rx="2" />
      <circle cx="8.5" cy="9" r="1.6" />
      <path d="M21 16l-5-5-7 7" />
    </>
  ),
  cube: <path d="M12 3l8 4.5v9L12 21l-8-4.5v-9L12 3zM12 3v18M4 7.5l8 4.5 8-4.5" />,
  check: <path d="M5 12l4 4 10-10" />,
  plus: <path d="M12 5v14M5 12h14" />,
  minus: <path d="M5 12h14" />,
  trash: <path d="M4 7h16M9 7V4h6v3M7 7l1 13h8l1-13M10 11v5M14 11v5" />,
  eye: (
    <>
      <path d="M2 12s3.5-6 10-6 10 6 10 6-3.5 6-10 6S2 12 2 12z" />
      <circle cx="12" cy="12" r="2.5" />
    </>
  ),
  eyeoff: <path d="M3 3l18 18M10.6 6.2A11.8 11.8 0 0 1 12 6c6.5 0 10 6 10 6a18 18 0 0 1-3 3.4M6.3 6.8C3.7 8.4 2 12 2 12s3.5 6 10 6c1.3 0 2.5-.2 3.6-.6" />,
};

export function Icon({ name }: { name: string }) {
  return (
    // 线框图标：默认描边、不填充、跟随文字颜色。不依赖外层 CSS——否则没套样式的位置会画成实心黑块。
    <svg
      viewBox="0 0 24 24"
      aria-hidden="true"
      fill="none"
      stroke="currentColor"
      strokeWidth={1.7}
      strokeLinecap="round"
      strokeLinejoin="round"
    >
      {ICONS[name] ?? null}
    </svg>
  );
}
