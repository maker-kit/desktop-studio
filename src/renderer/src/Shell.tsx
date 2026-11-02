import { useState } from 'react';
import { App } from './App';
import { HomeView } from './components/HomeView';

type View =
  | { kind: 'home' }
  | { kind: 'editor'; key: number; openPath?: string; openDialog?: boolean };

// 外壳：首页 ↔ 编辑器（R12）。首页不挂载编辑器（不创建 Pixi 画布）；回首页前由编辑器处理未保存改动。
export function Shell() {
  const [view, setView] = useState<View>({ kind: 'home' });
  const enter = (next: Omit<Extract<View, { kind: 'editor' }>, 'kind' | 'key'>) =>
    setView({ kind: 'editor', key: Date.now(), ...next });

  if (view.kind === 'home') {
    return (
      <HomeView
        onNew={() => enter({})}
        onOpenDialog={() => enter({ openDialog: true })}
        onOpenPath={(openPath) => enter({ openPath })}
      />
    );
  }
  return (
    <App
      key={view.key}
      initialOpenPath={view.openPath}
      initialOpenDialog={view.openDialog}
      onHome={() => setView({ kind: 'home' })}
    />
  );
}
