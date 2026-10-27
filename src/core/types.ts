export type Id = string;

export interface Point {
  x: number;
  y: number;
}

export interface Rect {
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface Transform {
  x: number;
  y: number;
  scaleX: number;
  scaleY: number;
  rotation: number;
}

export interface ContourNode {
  contour: Point[];
  holes: ContourNode[];
}

export interface Geometry2D {
  closed: ContourNode[];
  open: Point[][];
  unit: 'mm';
  origin: Point;
}

export type LaserMode = 'cut' | 'engrave' | 'depth';

export interface LaserAttr {
  mode: LaserMode;
  power: number;
  speed: number;
  repeat: number;
  depth?: number;
  grayscale?: number;
}

export interface Layer {
  id: Id;
  name: string;
  visible: boolean;
  locked: boolean;
  laser?: LaserAttr;
}

export interface SceneObject {
  id: Id;
  layerId: Id;
  name: string;
  transform: Transform;
  geometry: Geometry2D;
  laser?: LaserAttr;
}

export interface CanvasState {
  width: number;
  height: number;
  unit: 'mm';
  mode: '2D' | '2.5D';
  background: string;
}

export interface SceneState {
  canvas: CanvasState;
  layers: Layer[];
  objects: Map<Id, SceneObject>;
}

export interface AssetRef {
  id: Id;
  hash: string;
  name: string;
  mime: string;
  path?: string;
}

export interface AssetRecord extends AssetRef {
  bytes: Uint8Array;
}

export interface ProjectState {
  scene: SceneState;
  assets: Map<Id, AssetRecord>;
}

export interface LaserPass {
  mode: LaserMode;
  paths: Point[][];
  power: number;
  speed: number;
  repeat: number;
  depth?: number;
  sourceObjectIds: Id[];
  order: number;
}

export interface LaserJob {
  passes: LaserPass[];
  createdAt: string;
}

export interface Command {
  label?: string;
  apply(project: ProjectState): void;
  invert(): Command;
}

export type ImportFormat = 'svg' | 'dxf' | 'bitmap' | 'cavo' | 'unknown';

export interface SceneFragment {
  objects: SceneObject[];
}

export const DEFAULT_CANVAS: CanvasState = {
  width: 400,
  height: 400,
  unit: 'mm',
  mode: '2D',
  background: '#11151b',
};

export const DEFAULT_LASER: LaserAttr = {
  mode: 'cut',
  power: 65,
  speed: 1200,
  repeat: 1,
  depth: 0,
  grayscale: 100,
};

export const DEFAULT_TRANSFORM: Transform = {
  x: 0,
  y: 0,
  scaleX: 1,
  scaleY: 1,
  rotation: 0,
};
