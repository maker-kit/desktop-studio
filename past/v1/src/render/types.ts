import type { LaserJob, SceneState } from '../core/types';

export interface SceneView {
  scene: SceneState;
  selection: string[];
}

export interface IRenderer {
  render(view: SceneView): void;
  previewLaserJob(job: LaserJob | null): void;
  fit(): void;
}
