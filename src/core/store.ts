import type { Command, ProjectState } from './types';
import { DEFAULT_CANVAS } from './types';

export function createInitialProject(): ProjectState {
  return {
    scene: {
      canvas: { ...DEFAULT_CANVAS },
      layers: [{ id: 'layer_1', name: 'Laser · C01', visible: true, locked: false }],
      objects: new Map(),
    },
    assets: new Map(),
  };
}

export class SceneStore {
  project: ProjectState;
  private undoStack: Command[] = [];
  private redoStack: Command[] = [];
  /** 上次保存时的撤销栈顶（C3 脏标记）。null = 空栈时保存/加载。 */
  private savedMarker: Command | null = null;
  private listeners = new Set<(project: ProjectState) => void>();

  constructor(project: ProjectState = createInitialProject()) {
    this.project = project;
  }

  loadProject(project: ProjectState): void {
    this.project = project;
    this.undoStack = [];
    this.redoStack = [];
    this.savedMarker = null;
    this.emit();
  }

  /** 当前工程与上次保存/加载时不同。撤销回到保存点即恢复为干净。 */
  isDirty(): boolean {
    return (this.undoStack.at(-1) ?? null) !== this.savedMarker;
  }

  markSaved(): void {
    this.savedMarker = this.undoStack.at(-1) ?? null;
    this.emit();
  }

  get scene() {
    return this.project.scene;
  }

  execute(command: Command): void {
    command.apply(this.project);
    this.undoStack.push(command);
    this.redoStack = [];
    this.emit();
  }

  undo(): boolean {
    const command = this.undoStack.pop();
    if (!command) return false;
    const inverse = command.invert();
    inverse.apply(this.project);
    this.redoStack.push(inverse);
    this.emit();
    return true;
  }

  redo(): boolean {
    const command = this.redoStack.pop();
    if (!command) return false;
    const inverse = command.invert();
    inverse.apply(this.project);
    this.undoStack.push(inverse);
    this.emit();
    return true;
  }

  canUndo(): boolean {
    return this.undoStack.length > 0;
  }

  canRedo(): boolean {
    return this.redoStack.length > 0;
  }

  subscribe(listener: (project: ProjectState) => void): () => void {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  notify(): void {
    this.emit();
  }

  private emit(): void {
    for (const listener of this.listeners) listener(this.project);
  }
}

export function cloneProject(project: ProjectState): ProjectState {
  return {
    scene: structuredClone(project.scene),
    assets: new Map(project.assets),
  };
}

export function replaceProject(target: ProjectState, source: ProjectState): void {
  target.scene.canvas = structuredClone(source.scene.canvas);
  target.scene.layers = structuredClone(source.scene.layers);
  target.scene.objects = structuredClone(source.scene.objects);
  target.assets = new Map(source.assets);
}
